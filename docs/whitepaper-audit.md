# Whitepaper §2 Audit Against the Compiler

Checked 2026-11-13 on `feature/vyoma-mlir-codegen` (49a0e2a); fixed bugs re-checked 2026-11-14 on 0947745. About 140 small programs, each run through `vyoma --check`, then compiled with `-o` (default `-O2`) and run, with spot checks at `-O0`/`-O1`. `print` shows base SI units (metres, radians, seconds).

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
| 2.2 | Ragged 2D literal `[[1,2],[3]]` | Partial | Passes check; runtime error `matrix row width 1 does not match expected width 2` |
| 2.2 | `arr.size` | Rejected | Not promised by the spec; no way to get an array's length |
| 2.3 | Units `km m deg rad s min hours days`, integer forms | Works | Converted to base units |
| 2.3 | Unknown unit suffix | Rejected | `unknown unit 'furlongs'` plus a follow-on syntax error |
| 2.3, 2.7 | Same-dimension `+ -`, scaling by a scalar, unary minus | Works | `Distance/Distance` and `Duration/Duration` give Double |
| 2.7 | Mismatched units, `Distance*Distance`, `Distance+Double` | Rejected | `cannot apply operator to mismatched units` |
| 2.3 | `Epoch("…Z")` with a bad date or fractional seconds | Rejected | `Epoch string must match YYYY-MM-DDTHH:MM:SSZ` |
| 2.3, 2.7 | Epoch−Epoch, Epoch±Duration, Duration±Duration, Epoch comparison | Works | |
| 2.3, 2.7 | Epoch+Epoch, Duration−Epoch | Rejected | `cannot add two Epochs` |
| 2.3 | `print(Epoch)` | Works | Prints seconds from J2000; format not in the spec |
| 2.3 | Epoch value | Partial | The runtime uses 30-day months: `2000-04-01T12:00:00Z` is 1 day early, `2026-11-13` 5 days off (`vyoma_rt.c:48`) |
| 2.2 | `Array<T>(n, fill)` with a negative runtime `n` | Partial | No check; out-of-bounds writes succeed |
| — | Use of a variable before its declaration | Partial | Passes `--check`, fails in codegen |
| 2.3 | `TimeGrid start to end step d` | Partial | Inclusive, but `0.3s step 0.1s` drops the end point; literal `step 0s` rejected, runtime 0 runs nothing |
| 2.4 | Satellite (only `orbit` required; `mass`, `drag_coefficient` defaults), full initializer | Works | |
| 2.4 | Satellite missing orbit, unknown/duplicate field, redeclaration | Rejected | |
| 2.4 | Writing a field | Works | Stale read at `-O2` fixed at 0947745 |
| 2.4 | Reading a String `label` | Rejected | Rejected at `--check` since 6325617; spec allows it |
| 2.4 | GroundStation (defaults for `altitude`, `min_elevation`) | Works | |
| 2.4 | GroundStation field of the wrong type | Rejected | Error text names the types since 6325617 |
| 2.4 | Target read/write | Works | Label part is check only |
| 2.4 | Constellation literal, `[i]`, `.size`, element field write | Works | |
| 2.4 | `Constellation.label`, `GroundNetwork.label` | Rejected | Spec lists the attribute |
| 2.4 | Changing collection membership `f[0] = sat1` | Partial | Accepted; spec says immutable |
| 2.4 | `WalkerDelta(sats, planes, inc, alt)` | Works | Uses e = 0.001 |
| 2.4 | `LoadTLE(path)` | Works | Missing file gives size 0, no error |
| 2.4 | `LoadGroundStations(path)` | Partial | Reads CSV/space-separated `lat,lon,alt,minel`, not JSON; missing file gives size 0 |
| 2.4 | GroundNetwork mixing GroundStation and Target | Works | |
| 2.5 | `Frame::ECI/ECEF/ENU`, `Frame` variables | Works | |
| 2.5 | `Frame::Body`, `in_frame(Frame::Body, …)`, Quaternion | Decided difference | I12 |
| 2.5 | SpatialVector construction, `.x .y .z`, read-only components, frame mismatch | Works / Rejected as specified | |
| 2.5 | `v.frame` | Check only | Comparing it fails in codegen; `print` rejects Frame |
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
| 2.8 | `.dot .cross .unit .magnitude` | Works | `unit()` of a zero vector gives NaN |
| 2.8 | `.transpose() .mult() .det() .inverse()` | Works | Singular `inverse()` returns garbage with no error |
| 2.8 | Matrix dimension checks | Partial | Runtime only, even for literal shapes |
| 2.8 | `in_frame(Frame::ECEF, t)` from ECI | Works | |
| 2.8 | `in_frame(Frame::ENU, gs or target)` from ECEF | Works | |
| 2.8 | `in_frame(Frame::ECEF)` without epoch | Partial | Passes check; codegen error |
| 2.8 | ECEF to ECI, ENU to ECEF | Rejected | Rejected at `--check` since 6325617; spec allows them |
| 2.8 | `has_line_of_sight(gs or target, t)` | Works | Outside a sweep |
| 2.8 | `.distance(vec)` | Works | |
| 2.8 | `.distance(groundEntity)` | Rejected | Spec allows it |
| 2.8 | `.elevation(gs, t)` | Works | |
| 2.8 | `orbit.propagate(start, duration, step)` | Works | |
| 2.9 | `sweep … over (t in W)`, `s.position(t)`, `g.position()` | Works | Placeholders replaced: decided difference |
| 2.9 | `when`, nested `when`, nested `sweep` | Works | Sweep-invariant `when` failures at -O1/-O2 fixed at 6325617 |
| 2.9 | `when` outside a sweep, writes to assets or outer variables in a sweep | Rejected as specified | Except `+=`/`*=` on an outer Int or Double, which is allowed as a reduction (`sema.hpp:321`) |
| 2.9 | Sweep reduction `total += x` | Works | Wrong value and loss at `-O2` fixed at 6325617 |
| 2.6 | Compound assignment `+= -= *= /=` | Partial | Double application fixed at 6325617; `a[0] += 1` still crashes `--check` |
| 2.9 | Sweep axes in the wrong order | Partial | Accepted; only the time axis is type-checked |
| 2.9 | `has_line_of_sight` inside a sweep | Works | Failure at `-O1`/`-O2` fixed at 0947745 |
| 2.9 | if/else/while/for/return, user functions | Decided difference | L20 |
| 2.9 | Results leave a sweep only through `print` | Decided difference | |
| — | `sin()` and other math built-ins | Rejected | Not in the spec |
| — | Comments, `{}` block scope | Works | |

