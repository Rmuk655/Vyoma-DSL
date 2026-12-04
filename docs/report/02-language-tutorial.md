# 2. Language Tutorial
Author: Praneeth Kodavati

This chapter introduces Vyoma through small, complete programs. Each program
is followed by its real output and a short explanation. The aim is to show the
main ideas quickly, not every rule; section 3 (the reference manual) has the
details.

All programs here were compiled with the `vyoma` driver and run. The commands
assume that `vyoma` is the backend build of the driver (`build-backend/vyoma`
in the repository).

## 2.1 Getting started

The first program prints a greeting.

```vyoma
print("hello, orbit");
```

Save it as `hello.vy`, compile it to a native binary and run it:

```sh
$ vyoma hello.vy -o hello
$ ./hello
hello, orbit
```

A Vyoma program is a list of statements. There is no `main` function: the
statements run from top to bottom. `print` is a built-in function that prints
one value on its own line. Each statement ends with a semicolon.

The driver runs the whole chain: it parses and checks the program, generates
MLIR, optimizes it, lowers it to LLVM IR and calls `clang` to link the result
with the Vyoma runtime library.

The next program declares two variables and prints some arithmetic.

```vyoma
Double x = 1.0;
Int n = 3;
print(x);
print(n);
print(x * n + 0.5);
```

```sh
$ vyoma first.vy -o first
$ ./first
1.000000
3
3.500000
```

Every variable has a declared type. `Int` holds 64-bit integers and `Double`
holds 64-bit floating-point numbers. In `x * n` the `Int` is converted to
`Double`; this is the only implicit conversion in the language. `print` shows
an `Int` as a whole number and a `Double` with six decimal places.

## 2.2 Variables, types and units

Physical quantities have their own types. A number followed directly by a unit
suffix is a unit literal.

```vyoma
// Earth radius and an orbit altitude, with units.
Distance earth_radius = 6378.137km;
Distance semi_major = 7000.0km;
Distance altitude = semi_major - earth_radius;
Angle inclination = 98.2deg;
Duration pass = 10min;
Duration day = 1.0days;
Boolean low = altitude < 1000.0km;
String name = "SSO-1";
print(name);
print(altitude);
print(inclination);
print(day / pass);
print(low);
```

```sh
$ vyoma units.vy -o units
$ ./units
SSO-1
621863.000000
1.713913
144.000000
true
```

The suffixes are `m` and `km` for `Distance`, `deg` and `rad` for `Angle`, and
`s`, `min`, `hours` and `days` for `Duration`. The compiler converts every
quantity to SI base units, so `print` shows metres, radians and seconds:
the altitude is 621863 m and 98.2 degrees is 1.713913 rad. Dividing one
`Duration` by another gives a plain `Double`: a day holds 144 ten-minute
passes. `Boolean` values print as `true` and `false`. Comments start with
`//` or are enclosed in `/* ... */`.

Points in time have the type `Epoch`.

```vyoma
Epoch launch = Epoch("2026-10-01T00:00:00Z");
Epoch contact = launch + 90.0min;
Duration wait = contact - launch;
print(contact);
print(wait);
```

```sh
$ vyoma epochs.vy -o epochs
$ ./epochs
843744600.000000
5400.000000
```

`Epoch("...")` takes an ISO 8601 UTC string. The compiler checks its format and
converts it at compile time. An `Epoch` prints as seconds since J2000. An
`Epoch` plus a `Duration` is an `Epoch`, and the difference of two `Epoch`s is a
`Duration`.

The type checker rejects arithmetic that has no physical meaning. The option
`--check` runs only the front end and the semantic checker:

```vyoma
Distance altitude = 600.0km;
Duration pass = 10min;
Distance wrong = altitude + pass;
Epoch a = Epoch("2026-10-01T00:00:00Z");
Epoch b = a + a;
```

```sh
$ vyoma --check bad_units.vy
3:27: error: cannot apply operator to mismatched units 'Distance' and 'Duration'
5:13: error: cannot add two Epochs
2 semantic error(s)
```

Each error gives the line and column. The checker continues after an error, so
one run reports all of them. A program with errors produces no binary.

## 2.3 Orbits and satellites

