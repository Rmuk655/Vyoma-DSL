# Whitepaper §2 Audit Against the Compiler

Checked 2026-11-13 on `feature/vyoma-mlir-codegen` (49a0e2a); fixed bugs re-checked 2026-11-14 on 0947745 and 2026-12-19 on `main` (87688fd plus the 2026-12-19 fixes). About 140 small programs, each run through `vyoma --check`, then compiled with `-o` (default `-O2`) and run, with spot checks at `-O0`/`-O1`. `print` shows base SI units (metres, radians, seconds).

Status: Works / Check only (passes `--check`, fails in codegen) / Rejected / Partial / Decided difference (recorded decision, goes in the reference manual and the evolution log).

| Whitepaper § | Feature | Status | Note |
|---|---|---|---|
| 2.1 | `Int` (64-bit), `+ - * / %` | Works | Out-of-range literal rejected: `integer out of range` |
| 2.1 | `Double` (incl. `1.5e3`), Int/Double mixing | Works | |
| 2.1 | `Boolean`, `true`/`false` | Works | `Bool` not accepted: decided difference |
| 2.1 | `String` literal, escapes, print | Works | `"a"+"b"` rejected (no dynamic strings) |
| 2.1 | `Void` | Decided difference | `variables cannot have type 'Void'`; no functions (L20) |
| 2.2 | `Array<T>` literal, `Array<T>(n, fill)`, element read/write | Works | |
| 2.2 | `Array<Array<Double>>`, `dcm[1][2]` | Works | |
| 2.2 | Bounds checks | Works (runtime only) | Constant out-of-range index not caught at compile time |
| 2.2 | Mixed-type array literal | Rejected | `array elements must have consistent types` |
| 2.2 | Ragged 2D literal `[[1,2],[3]]` | Partial | Passes check as an array; a matrix method on it is a check error, other uses give the runtime error `matrix row width 1 does not match expected width 2` |
| 2.2 | `arr.size` | Rejected | Not promised by the spec; no way to get an array's length |
| 2.3 | Units `km m deg rad s min hours days`, integer forms | Works | Converted to base units |
| 2.3 | Unknown unit suffix | Rejected | `unknown unit 'furlongs'` (no follow-on syntax error) |
| 2.3, 2.7 | Same-dimension `+ -`, scaling by a scalar, unary minus | Works | `Distance/Distance` and `Duration/Duration` give Double |
| 2.7 | Mismatched units, `Distance*Distance`, `Distance+Double` | Rejected | `cannot apply operator to mismatched units` |
| 2.3 | `Epoch("…Z")` with a bad date or fractional seconds | Rejected | `Epoch string must match YYYY-MM-DDTHH:MM:SSZ` |
| 2.3, 2.7 | Epoch−Epoch, Epoch±Duration, Duration±Duration, Epoch comparison | Works | |
| 2.3, 2.7 | Epoch+Epoch, Duration−Epoch | Rejected | `cannot add two Epochs` |
| 2.3 | `print(Epoch)` | Works | Prints seconds from J2000; format not in the spec |
| 2.3 | Epoch value | Works | Proleptic Gregorian calendar, UTC, no leap seconds |
| 2.2 | `Array<T>(n, fill)` with a negative runtime `n` | Works | Runtime error `array size -3 is negative or too large` |
| — | Use of a variable before its declaration | Rejected as specified | |
| 2.3 | `TimeGrid start to end step d` | Works | Inclusive (`0.3s step 0.1s` gives 4 points); literal `step 0s` rejected; a runtime step of 0 or less, or start not before end, is a runtime error |
| 2.4 | Satellite (only `orbit` required; `mass`, `drag_coefficient` defaults), full initializer | Works | |
| 2.4 | Satellite missing orbit, unknown/duplicate field, redeclaration | Rejected | |
| 2.4 | Writing a field | Works | Stale read at `-O2` fixed at 0947745 |
| 2.4 | Reading a String `label` | Works | Read-only `String` (fixed 2026-12-19) |
| 2.4 | GroundStation (defaults for `altitude`, `min_elevation`) | Works | |
| 2.4 | GroundStation field of the wrong type | Rejected | Error text names the types since 6325617 |
| 2.4 | Target read/write | Works | |
| 2.4 | Constellation literal, `[i]`, `.size`, element field write | Works | |
| 2.4 | `Constellation.label`, `GroundNetwork.label` | Works | The variable name, read-only |
| 2.4 | Changing collection membership `f[0] = sat1` | Rejected as specified | `collection membership is immutable` |
| 2.4 | `WalkerDelta(sats, planes, inc, alt)` | Works | Uses e = 0.001 |
| 2.4 | `LoadTLE(path)` | Works | Missing file is a runtime error |
| 2.4 | `LoadGroundStations(path)` | Works | Reads JSON and CSV/space-separated `lat,lon,alt,minel`; missing file or bad JSON is a runtime error |
| 2.4 | GroundNetwork mixing GroundStation and Target | Works | |
| 2.5 | `Frame::ECI/ECEF/ENU`, `Frame` variables | Works | |
| 2.5 | `Frame::Body`, `in_frame(Frame::Body, …)`, Quaternion | Decided difference | I12 |
| 2.5 | SpatialVector construction, `.x .y .z`, read-only components, frame mismatch | Works / Rejected as specified | |
| 2.5 | `v.frame` | Works | Comparison works; `print` rejects Frame |
| 2.5 | `Keplerian(...)` named or positional, its fields; invalid `e`, missing units | Works / Rejected as specified | |
| 2.5 | `CartesianState(pos, vel)`, `.pos .vel`, derived `.a` | Works | ECEF `pos` rejected |
| 2.5 | Orbit, FOV, Sensor fields read-only | Rejected as specified | |
| 2.5 | `FOV::Circular` | Works | |
| 2.5 | `FOV::Rectangular` | Works | I12 says out of scope, but it is accepted and runs |
| 2.5 | Sensor (`fov` required, defaults) | Works | |
| 2.5 | AttitudeLaw Nadir / Sun / TargetTracking | Works | |
| 2.6 | Arithmetic, relational, logical operators, precedence, short-circuit | Works | |
| 2.6 | `%` on Double, `&&` on Int | Rejected as specified | |
| 2.7 | Vector `+ -`, scaling; frame mismatch | Works / Rejected | |
| 2.8 | `.dot .cross .unit .magnitude` | Works | `unit()` of a zero vector is a runtime error |
| 2.8 | `.transpose() .mult() .det() .inverse()` | Works | Singular `inverse()` is a runtime error |
| 2.8 | Matrix dimension checks | Works | At `--check` when shapes are known, at run time otherwise |
| 2.8 | `in_frame(Frame::ECEF, t)` from ECI | Works | |
| 2.8 | `in_frame(Frame::ENU, gs or target)` from ECEF | Works | |
| 2.8 | `in_frame` ECEF to ECI, ENU to ECEF, ECI to ENU, ENU to ECI | Works | Fixed 2026-12-19; each pair round-trips |
| 2.8 | `in_frame(Frame::ECEF)` without epoch | Rejected | `ECI-to-ECEF in_frame() conversion requires an Epoch argument` |
| 2.8 | ECEF to ECI, ENU to ECEF | Rejected | Rejected at `--check` since 6325617; spec allows them |
| 2.8 | `has_line_of_sight(gs or target, t)` | Works | Outside a sweep |
| 2.8 | `.distance(vec)` | Works | |
| 2.8 | `.distance(groundEntity)` | Works | |
| 2.8 | `.elevation(gs, t)` | Works | |
| 2.8 | `orbit.propagate(start, duration, step)` | Works | |
| 2.9 | `sweep … over (t in W)`, `s.position(t)`, `g.position()` | Works | Placeholders replaced: decided difference |
| 2.9 | `when`, nested `when`, nested `sweep` | Works | Sweep-invariant `when` failures at -O1/-O2 fixed at 6325617 |
| 2.9 | `when` outside a sweep, writes to assets or outer variables in a sweep | Rejected as specified | Except `+=`/`*=` on an outer Int or Double, which is allowed as a reduction (`sema.hpp:321`) |
| 2.9 | Sweep reduction `total += x` | Works | Wrong value and loss at `-O2` fixed at 6325617 |
| 2.6 | Compound assignment `+= -= *= /=` | Works | Double application fixed at 6325617; `a[0] += 1` works |
| 2.9 | Sweep axes in any order | Works | Every axis is checked against its collection; any order is allowed (manual rule S-S7) |
| 2.9 | `has_line_of_sight` inside a sweep | Works | Failure at `-O1`/`-O2` fixed at 0947745 |
| 2.9 | if/else/while/for/return, user functions | Decided difference | L20 |
| 2.9 | Results leave a sweep only through `print` | Decided difference | |
| — | `sin()` and other math built-ins | Rejected | Not in the spec |
| — | Comments, `{}` block scope | Works | |

## Code bugs

The code bugs this audit found are fixed (re-checked 2026-12-19), including `label` reads on assets, every `in_frame` direction between ECI, ECEF and ENU, runtime latitude and longitude checks, and compile-time matrix shape checks.

## Reference-manual notes

- `print` shows base SI units; Epochs print as seconds from J2000.
- Matrix dimension and ragged-array checks happen at `--check` when shapes are known, otherwise at runtime.
- `WalkerDelta` uses e = 0.001.
- `FOV::Rectangular` is accepted although I12 puts it out of scope (fix the code or the decision).
- Arrays have no `.size`.
- Supported `in_frame` directions: every pair of ECI, ECEF and ENU; not Body.
- Inside a sweep, `+=` and `*=` on an outer Int or Double are reductions; every other write to an outer variable is rejected.
