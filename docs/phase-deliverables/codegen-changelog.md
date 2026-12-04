# Changelog: Code Generation and Optimization Phase

Period: Oct 28 to Nov 12, 2026, branch `feature/vyoma-mlir-codegen`. Generated from `git log`; edit wording as needed.

## Added

| Item | Status | Note |
|---|---|---|
| MLIR generation from the typed AST (`src/mlirgen`) | Done | First version Nov 1; integrated into the driver (`--emit-mlir`) Nov 2 |
| `vyoma` MLIR dialect, TableGen definitions, type parsing and printing | Done | 32 ops, LLVM/MLIR 21 |
| Domain passes O1-O8 | Done | Sweep scheduling and hoisting, per-axis tabulation, orbit prep/eval split, elevation strength reduction, Kepler specialization, `when` hoisting, mem2reg-lite, parallel sweep |
| `vyoma-opt` tool | Done | Runs single passes and the pipeline |
| Lowering: SweepToLoops, VyomaToStd, standard to LLVM dialect, LLVM IR | Done | Nov 6-11 |
| Native binaries via clang and the C runtime (`runtime/vyoma_rt.c`) | Done | Nov 11 |
| Lowering of `sat.orbit.pos/vel`, Sensor, GroundNetwork, ENU frame, TargetTracking | Done | Nov 12 |
| Driver flags `-O0/-O1/-O2`, `--no-domain-opts`, `--parallel`, `--dump-passes`, `--emit-llvm`, `-o` | Done | Nov 12 |
| Backend test runners: pass (48 + 1 known gap), codegen (79), optimization (13), regression (16 checks) | Done | Nov 4 onward |
| Independent numeric reference `tests/reference/vyoma_ref.py` | Done | Nov 12 |
| GitHub Actions CI (front end, backend, ASan) | Done | Automatic runs turned off; run manually |

## Fixed

| Item | Status | Note |
|---|---|---|
| TableGen attribute and argument syntax | Done | Nov 3 |
| MLIR 21 compatibility | Done | Nov 5 |
| SweepToLoops dynamic bounds, VyomaToStd segfault | Done | Nov 6 |
| O1 hoisting check, O4 elevation strength reduction | Done | Nov 11 |

## Known bugs