An `Orbit` is built from six Keplerian elements, and a `Satellite` is built
from an orbit and optional fields.

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb, mass: 250.0 };
print(sat.orbit.a);
print(sat.orbit.i);
print(sat.mass);
print(sat.drag_coefficient);
sat.mass = 240.0;
print(sat.mass);
```

```sh
$ vyoma orbit.vy -o orbit
$ ./orbit
7000000.000000
1.713913
250.000000
2.200000
240.000000
```

`Keplerian` takes named arguments: semi-major axis `a`, eccentricity `e`,
inclination `i`, right ascension of the ascending node `raan`, argument of
perigee `argp` and true anomaly `nu`. All six are required. The checker
rejects a constant `e` outside `[0, 1)` and a constant `a` that is not
positive.

`Satellite { ... }` is a block initializer. Only `orbit` is required. Missing
fields get defaults, so `drag_coefficient` is 2.2. The fields of an `Orbit`
are read-only, but a satellite's own fields, such as `mass`, can be assigned.

Satellites can also come from a file of two-line element sets (TLEs):

```vyoma
Constellation fleet = LoadTLE("sat.tle");
print(fleet.size);
print(fleet[0].orbit.i);
print(fleet[0].orbit.a);
```

where `sat.tle` contains one object:

```sh
DEMOSAT
1 99999U 26001A   26274.50000000  .00016717  00000-0  10270-3 0  9005
2 99999  51.6416 247.4627 0006703 130.5360 325.0288 15.72125391563537
```

```sh
$ vyoma tle.vy -o tle
$ ./tle
1
0.901316
6730960.676937
```

`LoadTLE` reads the file when the program runs and returns a `Constellation`,
a collection of satellites. The loader turns the mean motion in the TLE into a
semi-major axis of about 6731 km. Propagation is two-body Kepler motion: Vyoma
does not model drag, J2 or other perturbations.

## 2.4 Positions and frames

A satellite's position at an epoch is a vector tagged with its reference
frame.

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb };
Epoch t0 = Epoch("2026-10-01T00:00:00Z");
Epoch t1 = t0 + 15.0min;
SpatialVector<Frame::ECI> r0 = sat.position(t0);
SpatialVector<Frame::ECI> r1 = sat.position(t1);
SpatialVector<Frame::ECEF> r1_ecef = r1.in_frame(Frame::ECEF, t1);
print(r0.magnitude());
print(r1.x);
print(r1.y);
print(r1.z);
print(r1_ecef.x);
print(r1_ecef.y);
print(r1_ecef.z);
print(r0.distance(r1));
```

```sh
$ vyoma position.vy -o position
$ ./position
7006809.247775
-2520702.571277
931807.570487
-6466296.571720
-2330935.061795
1337515.808860
-6466296.571720
6523852.127630
```

`sat.position(t)` gives the position in the Earth-centred inertial frame
(`ECI`). `in_frame(Frame::ECEF, t)` rotates it into the Earth-centred,
Earth-fixed frame at epoch `t`. The rotation is about the z axis, so the z
component does not change. A vector has the components `.x`, `.y` and `.z` (in
metres) and the methods `magnitude`, `unit`, `dot`, `cross` and `distance`.

The frame is part of the type. Mixing frames is a compile-time error:

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb };
Epoch t = Epoch("2026-10-01T00:00:00Z");
SpatialVector<Frame::ECI> r_eci = sat.position(t);
SpatialVector<Frame::ECEF> r_ecef = r_eci.in_frame(Frame::ECEF, t);
Distance d = r_eci.distance(r_ecef);
SpatialVector<Frame::ECI> s = r_eci + r_ecef;
```

```sh
$ vyoma --check bad_frame.vy
6:14: error: frame mismatch in distance(): ECI vs ECEF
7:37: error: frame mismatch in vector operation: ECI vs ECEF
2 semantic error(s)
```

In a general-purpose language both lines compile and give wrong numbers. In
Vyoma the program must convert one vector with `in_frame` first.

## 2.5 Ground stations and elevation

A `GroundStation` is a point on the Earth's surface. The main question in
ground-station analysis is how high the satellite is above the station's
horizon.

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb };
GroundStation shar = GroundStation { latitude: 13.72deg, longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
Epoch t = Epoch("2026-10-01T06:20:00Z");
SpatialVector<Frame::ECEF> sat_pos = sat.position(t).in_frame(Frame::ECEF, t);
SpatialVector<Frame::ENU> local = sat_pos.in_frame(Frame::ENU, shar);
Angle el = sat_pos.elevation(shar, t);
print(el);
print(el >= shar.min_elevation);
print(local.z);
print(sat_pos.distance(shar.position()));
```

