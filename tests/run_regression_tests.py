#!/usr/bin/env python3
"""Native optimizer regressions, including conservative visibility step skipping."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


# Run a command and return its stdout; raise with stderr on a nonzero exit.
def run(command):
    result = subprocess.run([str(v) for v in command], capture_output=True, timeout=120)
    if result.returncode:
        raise RuntimeError(f"{' '.join(map(str, command))}\n{result.stderr.decode()}")
    return result.stdout


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('-b', default=ROOT / 'build-backend/vyoma', type=Path)
    args = parser.parse_args()
    compiler = args.b.resolve()
    with tempfile.TemporaryDirectory(prefix='vyoma-regression-') as tmp:
        work = Path(tmp)
        binary = work / 'program'

        # Compile a .vy file to a native binary and return what it prints.
        def native(source, flags=()):
            run([compiler, *flags, '-o', binary, source])
            return run([binary])

        # Mutation programs must print the same output at every optimization level.
        for name in ['mutable_array', 'mutable_orbit']:
            source = ROOT / 'tests/codegen/native' / (name + '.vy')
            expected = source.with_suffix('.expected').read_bytes()
            for flags in [[], ['-O0'], ['-O1'], ['--no-domain-opts'], ['--no-ast-opt']]:
                assert native(source, flags) == expected, (name, flags)
            print('PASS', name, '(default, -O0, -O1, --no-domain-opts, --no-ast-opt)')

        # Step skipping: variants of example 01. The flag says whether the pass
        # should fire (skip_rate in the IR). Output must match --no-domain-opts,
        # and the pass must stay off at -O1, -O0, --parallel and --no-domain-opts.
        base = (ROOT / 'examples/01_ground_access.vy').read_text().replace('step 60s', 'step 10s')
        multi = base.replace('GroundNetwork network = [shar];',
            'GroundStation far = GroundStation { latitude: -30.0deg, longitude: -70.0deg, altitude: 6000.0m, min_elevation: 5.0deg };\n'
            'GroundNetwork network = [shar, far];')
        cases = [
            ('one_day_10s', base, True),
            ('multiple_stations', multi, True),
            ('o4_constant_mask', base.replace('el >= g.min_elevation', 'el >= 10.0deg'), True),
            ('negative_mask', base.replace('el >= g.min_elevation', 'el >= -10.0deg'), True),
            ('outside_print', base.replace('    when (', '    print(t);\n    when ('), False),
            ('mutated_station', base.replace('Constellation fleet', 'shar.altitude = 2000.0m;\nConstellation fleet'), False),
            ('high_eccentricity', base.replace('e: 0.001', 'e: 0.95').replace('a: 7000.0km', 'a: 140000.0km'), False),
            ('wrong_epoch', base.replace('s.position(t)', 's.position(Epoch("2026-10-01T00:00:00Z"))'), False),
            ('nested_condition', base.replace('when (el >= g.min_elevation)', 'when (el >= g.min_elevation && el <= 80.0deg)'), False),
        ]
        for name, text, should_skip in cases:
            source = work / (name + '.vy')
            source.write_text(text)
            ir = run([compiler, '--emit-opt-mlir', source]).decode()
            assert ('skip_rate' in ir) == should_skip, name
            assert native(source) == native(source, ['--no-domain-opts']), name
            if should_skip:
                for flags in [['-O1'], ['-O0'], ['--parallel'], ['--no-domain-opts']]:
                    ir_off = run([compiler, *flags, '--emit-opt-mlir', source]).decode()
                    assert 'skip_rate' not in ir_off, (name, flags)
            print('PASS', name, 'skip=' + str(should_skip))

        # Exercise time-before-station scheduling explicitly: the normal source
        # printer preserves declared station-before-time order. Both variants
        # below use the SAME reordered schedule, so stdout tests the min over
        # stations without conflating it with print-order changes.
        source = work / 'shared.vy'
        source.write_text(multi)
        ir = run([compiler, '--emit-opt-mlir', source]).decode()
        ir = ir.replace('schedule_order = [0, 1, 2]', 'schedule_order = [0, 2, 1]')
        # Re-tag propagation ops with schedule levels to match the new order.
        lines = []
        for line in ir.splitlines():
            line = re.sub(r'schedule_level = \d+ : i64,? ?', '', line).replace(' {}', '')
            level = None
            if '"vyoma.orbit_prep"' in line:
                level = 0
            elif any(op in line for op in ['"vyoma.orbit_eval"', '"vyoma.rotate"']):
                level = 1
            elif '"vyoma.lookup"' in line and '%arg2' in line:
                level = 1
            if level is not None:
                line = line.replace(' : (', f' {{schedule_level = {level} : i64}} : (', 1)
            lines.append(line)
        shared_ir = '\n'.join(lines) + '\n'
        # mlir-translate and clang paths come from the build's CMake cache.
        cache = (compiler.parent / 'CMakeCache.txt').read_text()
        def tool(key):
            return re.search(r'^' + key + r':[^=]+=(.+)$', cache, re.M).group(1)
        wrapper = work / 'main.c'
        wrapper.write_text('extern int vyoma_main(void); int main(void) { return vyoma_main(); }\n')
        # Lower the IR by hand with and without skip_rate; outputs must match.
        shared_outputs = []
        for enabled in [False, True]:
            variant = shared_ir if enabled else re.sub(r', skip_rate = [^,}]+', '', shared_ir)
            mlir = work / 'shared.mlir'
            mlir.write_text(variant)
            loops = run([compiler.with_name('vyoma-opt'), '--convert-vyoma-sweep-to-loops', mlir])
            if enabled:
                assert b'scf.while' in loops and b'arith.minsi' in loops
            mlir.write_bytes(loops)
            llvm_mlir = run([compiler.with_name('vyoma-opt'), '--convert-vyoma-to-std', '--convert-standard-to-llvm', mlir])
            mlir.write_bytes(llvm_mlir)
            ll = work / 'shared.ll'
            ll.write_bytes(run([tool('VYOMA_MLIR_TRANSLATE_EXECUTABLE'), '--mlir-to-llvmir', mlir]))
            run([tool('VYOMA_CLANG_EXECUTABLE'), '-O2', ll, ROOT / 'runtime/vyoma_rt.c', wrapper, '-lm', '-o', binary])
            shared_outputs.append(run([binary]))
        assert shared_outputs[0] and shared_outputs[0] == shared_outputs[1]
        print('PASS shared propagation and minimum skip over inner stations')

        # Hand-written MLIR where the elevation equals the mask exactly.
        boundary = ROOT / 'tests/passes/pass/step_skip_to_loops.mlir'
        lowered = run([compiler.with_name('vyoma-opt'), '--convert-vyoma-sweep-to-loops',
                       '--convert-vyoma-to-std', '--convert-standard-to-llvm', boundary])
        mlir.write_bytes(lowered)
        ll.write_bytes(run([tool('VYOMA_MLIR_TRANSLATE_EXECUTABLE'), '--mlir-to-llvmir', mlir]))
        run([tool('VYOMA_CLANG_EXECUTABLE'), '-O2', ll, ROOT / 'runtime/vyoma_rt.c', wrapper, '-lm', '-o', binary])
        assert run([binary]) == b'4.000000\n5.000000\n6.000000\n7.000000\n8.000000\n'
        print('PASS threshold equality and inclusive final time step')

        # sin_elevation form: same output with and without the step-skip pass.
        sine = ROOT / 'tests/passes/pass/step_skip_sine.mlir'
        sine_outputs = []
        for flags in [[], ['--vyoma-step-skip']]:
            lowered = run([compiler.with_name('vyoma-opt'), *flags,
                           '--convert-vyoma-sweep-to-loops', '--convert-vyoma-to-std',
                           '--convert-standard-to-llvm', sine])
            mlir.write_bytes(lowered)
            ll.write_bytes(run([tool('VYOMA_MLIR_TRANSLATE_EXECUTABLE'), '--mlir-to-llvmir', mlir]))
            run([tool('VYOMA_CLANG_EXECUTABLE'), '-O2', ll, ROOT / 'runtime/vyoma_rt.c', wrapper, '-lm', '-o', binary])
            sine_outputs.append(run([binary]))
        assert sine_outputs[0] and sine_outputs[0] == sine_outputs[1]
        print('PASS sine-elevation predicate output equivalence')

        # A mutation in a sweep must inhibit O1 hoisting as well as CSE.
        source = work / 'sweep_write.vy'
        source.write_text('''Array<Int> indices = [0, 1];
sweep (i in indices) {
    Array<Double> a = [1.0];
    print(a[0]);
    a[0] = 5.0;
    print(a[0]);
}
''')
        expected = b'1.000000\n5.000000\n1.000000\n5.000000\n'
        for flag in ['-O0', '-O1', '-O2']:
            assert native(source, [flag]) == expected, ('sweep_write', flag)
        print('PASS sweep mutation preserves read/write order and iteration state')

        # Visibility pruning: an equatorial orbit can never be seen from 85 deg
        # latitude, so -O2 removes the sweep. Adding a polar satellite keeps it.
        impossible_text = base.replace('i: 98.2deg', 'i: 0.0deg').replace('latitude: 13.72deg', 'latitude: 85.0deg')
        impossible_src = work / 'impossible_visibility.vy'
        impossible_src.write_text(impossible_text)
        ir_opt = run([compiler, '--emit-opt-mlir', impossible_src]).decode()
        ir_o1 = run([compiler, '-O1', '--emit-opt-mlir', impossible_src]).decode()
        ir_no_domain = run([compiler, '--no-domain-opts', '--emit-opt-mlir', impossible_src]).decode()
        assert 'vyoma.sweep' not in ir_opt, 'impossible visibility sweep not pruned at -O2'
        assert 'vyoma.sweep' in ir_o1, 'visibility pruning should not run at -O1'
        assert 'vyoma.sweep' in ir_no_domain, 'visibility pruning should not run with --no-domain-opts'
        assert native(impossible_src) == b'' and native(impossible_src, ['-O0']) == b'', 'impossible_visibility native mismatch'

        mixed_text = (
            impossible_text
            .replace(
                'Satellite sat1 = Satellite { orbit: orb };',
                'Orbit polar_orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);\n'
                'Satellite sat1 = Satellite { orbit: orb };\n'
                'Satellite sat2 = Satellite { orbit: polar_orb };',
            )
            .replace('Constellation fleet = [sat1];', 'Constellation fleet = [sat1, sat2];')
        )
        mixed_src = work / 'mixed_visibility.vy'
        mixed_src.write_text(mixed_text)
        mixed_ir = run([compiler, '--emit-opt-mlir', mixed_src]).decode()
        assert 'vyoma.sweep' in mixed_ir, 'mixed constellation should not prune sweep'
        assert native(mixed_src) == native(mixed_src, ['--no-domain-opts']), 'mixed_visibility native mismatch'
        print('PASS visibility pruning (impossible pruned, -O1/--no-domain-opts/mixed preserved)')
    print('all regression tests passed')


if __name__ == '__main__':
    main()
