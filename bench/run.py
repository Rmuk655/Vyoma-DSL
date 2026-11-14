#!/usr/bin/env python3
"""Build, verify and time compiler-generated binaries; no handwritten kernels."""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import re
import shlex
import shutil
import statistics
import subprocess
import time
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]


# Run a command (optionally with stdin) and return stdout; raise on failure.
def run(command, *, text=None):
    result = subprocess.run([str(x) for x in command], input=text, capture_output=True,
                            text=isinstance(text, str), timeout=300)
    if result.returncode:
        raise RuntimeError(f'{shlex.join(map(str, command))}\n{result.stderr}')
    return result.stdout


# Generate a Vyoma program: N satellites x M stations visibility sweep over
# `steps` epochs 10 s apart, printing every visible (t, sat, station) triple.
def workload(satellites, stations, steps):
    lines = []
    for i in range(satellites):
        lines += [f'Orbit o{i} = Keplerian(a: {7000 + i * 20}.0km, e: 0.001, i: {53 + i % 4 * 15}.0deg, raan: {i * 13}.0deg, argp: 0.0deg, nu: {i * 7}.0deg);',
                  f'Satellite s{i} = Satellite {{ orbit: o{i}, mass: {100 + i}.0 }};']
    for i in range(stations):
        lines += [f'GroundStation g{i} = GroundStation {{ latitude: {-45 + (i * 19) % 90}.0deg, longitude: {-160 + (i * 47) % 320}.0deg, altitude: {i * 100}.0m, min_elevation: 10.0deg }};']
    lines += ['Constellation fleet = [' + ', '.join(f's{i}' for i in range(satellites)) + '];',
              'GroundNetwork network = [' + ', '.join(f'g{i}' for i in range(stations)) + '];',
              'Epoch start = Epoch("2026-10-01T00:00:00Z");',
              f'TimeGrid window = start to start + {(steps - 1) * 10}s step 10s;',
              '''sweep (s in fleet, g in network) over (t in window) {
    SpatialVector<Frame::ECEF> p = s.position(t).in_frame(Frame::ECEF, t);
    when (p.elevation(g, t) >= 10.0deg) {
        print(t);
        print(s.mass);
        print(g.latitude);
    }
}''']
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, default=ROOT / 'build-backend/vyoma')
    parser.add_argument('--satellites', type=int, default=8)
    parser.add_argument('--stations', type=int, default=8)
    parser.add_argument('--steps', type=int, default=8641)
    parser.add_argument('--repetitions', type=int, default=7)
    parser.add_argument('--output', type=Path, default=ROOT / 'bench/results.md')
    args = parser.parse_args()
    if min(args.satellites, args.stations, args.steps) < 1 or args.repetitions < 3:
        parser.error('positive workload sizes and at least three repetitions are required')
    compiler = args.compiler.resolve()
    opt = compiler.with_name('vyoma-opt')
    cache_file = compiler.parent / 'CMakeCache.txt'
    cache = cache_file.read_text() if cache_file.exists() else ''

    # Tool path: environment variable, then CMake cache, then PATH.
    def tool(variable, fallback):
        configured = re.search(r'^' + variable + r':[^=]+=(.+)$', cache, re.M)
        return os.environ.get(variable) or (configured.group(1) if configured else shutil.which(fallback)) or fallback

    clang = tool('VYOMA_CLANG_EXECUTABLE', 'clang-21')
    translate = tool('VYOMA_MLIR_TRANSLATE_EXECUTABLE', 'mlir-translate-21')
    work = ROOT / 'build/bench-compiler'
    work.mkdir(parents=True, exist_ok=True)
    source = work / 'visibility.vy'
    source.write_text(workload(args.satellites, args.stations, args.steps))
    wrapper = work / 'main.c'
    wrapper.write_text('extern int vyoma_main(void);\nint main(void) { return vyoma_main(); }\n')
    # Alternate main() that counts vyoma_bench_tick() calls and prints the count to stderr.
    counter = work / 'count.c'
    counter.write_text('''#include <stdio.h>
static unsigned long long evaluations;
void vyoma_bench_tick(void) { ++evaluations; }
extern int vyoma_main(void);
int main(void) { int result = vyoma_main(); fprintf(stderr, "%llu\\n", evaluations); return result; }
''')
    # Every command run is recorded for the JSON report.
    commands = []

    def command(argv, text=None):
        commands.append(shlex.join(map(str, argv)))
        return run(argv, text=text)

    def optimize(ir, flags):
        return command([opt, *flags], text=ir)

    # Lower loop-level IR to LLVM IR and link it with the runtime into a binary.
    def link(ir, name, entry=wrapper):
        lowered = optimize(ir, ['--convert-vyoma-to-std', '--convert-standard-to-llvm'])
        ll = work / (name + '.ll')
        ll.write_text(command([translate, '--mlir-to-llvmir'], text=lowered))
        binary = work / name
        command([clang, '-O2', ll, ROOT / 'runtime/vyoma_rt.c', entry, '-lm', '-o', binary])
        return binary

    raw = command([compiler, '--emit-mlir', source]).decode()
    (work / 'input.mlir').write_text(raw)
    # Pass pipelines compared; each adds one optimization to the previous one.
    common = ['--vyoma-orbit-split', '--vyoma-mem2reg-lite', '--canonicalize', '--cse', '--vyoma-sweep-schedule']
    configs = {
        'V0': ['--canonicalize'],
        'V1': common,
        'V2': common + ['--vyoma-tabulate'],
        'V3': common + ['--vyoma-strength-reduce', '--vyoma-tabulate'],
        'V3+skip': common + ['--vyoma-strength-reduce', '--vyoma-step-skip', '--vyoma-tabulate'],
    }
    binaries, counts = {}, {}
    for name, flags in configs.items():
        print('Building', name, flush=True)
        ir = optimize(raw, flags)
        (work / (name + '.mlir')).write_text(ir)
        if name == 'V3+skip' and 'skip_rate' not in ir:
            raise RuntimeError('workload did not exercise step skipping')
        loops = optimize(ir, ['--convert-vyoma-sweep-to-loops'])
        binaries[name] = link(loops, name)
        if name in ['V3', 'V3+skip']:
            # Instrument AFTER matching and loop construction, so counting does
            # not disable the optimization. Count the live elevation predicate
            # evaluation (the vertical dot product after O4), once per pair.
            instrumented = loops.replace('module {', 'module {\n  func.func private @vyoma_bench_tick()')
            lines, sites = [], 0
            for line in instrumented.splitlines():
                if 'visibility_vertical' in line:
                    lines.append('      func.call @vyoma_bench_tick() : () -> ()')
                    sites += 1
                lines.append(line)
            if sites != 1:
                raise RuntimeError(f'expected one elevation evaluation site, found {sites}')
            binary = link('\n'.join(lines) + '\n', name + '-count', counter)
            result = subprocess.run([binary], capture_output=True, check=True, timeout=300)
            counts[name] = int(result.stderr)
            (work / (name + '-count.out')).write_bytes(result.stdout)
    # Also time the real driver pipelines end to end.
    for name, flags in [('driver-O0', ['-O0']), ('driver-O2', ['-O2'])]:
        print('Building', name, flush=True)
        binaries[name] = work / name
        command([compiler, *flags, '-o', binaries[name], source])
        configs[name] = flags

    expected = None
    samples = {name: [] for name in binaries}

    # Time one run in ms; every binary must print exactly what the first one did.
    def measure(name):
        nonlocal expected
        start = time.perf_counter_ns()
        output = run([binaries[name]])
        elapsed = (time.perf_counter_ns() - start) / 1e6
        if expected is None:
            expected = output
        elif output != expected:
            (work / (name + '.actual')).write_bytes(output)
            raise RuntimeError(name + ' stdout differs from V0')
        return elapsed

    # Two warmups each, then check the predicate counts, then shuffled timed runs.
    for name in binaries:
        for _ in range(2):
            measure(name)
    for name in counts:
        assert (work / (name + '-count.out')).read_bytes() == expected, name
    assert counts['V3'] == args.satellites * args.stations * args.steps, counts
    assert counts['V3+skip'] < counts['V3'], counts
    rng = random.Random(0)
    for _ in range(args.repetitions):
        order = list(binaries)
        rng.shuffle(order)
        for name in order:
            samples[name].append(measure(name))
    medians = {name: statistics.median(values) for name, values in samples.items()}
    cpu = next((line.split(':', 1)[1].strip() for line in Path('/proc/cpuinfo').read_text().splitlines()
                if line.startswith('model name')), platform.processor())
    report = dict(date=datetime.now(ZoneInfo('Asia/Kolkata')).isoformat(timespec='seconds'),
                  cpu=cpu, platform=platform.platform(),
                  clang=run([clang, '--version']).decode().splitlines()[0],
                  mlir=run([translate, '--version']).decode().strip(),
                  revision=run(['git', '-C', ROOT, 'rev-parse', 'HEAD']).decode().strip(),
                  working_tree='includes uncommitted implementation changes',
                  workload=dict(satellites=args.satellites, stations=args.stations, steps=args.steps, step_seconds=10),
                  source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),
                  stdout_sha256=hashlib.sha256(expected).hexdigest(), stdout_lines=len(expected.splitlines()),
                  samples_ms=samples, medians_ms=medians, configurations=configs,
                  elevation_evaluations=counts, commands=commands)
    # Write results.json, then the Markdown table.
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    rows = ['# Compiler benchmark results', '', f"Measured {report['date']} on {cpu}.",
            f"{report['clang']}; MLIR/LLVM 21. Baseline commit `{report['revision'][:7]}` plus this working tree.", '',
            f'{args.satellites} satellites × {args.stations} stations × {args.steps} epochs at 10 seconds. '
            'All configurations compile the same generated Vyoma source. Every warmup and timed run '
            f'produced identical stdout ({report["stdout_lines"]} lines; SHA-256 `{report["stdout_sha256"]}`).', '',
            f'Two warmups, then {args.repetitions} runs per configuration in shuffled order. '
            'Wall times include process startup and captured output, exclude compilation, and use Clang -O2 throughout. '
            'Reported times use uninstrumented executables.', '',
            '| Configuration | Median ms | Min ms | Max ms | Speedup vs V0 |',
            '|---|---:|---:|---:|---:|']
    for name, values in samples.items():
        rows.append(f'| {name} | {medians[name]:.3f} | {min(values):.3f} | {max(values):.3f} | {medians["V0"]/medians[name]:.2f}× |')
    rows += ['', 'V0: canonicalization baseline. V1: orbit split (O3), slot promotion, canonicalization/CSE, '
             'sweep scheduling (O1). V2: V1 plus per-axis tabulation (O2). V3: V2 plus elevation strength '
             'reduction (O4, applied before tabulation). V3+skip adds only predictive step skipping before tabulation. '
             'Driver rows use the actual `vyoma -O0` / `vyoma -O2` pipelines; their -O2 pipeline also enables O5–O7.', '',
             f'Direct driver -O2 speedup over driver -O0: **{medians["driver-O0"]/medians["driver-O2"]:.2f}×**. '
             f'Isolated skip speedup over V3: **{medians["V3"]/medians["V3+skip"]:.2f}×**.', '',
             f'Separate instrumented binaries counted **{counts["V3"]:,}** elevation predicates without skipping '
             f'and **{counts["V3+skip"]:,}** with skipping '
             f'(**{100*(1-counts["V3+skip"]/counts["V3"]):.1f}% fewer**). '
             'Instrumentation is inserted after loop construction and also checks identical stdout.', '',
             'Reproduce with `bash bench/run.sh --compiler build-backend/vyoma`. '
             'Use `--satellites`, `--stations`, `--steps` and `--repetitions` to change the workload. '
             'Generated source, MLIR, LLVM IR and binaries remain in `build/bench-compiler/`; '
             'raw samples, toolchain details and command arrays are in [results.json](results.json). '
             'Tool paths can be supplied through `VYOMA_CLANG_EXECUTABLE` and `VYOMA_MLIR_TRANSLATE_EXECUTABLE`.', '',
             'These measurements apply to this machine and workload. Print I/O and process startup limit speedups; '
             'short runs are noisy. Per-axis tabulation still computes full tables even when time steps are skipped. '
             'The handwritten C++ kernels remain separately available through `bash bench/run.sh --kernels`.', '']
    args.output.write_text('\n'.join(rows))
    print('\n'.join(rows))


if __name__ == '__main__':
    main()