```sh
$ vyoma station.vy -o station
$ ./station
0.817257
true
607266.734835
832703.005736
```

`latitude` and `longitude` are required. `min_elevation` is the station's
elevation mask and defaults to 10 degrees. `elevation` needs an `ECEF` vector,
a station and an epoch, and returns an `Angle`: here 0.817 rad, about 47
degrees, so the station can see the satellite. `in_frame(Frame::ENU, shar)`
gives the satellite's position in the station's local east-north-up frame; its
`z` component is the height above the station's horizon plane.
`shar.position()` is the station's own `ECEF` position, so the last line
prints the slant range, about 833 km.

## 2.6 Arrays and networks

`Array<T>` holds values of one type. A `Constellation` holds satellites and a
`GroundNetwork` holds ground stations and targets.

```vyoma
Array<Double> masses = [100.0, 250.0, 75.5];
print(masses[1]);
masses[2] = 80.0;
print(masses[2]);
Array<Int> zeros = Array<Int>(4, 0);
print(zeros[3]);
Orbit low = Keplerian(a: 6900.0km, e: 0.001, i: 51.6deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit high = Keplerian(a: 7200.0km, e: 0.001, i: 98.2deg, raan: 30.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite a = Satellite { orbit: low };
Satellite b = Satellite { orbit: high, mass: 300.0 };
Constellation fleet = [a, b];
GroundStation shar = GroundStation { latitude: 13.72deg, longitude: 80.23deg };
GroundStation delhi = GroundStation { latitude: 28.6deg, longitude: 77.2deg };
GroundNetwork network = [shar, delhi];
print(fleet[1].mass);
fleet[0].mass = 150.0;
print(fleet[0].mass);
print(fleet.size);
print(network.size);
```

```sh
$ vyoma arrays.vy -o arrays
$ ./arrays
250.000000
80.000000
0
300.000000
150.000000
2
2
```

Indexes start at 0. An array literal `[...]` lists the elements, and
`Array<Int>(4, 0)` makes four copies of `0`. A list of satellites is accepted
where a `Constellation` is expected, and a list of stations where a
`GroundNetwork` is expected. `.size` gives the number of members. A member's
fields can be changed (`fleet[0].mass = 150.0;`), but the membership of a
collection cannot.

Every index is checked when the program runs. An index outside the array stops
the program with `Runtime error: array index out of bounds` and the index, the
size and the source line and column.

## 2.7 Sweeps and conditions