| Item | Status | Note |
|---|---|---|
| Stale reads at -O2 | Done | Fixed at 0947745 (re-checked 2026-11-14 at -O0/-O1/-O2). Was: `vyoma.get_field` and `vyoma.index` are marked `[Pure]`, so CSE merges a read before `set_field`/`set_index` with the read after it. Whitepaper §3.5 prints `sat.orbit.vel.y` 7500 instead of 7515 after `sat.orbit` is reassigned; `a[0] = 5.0` then `a[0]` reads 1.0. Correct at -O0/-O1 |
| `has_line_of_sight` inside a sweep at -O1/-O2 | Done | Fixed at 0947745 (re-checked 2026-11-14 at -O0/-O1/-O2). Was: Native compile fails: `Vyoma operation remains after standard lowering` (`vyoma.call`/`vyoma.lookup` left after O2 tabulation). Works at -O0 and with `--no-domain-opts`. Breaks the whitepaper's typical access program at the default level |
| Reading a String `label` field (`g.label`, `s.label`) | Partly fixed | Rejected at `--check` since 6325617 (was: native compile failed); the spec allows reading it |
| Compound assignment `+= -= *= /=` | Done | Fixed at 6325617. Was: operator applied twice (`x = 1; x += 10` printed 12) |
| Sweep reduction at -O2 | Done | Fixed at 6325617. Was: the update was dropped at -O2 (printed 0) and applied twice at -O0/-O1 |
| `.elevation` / `has_line_of_sight` in a fleet × network sweep at -O1/-O2 | Done | Fixed at 0947745 (re-checked 2026-11-14 at -O0/-O1/-O2). Was: `vyoma.lookup` indexed by `!vyoma.ground_asset` is not lowered; `tests/optimizations/O4/pass/01_elevation_strength_reduction.vy` fails to build natively |
| `g.position()` in a sweep at -O1/-O2 | Done | Fixed at 0947745 (re-checked 2026-11-14 at -O0/-O1/-O2). Was: `operand #0 does not dominate this use` |
| Runtime error position | Open | The line and column come from the MLIR, not the `.vy` file |
| Declaration without initializer, empty `[]` | Open | `TimeGrid grid;`, `Satellite s;` and `Array<Int> a = [];` pass `--check` and fail in codegen (`Int z;` and `Double z;` compile and read as 0) |
| `v.frame` | Open | `p.frame == Frame::ECI` passes check, codegen fails (op remains) |
| `in_frame` directions | Partly fixed | ECEF to ECI and ENU to ECEF are rejected at `--check` since 6325617. `in_frame(Frame::ECEF)` without an epoch still passes `--check` and fails in codegen |
| TLE epoch ignored | Open | `load_tle` sets t0 = 0 (`vyoma_rt.c:314`, `:439`), so the line-1 epoch has no effect |
| `--parallel` | Open | No SCF-to-OpenMP conversion (`ConvertStandardToLLVM.cpp:57`), so sweeps run serially; sweeps with `print` are never marked parallel-safe |
| Kepler specialization | Open | Every `orbit_eval` gets `solver_mode = "unrolled_fixed8"`; the lowering rejects the other modes (`VyomaToStd.cpp:3268`) |
| Array write then read in a sweep at -O1/-O2 | Open | The read returns the value from before the write |
| Int `/` `%` by a runtime zero | Open | No runtime error; prints a garbage value |
| `String == String` | Open | Passes check, codegen fails |
| Epoch calendar | Open | 30-day months in `vy_epoch_parse` (`vyoma_rt.c:48`); dates after January are days off |
| Use before declaration | Open | Passes `--check` (all top-level names pre-declared, `sema.hpp:125`); codegen fails |
| `-o` equal to input | Open | Overwrites the source file |
| Matrix row assignment | Open | Link error `undefined reference to 'memrefCopy'` |
| Array size | Partly fixed | A negative or huge size aborts (exit 134) with a wrong message and line; no explicit size check |
| Kepler solve, e ≥ 0.995 | Partly fixed | The solve converges at 6325617; `orbit.nu` read-back still uses no Newton step |
| Elevation at zenith, LOS | Partly fixed | Zenith NaN and LOS fixed at 6325617; negative `min_elevation` still ignores the Earth |
| Singular inverse, zero unit | Open | Exact `== 0.0` pivot test; no zero-magnitude check |
| TLE loader | Open | No checksum check; stray line 1 drops the next record |
| AST optimizer types | Partly fixed | Int `==` folding and `Double d = 5; d/2` fixed at 6325617; identities still drop Int-to-Double promotion (`(a + 0.0) / 2` with Int `a` prints 3) |
| `a[0] += 1` | Open | Parser crash on compound assignment to an indexed lvalue |
| Sema gaps reaching codegen | Done | `==` on domain types and `Int(3)` are rejected at `--check` since 6325617 |
| WhenHoisting | Done | Fixed at 6325617. Was: case 2 ran a `when` body once, or broke dominance. `dee9dbe` adds loop unswitching: a guard computed from loop-invariant values is evaluated once before the `scf.for` (test `when_hoist_sweep_invariant`, now a normal pass test) |
| Strength reduction | Open | Ignores conditional reassignment; LOS mask from the constructor only |
| Memory | Open | No `memref.dealloc`; tabulation and matrix results leak |
| TimeGrid count | Open | End point lost to rounding; runtime zero step unchecked |
| Int eccentricity | Open | `e: 0` in `Keplerian` passes `--check`, then every level fails (`Vyoma operation remains after standard lowering`) |
| `Array<Orbit>(n, o)` | Done | Broken at 6325617 (`memref.store` of `vector<7xf64>` into `memref<?x7xf64>`); fixed in `dee9dbe` (re-run 2026-11-20 at -O0 and -O2) |
| Station position in a sweep at -O1/-O2 | Open | `print(station_pos.x)` after `station_pos = g.position()` fails with `operand #0 does not dominate this use` |
| §4.3 predictive step skipping | Done | `StepSkip.cpp` marks time sweeps whose body is a visibility test; `SweepToLoops` emits an `scf.while` that skips samples that cannot become visible |
| §4.5 visibility pruning | Done | `VisibilityPrune.cpp` removes visibility tests proven impossible (`VisibilityAnalysis.h`) |
