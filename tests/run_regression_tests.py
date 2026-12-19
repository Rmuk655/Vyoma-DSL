#!/usr/bin/env python3
"""Native optimizer regressions, including conservative visibility step skipping."""
import argparse
import os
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
        # ---- Bug-fix regressions (plan.md parts C and E) ----
        levels = [['-O0'], ['-O1'], []]
        orbit_line = 'Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);\n'
        fleet_lines = orbit_line + 'Satellite sat1 = Satellite { orbit: orb };\nConstellation fleet = [sat1];\n'

        def write(name, text):
            source = work / (name + '.vy')
            source.write_bytes(text if isinstance(text, bytes) else text.encode())
            return source

        # Output of the program at each level in `levels`; all levels must agree.
        def outputs(name, text):
            source = write(name, text)
            results = [native(source, flags).decode() for flags in levels]
            assert all(r == results[0] for r in results), (name, results)
            return results[0]

        # The program must compile, then stop with a runtime error naming `needle`.
        def runtime_error(name, text, needle):
            source = write(name, text)
            for flags in levels:
                run([compiler, *flags, '-o', binary, source])
                result = subprocess.run([str(binary)], capture_output=True, timeout=120)
                err = result.stderr.decode()
                assert result.returncode != 0 and needle in err, (name, flags, result.returncode, err)
            return err

        # The driver must exit nonzero with `needle` on stderr.
        def driver_error(arguments, needle):
            result = subprocess.run([str(v) for v in [compiler, *arguments]], capture_output=True, timeout=120)
            err = result.stderr.decode()
            assert result.returncode != 0 and needle in err, (arguments, result.returncode, err)
            return err

        # C9: an identity (+0.0) must keep the Double promotion.
        assert outputs('c9_identity', 'Int a = 1;\na = 7;\nprint((a + 0.0) / 2);\n').startswith('3.5'), 'C9'
        # C8: compound assignment on an element.
        assert outputs('c8_compound', 'Array<Int> a = [1, 2];\nInt i = 0;\na[0] += 1;\na[i + 1] *= 5;\nprint(a[0]);\nprint(a[1]);\n').split() == ['2', '10'], 'C8'
        # C3: Gregorian calendar (2000 is a leap year: Feb 28 to Mar 1 is 2 days).
        assert '172800' in outputs('c3_calendar', 'Duration d = Epoch("2000-03-01T00:00:00Z") - Epoch("2000-02-28T00:00:00Z");\nprint(d);\n'), 'C3'
        # C14: a grid ending at start + 0.3 s with step 0.1 s has 4 samples, 0.7 s has 8.
        for span, count in [('0.3s', 4), ('0.7s', 8)]:
            grid = (fleet_lines + 'Epoch e0 = Epoch("2026-10-01T00:00:00Z");\nTimeGrid w = e0 to e0 + ' + span +
                    ' step 0.1s;\nsweep (s in fleet) over (t in w) {\n    print(t);\n}\n')
            assert len(outputs('c14_grid', grid).splitlines()) == count, ('C14', span)
        # C18: propagate over 7 s at 0.07 s gives 101 states, like a sweep.
        outputs('c18_propagate', orbit_line + 'Array<Orbit> p = orb.propagate(start: Epoch("2026-10-01T00:00:00Z"), duration: 7.0s, step: 0.07s);\nprint(p[100].e);\n')
        # C7: true anomaly read back from an eccentric orbit.
        assert outputs('c7_nu', 'Orbit o = Keplerian(a: 7000.0km, e: 0.9, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 5.0deg);\nprint(o.nu);\n').startswith('0.08726'), 'C7'
        # C19: near-parabolic orbit; every level must agree (outputs() checks it).
        outputs('c19_high_e', 'Orbit o = Keplerian(a: 70000.0km, e: 0.995, i: 10.0deg, raan: 0.0deg, argp: 0.0deg, nu: 1.0deg);\n'
                'Satellite s1 = Satellite { orbit: o };\nprint(s1.position(Epoch("2000-01-01T12:10:00Z")).x);\n')
        # C10, C20, C24: Int for Double fields, Int eccentricity, distance to a station.
        out = outputs('c24_ground_distance', 'Orbit o = Keplerian(a: 7000.0km, e: 0, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);\n'
                      'Satellite s1 = Satellite { orbit: o, mass: 5 };\nprint(s1.mass);\n'
                      'GroundStation g = GroundStation { latitude: 0.0deg, longitude: 0.0deg, altitude: 0.0m, min_elevation: 10.0deg };\n'
                      'SpatialVector<Frame::ECEF> q = SpatialVector<Frame::ECEF>(x: 6379137.0, y: 0.0, z: 0.0);\nprint(q.distance(g));\n').split()
        assert out[0].startswith('5') and out[1].startswith('1000'), ('C10/C20/C24', out)
        # C15, E4: frame comparison and String equality.
        assert outputs('e4_equality', 'SpatialVector<Frame::ECI> p = SpatialVector<Frame::ECI>(x: 1.0, y: 2.0, z: 3.0);\nprint(p.frame == Frame::ECI);\n'
                       'print("a" == "a");\nprint("a" == "b");\nprint("ab" != "a");\n').split() == ['true', 'true', 'false', 'true'], 'C15/E4'
        # C5: row assignment copies the elements.
        assert outputs('c5_row', 'Array<Array<Double>> m = [[1.0, 2.0], [3.0, 4.0]];\nm[0] = [5.0, 6.0];\nprint(m[0][1]);\nprint(m[1][0]);\n').split()[0].startswith('6'), 'C5'
        # E19: one spelling of zero for tiny values.
        tiny = outputs('e19_tiny', 'print(0.0000001);\nprint(-0.0000001);\nprint(0.000001);\n').split()
        assert tiny[0] == tiny[1] and '-' not in tiny[1] and tiny[2] != tiny[0], ('E19', tiny)
        # E3: Int division by a run-time zero, and INT64_MIN / -1 without a crash.
        runtime_error('e3_div_zero', 'Array<Int> v = [5, 0];\nprint(v[0] / v[1]);\n', 'division by zero at line 2')
        runtime_error('e3_mod_zero', 'Array<Int> v = [5, 0];\nprint(v[0] % v[1]);\n', 'division by zero')
        assert outputs('e3_int_min', 'Array<Int> v = [0, -1];\nInt m = -9223372036854775807 - 1 + v[0];\nprint(m % v[1]);\n').split() == ['0'], 'E3 INT_MIN'
        # C6/C28: negative array size has its own message.
        runtime_error('c28_negative_size', 'Array<Int> v = [-3];\nArray<Int> a = Array<Int>(v[0], 0);\nprint(a[0]);\n', 'array size -3 is negative or too large')
        # C26: a missing file is an error, not an empty collection.
        runtime_error('c26_missing_file', 'GroundNetwork n = LoadGroundStations("' + str(work / 'missing.csv') + '");\nprint(n[0].latitude);\n', 'cannot open')
        # C26: a JSON station file loads the same values as the CSV form; bad JSON is an error.
        stations_csv = work / 'stations.csv'
        stations_csv.write_text('17.4,78.5,500.0,5.0\n-33.9,18.4,0.0,10.0\n')
        stations_json = work / 'stations.json'
        stations_json.write_text('{"stations": [\n  {"name": "a", "latitude": 17.4, "longitude": 78.5, "altitude": 500.0, "min_elevation": 5.0},\n'
                                 '  {"latitude": -33.9, "longitude": 18.4}\n]}\n')
        def station_prog(path):
            return ('GroundNetwork n = LoadGroundStations("' + str(path) + '");\n'
                    'print(n[0].latitude);\nprint(n[0].altitude);\nprint(n[1].longitude);\nprint(n[1].min_elevation);\n')
        assert outputs('c26_csv', station_prog(stations_csv)) == outputs('c26_json', station_prog(stations_json)), 'C26 JSON'
        bad_json = work / 'bad.json'
        bad_json.write_text('[{"latitude": 1.0,}]\n')
        runtime_error('c26_bad_json', station_prog(bad_json), 'invalid ground-station JSON')
        # C23: label of a collection is its variable name.
        assert outputs('c23_label', fleet_lines + 'GroundNetwork net = LoadGroundStations("' + str(stations_csv) + '");\nprint(fleet.label);\nprint(net.label);\n').split() == ['fleet', 'net'], 'C23'
        # E8: inverse of a singular matrix.
        runtime_error('e8_singular', 'Array<Array<Double>> m = [[1.0, 2.0, 3.0], [4.0, 5.0, 6.0], [7.0, 8.0, 9.0]];\nprint(m.inverse()[0][0]);\n', 'nonsingular')
        # E10: unit() of the zero vector.
        runtime_error('e10_zero_unit', 'Array<Double> z = [0.0];\nSpatialVector<Frame::ECI> v = SpatialVector<Frame::ECI>(x: z[0], y: z[0], z: z[0]);\nprint(v.unit().x);\n', 'zero-length vector')
        # E13: a step of zero known only at run time.
        runtime_error('e13_zero_step', fleet_lines + 'Array<Double> a = [0.0];\nDuration d = a[0] * 1.0s;\nEpoch e0 = Epoch("2026-10-01T00:00:00Z");\n'
                      'TimeGrid w = e0 to e0 + 10.0s step d;\nsweep (s in fleet) over (t in w) {\n    print(t);\n}\n', 'step must be positive')
        # E20: a TimeGrid whose start is not before its end, known only at run time.
        runtime_error('e20_grid_order', fleet_lines + 'Array<Double> a = [20.0];\nDuration d = a[0] * 1.0s;\nEpoch e0 = Epoch("2026-10-01T00:00:00Z");\n'
                      'TimeGrid w = e0 + d to e0 step 1.0s;\nsweep (s in fleet) over (t in w) {\n    print(t);\n}\n', 'start must be earlier than end')
        # E14: Keplerian eccentricity known only at run time.
        runtime_error('e14_eccentricity', 'Array<Double> v = [1.5];\nOrbit o = Keplerian(a: 7000.0km, e: v[0], i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);\n'
                      'print(o.e);\n', 'eccentricity e must satisfy')
        # E14: WalkerDelta arguments known only at run time.
        runtime_error('e14_walker', 'Array<Int> v = [7];\nConstellation c = WalkerDelta(sats: v[0], planes: 3, inc: 53.0deg, alt: 550.0km);\n'
                      'print(c[0].position(Epoch("2026-10-01T00:00:00Z")).x);\n', 'WalkerDelta needs positive')
        # E1: the runtime error names the .vy line, at -O0 and -O2.
        runtime_error('e1_position', 'Array<Int> a = [1, 2];\nArray<Int> v = [5];\nprint(a[v[0]]);\n', 'at line 3')
        # E7: a point 3 degrees below the horizon whose line passes under the Earth.
        import math
        station = 6378137.0
        def los(range_m, elevation_deg):
            e = math.radians(elevation_deg)
            x, y = station - range_m * math.sin(-e), range_m * math.cos(e)
            return ('GroundStation g = GroundStation { latitude: 0.0deg, longitude: 0.0deg, altitude: 0.0m, min_elevation: -5.0deg };\n'
                    'SpatialVector<Frame::ECEF> p = SpatialVector<Frame::ECEF>(x: ' + repr(x) + ', y: ' + repr(y) + ', z: 0.0);\n'
                    'print(p.has_line_of_sight(g, Epoch("2026-10-01T00:00:00Z")));\n')
        assert outputs('e7_hidden', los(2000000.0, -3.0)).split() == ['false'], 'E7 hidden'
        assert outputs('e7_visible', los(2000000.0, 10.0)).split() == ['true'], 'E7 visible'
        # C11, C12, C21, E21: example 01 variants must print the same at every level.
        base01 = (ROOT / 'examples/01_ground_access.vy').read_text()
        variants = {
            'c11_conditional_write': base01.replace('    when (el >= g.min_elevation) {',
                '    when (el < -60.0deg) {\n        el = 1.0rad;\n    }\n    when (el >= 10.0deg) {\n        print(el);\n    }\n    when (el >= g.min_elevation) {'),
            'c12_mask_40': base01.replace('min_elevation: 10.0deg', 'min_elevation: 40.0deg').replace('when (el >= g.min_elevation)', 'when (sat_pos.has_line_of_sight(g, t))'),
            'c12_mask_set': base01.replace('min_elevation: 10.0deg', 'min_elevation: 0.0deg').replace('Constellation fleet', 'shar.min_elevation = 40.0deg;\nConstellation fleet')
                .replace('when (el >= g.min_elevation)', 'when (sat_pos.has_line_of_sight(g, t))'),
            'c21_station_print': base01.replace('g.position();\n', 'g.position();\n    print(station_pos.x);\n'),
            'e21_strict_zero': base01.replace('when (el >= g.min_elevation)', 'when (el > 0.0deg)'),
        }
        for name, text in variants.items():
            outputs(name, text)
        # C2/E9: TLE epoch is used; a wrong checksum warns but still loads.
        def tle_line(body):
            total = sum(int(c) if c.isdigit() else (1 if c == '-' else 0) for c in body[:68])
            return body[:68] + str(total % 10)
        l1a = tle_line('1 25544U 98067A   08264.51782528 -.00002182  00000-0 -11606-4 0  292')
        l1b = tle_line('1 25544U 98067A   08265.51782528 -.00002182  00000-0 -11606-4 0  292')
        l2 = tle_line('2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.7212539156353')
        tle = work / 'pair.tle'
        tle.write_text('\n'.join([l1a, l2, l1b, l2]) + '\n')
        tle_prog = ('Constellation c = LoadTLE("' + str(tle) + '");\nEpoch e = Epoch("2008-09-25T00:00:00Z");\n'
                    'print(c[0].position(e).x);\nprint(c[1].position(e).x);\n')
        first, second = outputs('c2_tle_epoch', tle_prog).split()
        assert first != second, 'C2: TLE epoch ignored'
        tle.write_text('\n'.join([l1a, l2[:68] + str((int(l2[68]) + 1) % 10)]) + '\n')
        source = write('e9_checksum', 'Constellation c = LoadTLE("' + str(tle) + '");\nprint(c[0].position(Epoch("2008-09-25T00:00:00Z")).x);\n')
        run([compiler, '-o', binary, source])
        result = subprocess.run([str(binary)], capture_output=True, timeout=120)
        assert result.returncode == 0 and b'wrong checksum' in result.stderr, ('E9', result.stderr)
        # E15, E6: driver argument checks.
        one = write('one', 'print(1);\n')
        two = write('two', 'print(2);\n')
        driver_error([one, two], 'more than one input file')
        driver_error(['--emit-mlir', '--emit-llvm', one], 'conflicting modes')
        driver_error([work], 'is a directory')
        before = one.read_bytes()
        driver_error(['-o', one, one], 'is the input file')
        assert one.read_bytes() == before, 'E6: source overwritten'
        # E17: an out-of-range literal gives one error, no follow-on syntax error; a BOM is skipped.
        err = driver_error(['--check', write('e17_range', 'Int x = 99999999999999999999;\n')], 'integer out of range')
        assert 'syntax error' not in err, ('E17', err)
        # E15: --dump-passes needs a mode that runs the passes.
        driver_error(['--dump-passes', '--check', one], '--dump-passes needs')
        # E20: lexical errors give one message each and no follow-on syntax error.
        err = driver_error(['--check', write('e20_utf8', 'Int x = 1\u00e9;\n')], 'unknown character')
        assert err.count('unknown character') == 1 and 'syntax error' not in err, ('E20 utf8', err)
        for name, text, needle in [('e20_double', 'Double x = 1e999;\n', 'out of range'),
                                   ('e20_escape', 'String s = "a\\q";\n', 'escape'),
                                   ('e20_unit', 'Double x = 3.0parsec;\n', 'unit')]:
            err = driver_error(['--check', write(name, text)], needle)
            assert 'syntax error' not in err, (name, err)
        run([compiler, '--check', write('e17_bom', b'\xef\xbb\xbfprint(1);\n')])
        # E2: a constant index past a literal held in a never-reassigned variable warns at
        # compile time; the program is still accepted and the run-time check stops it.
        e2 = 'Array<Double> masses = [1.0, 2.0, 3.0];\nprint(masses[3]);\n'
        check = subprocess.run([str(compiler), '--check', str(write('e2_index', e2))], capture_output=True, timeout=120)
        assert check.returncode == 0 and "2:7: warning: array index is out of bounds for 'masses'" in check.stderr.decode(), ('E2', check)
        runtime_error('e2_index', e2, 'array index out of bounds')
        e2_reassigned = 'Array<Double> masses = [1.0, 2.0, 3.0];\nmasses = [1.0, 2.0, 3.0, 4.0];\nprint(masses[3]);\n'
        check = subprocess.run([str(compiler), '--check', str(write('e2_reassigned', e2_reassigned))], capture_output=True, timeout=120)
        assert check.returncode == 0 and 'warning' not in check.stderr.decode(), ('E2 reassigned', check)
        # K1: .label of Satellite, GroundStation and Target reads the constructor
        # label; loaders give file labels or generated names.
        labelled = ('GroundStation g = GroundStation { label: "SHAR", latitude: 13.7deg, longitude: 80.2deg };\n'
                    'Target tg = Target { label: "Site", latitude: 1.0deg, longitude: 2.0deg };\n' + orbit_line +
                    'Satellite s1 = Satellite { orbit: orb, label: "Sat-A" };\nprint(g.label);\nprint(tg.label);\nprint(s1.label);\n')
        assert outputs('k1_label', labelled).split() == ['SHAR', 'Site', 'Sat-A'], 'K1 constructor'
        named_csv = work / 'named.csv'
        named_csv.write_text('17.4,78.5,500.0,5.0,Hyderabad\n-33.9,18.4,0.0,10.0\n')
        named_tle = work / 'named.tle'
        named_tle.write_text('\n'.join(['0 ISS (ZARYA)', l1a, l2, l1b, l2]) + '\n')
        assert outputs('k1_tle', 'Constellation c = LoadTLE("' + str(named_tle) + '");\nprint(c[0].label);\nprint(c[1].label);\n').splitlines() == ['ISS (ZARYA)', '25544'], 'K1 TLE'
        assert outputs('k1_loaders', 'GroundNetwork n = LoadGroundStations("' + str(named_csv) + '");\nprint(n[0].label);\nprint(n[1].label);\n'
                       'Constellation w = WalkerDelta(sats: 2, planes: 1, inc: 53.0deg, alt: 550.0km);\nprint(w[1].label);\n').split() == ['Hyderabad', 'station-1', 'sat-1'], 'K1 loaders'
        # K3: in_frame round trips for every frame pair.
        frames = ('GroundStation g = GroundStation { latitude: 17.4deg, longitude: 78.5deg, altitude: 500.0m };\nEpoch e = Epoch("2026-10-01T00:00:00Z");\n'
                  'SpatialVector<Frame::ECI> p = SpatialVector<Frame::ECI>(x: 7000000.0, y: 1000000.0, z: 2000000.0);\n'
                  'SpatialVector<Frame::ECEF> f = p.in_frame(Frame::ECEF, e);\n'
                  'SpatialVector<Frame::ENU> n = p.in_frame(Frame::ENU, g, e);\n'
                  'print((f.in_frame(Frame::ECI, e) - p).magnitude());\n'
                  'print((n.in_frame(Frame::ECI, g, e) - p).magnitude());\n'
                  'print((f.in_frame(Frame::ENU, g).in_frame(Frame::ECEF, g) - f).magnitude());\n'
                  'print((n.in_frame(Frame::ECEF, g) - f).magnitude());\n'
                  'print((f.in_frame(Frame::ENU, g) - n).magnitude());\n'
                  'print((f - p.in_frame(Frame::ECEF, e)).magnitude());\n'
                  'print(f.magnitude() - p.magnitude());\n')
        residuals = [abs(float(x)) for x in outputs('k3_frames', frames).split()]
        assert len(residuals) == 7 and max(residuals) < 1e-6, ('K3', residuals)
        # K7: latitude and longitude known only at run time.
        runtime_error('k7_latitude', 'Array<Double> v = [95.0];\nGroundStation g = GroundStation { latitude: v[0] * 1.0deg, longitude: 0.0deg };\nprint(g.latitude);\n',
                      'latitude 95 deg must be within -90deg and 90deg at line 2')
        runtime_error('k7_longitude', 'Array<Double> v = [400.0];\nGroundStation g = GroundStation { latitude: 0.0deg, longitude: 0.0deg };\ng.longitude = v[0] * 1.0deg;\nprint(g.longitude);\n',
                      'longitude 400 deg must be within -360deg and 360deg at line 3')
        bad_csv = work / 'bad_angle.csv'
        bad_csv.write_text('17.4,78.5,500.0,5.0\n95.0,18.4,0.0,10.0\n')
        runtime_error('k7_file', station_prog(bad_csv), 'station 2 has latitude 95 deg')
        # K5: a shape that may change keeps the run-time check.
        assert outputs('k5_reshaped', 'Array<Array<Double>> m = [[1.0, 2.0, 3.0]];\nm = [[2.0, 0.0], [0.0, 3.0]];\nprint(m.det());\n').split()[0].startswith('6'), 'K5 reshaped'
        runtime_error('k5_runtime', 'Array<Array<Double>> m = [[1.0, 2.0, 3.0]];\nm = [[4.0, 5.0, 6.0]];\nprint(m.det());\n', 'square')
        # K2: Earth orientation data from VYOMA_EOP_FILE or --eop; without it the output is unchanged.
        eop = work / 'eop.txt'
        eop.write_text('2026  9 30  61313   0.200000   0.300000   0.1000000   0.0010000   0.000000   0.000000\n'
                       '2026 10  1  61314   0.200000   0.300000   0.1000000   0.0010000   0.000000   0.000000\n'
                       '2026 10  2  61315   0.200000   0.300000   0.1000000   0.0010000   0.000000   0.000000\n')
        eop_prog = write('k2_eop', 'SpatialVector<Frame::ECI> p = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);\n'
                         'SpatialVector<Frame::ECEF> f = p.in_frame(Frame::ECEF, Epoch("2026-10-01T06:00:00Z"));\nprint(f.x);\nprint(f.y);\nprint(f.z);\n')
        run([compiler, '-o', binary, eop_prog])
        plain = [float(x) for x in run([binary]).split()]
        with_env = subprocess.run([str(binary)], capture_output=True, timeout=120, env={**os.environ, 'VYOMA_EOP_FILE': str(eop)})
        assert with_env.returncode == 0, ('K2 env', with_env.stderr)
        corrected = [float(x) for x in with_env.stdout.split()]
        shift = sum((a - b) ** 2 for a, b in zip(plain, corrected)) ** 0.5
        # 0.1 s of UT1-UTC turns the Earth by about 51 m at 7000 km; polar motion adds about 12 m.
        assert 40.0 < shift < 70.0, ('K2 shift', shift)
        run([compiler, '--eop', eop, '-o', binary, eop_prog])
        assert [float(x) for x in run([binary]).split()] == corrected, 'K2 --eop'
        missing = subprocess.run([str(binary)], capture_output=True, timeout=120, env={**os.environ, 'VYOMA_EOP_FILE': str(work / 'none.txt')})
        assert missing.returncode != 0 and b'cannot open Earth orientation file' in missing.stderr, ('K2 missing', missing.stderr)
        driver_error(['--eop', eop, '--emit-llvm', eop_prog], '--eop is supported only with native compilation')
        # K6: signed Int overflow is a run-time error, and a compile-time error for constants.
        for name, text, line in [('k6_add', 'Array<Int> v = [9223372036854775807];\nprint(v[0] + 1);\n', 2),
                                 ('k6_sub', 'Array<Int> v = [-9223372036854775807];\nInt x = 0;\nx = v[0] - 2;\nprint(x);\n', 3),
                                 ('k6_mul', 'Array<Int> v = [4611686018427387904];\nprint(v[0] * 2);\n', 2),
                                 ('k6_neg', 'Array<Int> v = [-9223372036854775807];\nInt m = v[0] - 1;\nprint(-m);\n', 3),
                                 ('k6_div', 'Array<Int> v = [-9223372036854775807, -1];\nInt m = v[0] - 1;\nprint(m / v[1]);\n', 3)]:
            runtime_error(name, text, 'Int overflow at line ' + str(line))
        assert outputs('k6_no_overflow', 'Array<Int> v = [9223372036854775806, -9223372036854775807];\nprint(v[0] + 1);\nprint(v[1] - 1 + 1);\nprint(v[0] * -1);\n').split() == \
            ['9223372036854775807', '-9223372036854775807', '-9223372036854775806'], 'K6 no overflow'
        const_ovf = write('k6_constant', 'Int x = 9223372036854775807 * 2;\nprint(x);\n')
        assert driver_error(['--check', const_ovf], 'error: Int overflow in constant expression').startswith('1:'), 'K6 constant'
        driver_error(['-o', binary, const_ovf], 'Int overflow in constant expression')
        print('PASS bug-fix regressions (C2-C28, E1-E21, K1-K7)')
    print('all regression tests passed')


if __name__ == '__main__':
    main()