Most space-system questions have the same shape: for every satellite, every
station and every time step, compute something and report when a condition
holds. Vyoma writes this as one `sweep` statement. The simplest sweep runs
over time only:

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb };
TimeGrid first_hour = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-01T01:00:00Z") step 15min;
sweep over (t in first_hour) {
    SpatialVector<Frame::ECI> r = sat.position(t);
    print(t);
    print(r.z);
}
```

```sh
$ vyoma timesweep.vy -o timesweep
$ ./timesweep
843739200.000000
-1606410.816880
843740100.000000
-6466296.571720
843741000.000000
-5706468.156282
843741900.000000
22518.319275
843742800.000000
5731877.904460
```

`start to end step dt` builds a `TimeGrid`. Both ends are included, so one
hour at 15-minute steps gives five epochs. The axis variable `t` is an `Epoch`
inside the body.

A sweep can also run over assets only:

```vyoma
Orbit low = Keplerian(a: 6900.0km, e: 0.001, i: 51.6deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit high = Keplerian(a: 7200.0km, e: 0.001, i: 98.2deg, raan: 30.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite a = Satellite { orbit: low, mass: 120.0 };
Satellite b = Satellite { orbit: high, mass: 300.0 };
Constellation fleet = [a, b];
sweep (s in fleet) {
    print(s.mass);
    print(s.orbit.a);
}
```

```sh
$ vyoma assets.vy -o assets
$ ./assets
120.000000
6900000.000000
300.000000
7200000.000000
```

The full form has asset axes and a time axis. This program is the ground
access example of whitepaper §3.1 (`examples/01_ground_access.vy`): it prints
every minute of one day at which the satellite is at least 10 degrees above
the station's horizon, with the slant range.

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
GroundStation shar = GroundStation { latitude: 13.72deg, longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
Constellation fleet = [sat1];
GroundNetwork network = [shar];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 60s;
sweep (s in fleet, g in network) over (t in window) {
    SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);
    SpatialVector<Frame::ECEF> station_pos = g.position();
    Angle el = sat_pos.elevation(g, t);
    when (el >= g.min_elevation) {
        Distance slant_range = sat_pos.distance(station_pos);
        print(t);
        print(slant_range);
    }
}
```

```sh
$ vyoma access.vy -o access
$ ./access
843761820.000000
1951276.055929
843761880.000000
1547853.872691
843761940.000000
1164602.625146
843762000.000000
832703.005736
843762060.000000
640376.312134
...
843806400.000000
1761898.299599
```

The program prints 38 lines: 19 visible minutes in three passes. The epoch
843762000 is 06:20 UTC, the instant used in section 2.5, and it gives the
same slant range.

`when (cond) { ... }` runs its body only for the iterations where the
`Boolean` condition holds. It is allowed only inside a sweep, and `when`
statements can be nested. Variables declared in the body are local to one
iteration.

The order of the iterations is not part of the language. To make this safe,
the checker enforces two rules: assets are read-only inside a sweep, and the
body cannot write to a variable declared outside it.

```vyoma
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb };
Constellation fleet = [sat];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-01T01:00:00Z") step 60s;
Distance last = 0.0km;
sweep (s in fleet) over (t in window) {
    s.mass = 90.0;
    last = s.position(t).magnitude() * 1.0m;
}
```

```sh
$ vyoma --check bad_sweep.vy
7:5: error: cannot assign to read-only variable 's'
8:5: error: cannot assign to outer variable 'last' inside a sweep
2 semantic error(s)
```

Because every iteration is independent, the compiler is free to reorder the
loops, hoist work out of them and mark them as parallel-safe (section 2.9).

## 2.8 Sensors and target tracking

A satellite can carry a `Sensor` and follow an attitude law. This program is
the coverage example of whitepaper §3.2 (`examples/02_constellation_coverage.vy`).

```vyoma
Target target = Target { latitude: 13.72deg, longitude: 80.23deg };
GroundStation station = GroundStation { latitude: 28.6deg, longitude: 77.2deg };
Sensor camera = Sensor { fov: FOV::Circular(half_angle: 15.0deg), boresight: SpatialVector<Frame::Body>(x: 0.0, y: 0.0, z: 1.0), range_limit: 2000.0km };
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit orb2 = Keplerian(a: 7200.0km, e: 0.002, i: 51.6deg, raan: 40.0deg, argp: 0.0deg, nu: 10.0deg);
Satellite sat = Satellite { orbit: orb, primary_sensor: camera, attitude: AttitudeLaw::TargetTracking(target: target) };
Satellite sat2 = Satellite { orbit: orb2, primary_sensor: camera };
Constellation fleet = [sat, sat2];
GroundNetwork targets = [target, station];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 30s;
sweep (s in fleet, tgt in targets) over (t in window) {
    SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);
    SpatialVector<Frame::ECEF> target_pos = tgt.position();
    Distance range = sat_pos.distance(target_pos);
    when (range <= s.primary_sensor.range_limit) {
        Angle el = sat_pos.elevation(tgt, t);
        when (el >= 20.0deg) {
            print(t);
            print(range);
        }
    }
}
```

```sh
$ vyoma coverage.vy -o coverage
$ ./coverage
843761910.000000
1352495.258962
843761940.000000
1164603.102396
843761970.000000
988708.561589
843762000.000000
832703.735008
...
```

The program prints 242 lines. A `Target` is a point of interest on the ground;
it has a position like a station. A `GroundNetwork` can hold both stations and
targets, and the sweep visits each of them. A `Sensor` needs a field of view
(`FOV::Circular(half_angle: ...)`); its `range_limit` defaults to 10000 km.
`AttitudeLaw::TargetTracking(target: target)` points the first satellite at
the target; the default attitude law is `NadirPointing`.

The outer `when` is a cheap range test and the inner `when` is the elevation
test, so the elevation is computed only for satellites in range. This program
uses only the sensor's range limit; a `FOV::Rectangular(azimuth: ..., elevation: ...)`
field of view is accepted but not used for tests. Pointing geometry in the
`Body` frame is out of scope in this version.

## 2.9 Compiler options

The driver has a few options. With no output file, `vyoma prog.vy` is the same
as `vyoma --check prog.vy`: it reports errors and exits with status 0 if there
are none.

| Option | Effect |
|---|---|
| `-o prog` | compile to a native binary |
| `-O0`, `-O1`, `-O2` | optimization level; `-O2` is the default |
| `--no-domain-opts` | turn off the Vyoma domain passes (for comparison) |
| `--parallel` | add the parallel sweep pass (O8); the generated loops are still serial |
| `--check` | parse and check only |
| `--emit-mlir` | print the MLIR produced from the AST |
| `--emit-opt-mlir` | print the MLIR after the optimization passes |
| `--emit-llvm` | print the LLVM IR |
| `--dump-passes` | print the MLIR pass pipeline in use |

`--emit-mlir` shows the IR before optimization. For the program `first.vy`
from section 2.1:

```sh
$ vyoma --emit-mlir first.vy
module {
  func.func @vyoma_main() -> i32 {
    %alloca = memref.alloca() : memref<i64>
    %alloca_0 = memref.alloca() : memref<f64>
    %cst = arith.constant 1.000000e+00 : f64
    memref.store %cst, %alloca_0[] : memref<f64>
    %c3_i64 = arith.constant 3 : i64
    memref.store %c3_i64, %alloca[] : memref<i64>
    %0 = memref.load %alloca_0[] : memref<f64>
    "vyoma.print"(%0) <{type_name = "val"}> : (f64) -> ()
    ...
    %c0_i32 = arith.constant 0 : i32
    return %c0_i32 : i32
  }
}
```

After `-O2` the variables have been promoted out of memory and the arithmetic
has been folded to the constant 3.5:

```sh
$ vyoma -O2 --emit-opt-mlir first.vy
module {
  func.func @vyoma_main() -> i32 {
    %cst = arith.constant 3.500000e+00 : f64
    %c0_i32 = arith.constant 0 : i32
    %c3_i64 = arith.constant 3 : i64
    %cst_0 = arith.constant 1.000000e+00 : f64
    "vyoma.print"(%cst_0) <{type_name = "val"}> : (f64) -> ()
    "vyoma.print"(%c3_i64) <{type_name = "val"}> : (i64) -> ()
    "vyoma.print"(%cst) <{type_name = "val"}> : (f64) -> ()
    return %c0_i32 : i32
  }
}
```

`--emit-llvm` shows that each `vyoma.print` becomes a call into the runtime:

```sh
$ vyoma --emit-llvm first.vy
...
define i32 @vyoma_main() {
  call void @vy_print_f64(double 1.000000e+00)
  call void @vy_print_i64(i64 3)
  call void @vy_print_f64(double 3.500000e+00)
...
```

`--dump-passes` prints the pipeline for the chosen level:

```sh
$ vyoma -O0 --dump-passes access.vy -o access
any(canonicalize{  max-iterations=10 max-num-rewrites=-1 region-simplify=normal test-convergence=false top-down=true})
$ vyoma -O1 --dump-passes access.vy -o access
any(vyoma-orbit-split,vyoma-sweep-schedule,vyoma-strength-reduce,vyoma-tabulate,vyoma-kepler-specialize,vyoma-when-hoist)
```

At `-O2` the pipeline adds slot promotion, CSE, visibility pruning, predictive
step skipping, loop-invariant code motion and dead-symbol removal around the
same domain passes. `--no-domain-opts` keeps only canonicalization, and
`--parallel` appends `vyoma-parallel-sweep` and leaves out step skipping. The optimization level changes
speed, not results: every program in this chapter prints the same output at
`-O0` and `-O2`.

## 2.10 What is not in the language

Vyoma has no `if`, `else`, `while`, `for`, `break`, `continue` or `return`,
and no user-defined functions (decision L20 in section 5). A program is a list
of declarations, assignments, built-in calls such as `print`, blocks, `sweep`
statements and `when` statements.

This is a deliberate choice. Repetition in a space-system analysis is almost
always a loop over satellites, stations and time, and `sweep` expresses that
loop with its meaning visible to the compiler. Conditions are almost always
filters on one iteration, which is what `when` does. Without general loops and
branches, the compiler knows the shape of every loop nest, and it can check
sweep safety and apply the domain optimizations without alias or control-flow
analysis.

Other limits of this version: propagation is two-body Kepler with no
perturbations, and the `Body` frame for attitude is out of scope. Users cannot define new types; the set of types is fixed and
every type name is a keyword.