## Code bugs (see `plan.md` Part C)

1. Fixed at 0947745: `has_line_of_sight` inside a sweep failed at `-O1`/`-O2`.
2. Comparing `v.frame` fails in codegen. Reading a String `label` is rejected at `--check` since 6325617.
3. `in_frame` lowers only ECI to ECEF and ECEF to ENU. Since 6325617 the other directions are rejected at `--check`, but `in_frame(Frame::ECEF)` without an epoch still passes `--check` and fails later.
4. `.label` on collections and `.distance(groundEntity)` are missing; collection membership is not immutable.
5. `LoadGroundStations` reads CSV, not JSON; both loaders return size 0 for a missing file.
6. Fixed at 6325617: compound assignment applied the operator twice.
7. Fixed at 6325617: a sweep reduction result was lost at `-O2`.
8. Fixed at 0947745: `.elevation` and `has_line_of_sight` in a fleet × network sweep failed at `-O1`/`-O2`.
9. Fixed at 0947745: `g.position()` in a sweep failed at `-O1`/`-O2`.
10. Runtime error messages show the MLIR line, not the `.vy` line.
11. A declaration without an initializer, or an empty `[]`, passes `--check` and fails in codegen.
12. Epoch calendar: 30-day months in `vy_epoch_parse`; `vyoma_ref.py` copies the rule.
13. Use before declaration passes `--check` (`sema.hpp:125` pre-declares all top-level names).
14. Assigning a matrix row fails to link (`memrefCopy`).
15. A negative or huge runtime array size aborts with a wrong message and line; there is no explicit size check.
16. `orbit.nu` read-back is wrong for e > 0. Fixed at 6325617: the Kepler solve diverged for e ≥ 0.995.
17. With a negative `min_elevation`, `has_line_of_sight` ignores the Earth. Fixed at 6325617: elevation NaN and `has_line_of_sight` at the zenith.
18. `inverse()` of a singular matrix returns garbage; `unit()` of a zero vector gives NaN.
19. `LoadTLE` checks no checksum and loses the next record after a stray line 1.
20. `a[0] += 1` crashes `--check`.
21. The AST optimizer turns some Double results into Int (`(a + 0.0) / 2` with Int `a` gives 3). Fixed at 6325617: `Double d = 5; d/2` and Int `==` folding.
22. Fixed at 6325617: `==` on domain types and `Int(3)` are rejected at `--check`.
23. Fixed at 6325617: a sweep write to a block-local outer variable and an axis that shadows a name are rejected.
24. Fixed at 6325617: at -O1/-O2 a `when` body with a sweep-invariant condition ran once, or failed with a dominance error.
25. At -O1/-O2 strength reduction ignores a conditional reassignment, and `has_line_of_sight` uses the constructor mask (or 10°) instead of the current `min_elevation`.
26. An Int eccentricity (`e: 0`) passes `--check` and fails in codegen at every level.
27. Using `g.position()`'s result directly in a sweep (`print(station_pos.x)`) fails at -O1/-O2 with `operand #0 does not dominate this use`.
26. No allocation is freed; long sweeps with matrix results or tabulation grow memory.
27. A TimeGrid can lose its end point to rounding (`0.3s step 0.1s`); a runtime step of 0 runs nothing, silently.

## Reference-manual notes

- `print` shows base SI units; Epochs print as seconds from J2000.
- Matrix dimension and ragged-array checks happen at runtime.
- `WalkerDelta` uses e = 0.001.
- `FOV::Rectangular` is accepted although I12 puts it out of scope (fix the code or the decision).
- Arrays have no `.size`; sweep axis order is not checked.
- Supported `in_frame` directions, unless the code is extended.
- Inside a sweep, `+=` and `*=` on an outer Int or Double are reductions; every other write to an outer variable is rejected.
