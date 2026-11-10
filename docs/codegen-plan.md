# Vyoma Code Generation Plan

> **Schedule update (2026-11-03, user-stated):** the dates in this file are the original plan and are deferred. No demo on Nov 3; the **final presentation is Nov 20**. No other new dates are known yet (codegen submission, viva, final report). Treat every Nov 3 / Nov 7 / Nov 9 / Nov 10 / Nov 11 date below as superseded until the new dates are given.
> **Backend status (2026-11-05, branch `feature/vyoma-mlir-codegen`, to be merged into `main`):** `src/mlirgen`, `src/dialect` (31 op definitions, including `print` and typed print ops; opaque `!vyoma.*` types), `src/passes` (O1 to O8 and `--vyoma-pipeline`), `src/lowering` (`--convert-vyoma-sweep-to-loops`, `--convert-vyoma-to-std`), `src/mlirtool` (`vyoma-opt`), `runtime/vyoma_rt.c` and `bench/` build with MLIR 21; `--emit-mlir` and `--emit-opt-mlir` work on all 38 positive fixtures (also under AddressSanitizer), and `bench/run.sh` runs (V0 to V5, 24x to 26x end to end). Backend tests: `tests/run_pass_tests.sh`, `tests/run_codegen_tests.sh`, `tests/run_optimization_tests.sh` (see README.md "Testing and Optimizations"). To do: `--convert-vyoma-sweep-to-loops` ("cannot infer dynamic collection bound") and `--convert-vyoma-to-std` (crash), assigned to Jeshwanth; MLIR O4 (required) and O6 to O8 (optional) are not implemented in the pipeline; the driver ignores `-O0/-O1/-O2`, `--parallel` and `--no-domain-opts`; there is no LLVM-dialect conversion, `--emit-llvm` or `-o`, so no program runs to a binary and T0 is still open; `examples/` is empty. §3.5 below remains the target design: it has `memref` layouts that the implemented dialect lacks.

**Deadline:** Fri Nov 20 (code generation, viva and final presentation are one deliverable date). Internal code freeze Fri Nov 14.
**Weight:** code generation + optimization = 25%, and the MLIR/LLVM link is the project's main USP.
**Companion plans:** `semantic-plan.md` (front end, produces the facts codegen needs), `optimization-plan.md` (passes, lowering to LLVM, runtime, benchmarks).
**Status note (2026-11-05):** see the backend status at the top of this file. The implemented dialect is generic (`vyoma.call`, `construct`, `get_field`, `symbol`, `make_array`, `index`, `const_string`, `cast`, `timegrid`, `sweep`, `yield`, `sat_position`, `elevation`, `sin_elevation`, plus the domain, orbit, print and tabulation ops) with opaque `!vyoma.*` types, so §3.5 below is the target design, not exactly what is built.
**Status note (2026-10-26):** the lexer, AST-building parser, initial semantic checker, and first AST optimization passes are present on `main`. See `CHANGELOG.md` and `semantic-plan.md` for frontend evidence and limitations. This document remains the backend plan; do not interpret planned MLIR/codegen work below as implemented merely because it is specified here. Verify backend/toolchain status against the current repository before claiming completion. The master plan and team assignment are in `full-plan.md`.

---

## 0. Reality check: why this plan starts today

Semantic analysis ends Tue Oct 27 and code generation is due 7 days later. If codegen starts on Oct 27, it will not finish. The plan therefore:

1. **Decouples the backend from the front end with the MLIR file** (§3). The backend team writes and tests against hand-written `.mlir` files, starting now, without waiting for the AST or the checker.
2. **Has 3 people on the backend from today** (Toolchain, Dialect, Kernels). The 4 on the semantic phase (Core, Expressions, Domain, Testing) join the backend after Oct 27 with MLIR generation from the typed AST (§6) and the AST optimizations (`semantic-plan.md` §5). The full assignment of all 7 people is in `full-plan.md` §5.
3. **Defines a vertical slice first** (one tiny program all the way to a running binary), then widens. Anything not on the slice has a cut line (§9).
4. **Pins the minimum that must work by the Nov 14 freeze and on Nov 20**: the whitepaper §3.1 program (ground-station pass analysis) compiled and run, printing results. That is the viva "working example".

Roles are by letter, not by name; the team assigns people. Suggested match to whitepaper roles: Toolchain = a System Integrator, Dialect = a System Architect, Kernels = the other System Architect or Integrator.

---

## 1. Pipeline

```
 .vy source
   | flex lexer + bison parser                                   <- AST-building parser merged on main
   v
 AST                                                             <- semantic-plan.md Part 1
   | semantic passes P1-P4 (names, types, units, frames, sweep)  <- semantic-plan.md Part 2
   v
 typed AST
   | optimization 1 (AST): const fold/prop, DCE, purity, sweep deps  <- semantic-plan.md Part 3
   v
 optimized typed AST
   | MLIRGen (tree walk, in-process, MLIR OpBuilder)             <- this plan, §6
   v
 program.mlir          module of func, scf, cf, arith, math, memref, vector + `vyoma` dialect ops
   | vyoma-opt passes (same binary, or the `vyoma-opt` tool on a .mlir file)
   |   optimization 2 (MLIR): sweep scheduling, tabulation, strength reduction   <- optimization-plan.md §2
   |   canonicalize, CSE, LICM
   |   lower `vyoma` ops -> arith/math/vector/scf/memref/func/runtime calls      <- optimization-plan.md §4
   |   lower scf/cf/memref/arith/math/vector/func -> `llvm` dialect
   v
 program.llvm.mlir
   | mlir-translate --mlir-to-llvmir
   v
 program.ll
   | clang -O2 program.ll runtime/vyoma_rt.c -lm -o program
   v
 native binary
```

The `vyoma` binary links MLIR only when built with `VYOMA_BUILD_BACKEND=ON`. The front end (lexer, parser, AST, checker, AST optimizer) always builds without MLIR, so people who only touch it do not need MLIR installed.

`vyoma` driver: `vyoma file.vy` runs the whole chain by shelling out to `vyoma-opt`, `mlir-translate` and `clang`; flags `--emit-mlir`, `--emit-opt-mlir`, `--emit-llvm`, `-O0`/`-O2`, `-o out`, `--no-domain-opts` (for benchmarking), `--dump-passes`.

---

## 2. Toolchain (Toolchain, day 1, blocks everyone)

* `~/llvm-main` is **only** `LLVM_ENABLE_PROJECTS=clang`, X86. It has no MLIR. **Do not rebuild it for this**: it is the tree for the LLVM PR #230788 deadline (Oct 16 was the due date, but keep it intact for review follow-ups), and WSL has 9 GB RAM.
* Recommended: apt packages `mlir-21-tools libmlir-21-dev llvm-21-dev` (Ubuntu offers 14 to 21; use 21, the newest). This gives `mlir-opt`, `mlir-translate`, `mlir-tblgen`, headers and `MLIRConfig.cmake`. **Everyone installs the same major version.** Ask each member to run `sudo apt install ...` themselves (this plan does not install anything).
* Fallback if the apt packages are broken: build MLIR from source into a new directory (not `~/llvm-main/build`), `-DLLVM_ENABLE_PROJECTS=mlir -DLLVM_TARGETS_TO_BUILD=X86 -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_ASSERTIONS=ON`, `-j4` (9 GB), on the Linux filesystem, not `/mnt/c`. Budget 1 to 2 hours; run it overnight. This costs a day, which is why the apt route is the first attempt.
* The repo lives on `/mnt/c`; MLIR/ODS builds on `/mnt/c` are slow. Everyone builds in a clone on the Linux filesystem (`~/vyoma-build`), pushing to GitHub.
* CMake: add `find_package(MLIR REQUIRED CONFIG)`, a `vyoma-opt` target (`src/dialect`, `src/passes`, `src/lowering`, `src/mlirtool`), keep the existing `vyoma` target buildable **without MLIR** (so people who only touch the front end do not need it). Guard with `option(VYOMA_BUILD_BACKEND ON)`. Update `Makefile` fallback only for the front end.
* Learning path (2 hours each, everyone on the backend): MLIR Toy tutorial chapters 1 to 3 (dialect, ODS ops, rewrite patterns) and 5 to 6 (lowering to LLVM). Skip chapters 4 and 7.

---

## 3. The contract between MLIR generation and the backend

**Everything downstream of MLIRGen sees only an MLIR module.** That module is also what the backend team writes by hand today, so 7 people can work in parallel. The conventions in §3.1 to §3.5 (value representation, control flow, the `vyoma` dialect) are frozen on **Mon Oct 19** (§10) and change only by agreement of Dialect and Core.

Design decision (replaces the earlier text-emission-from-actions design): with an AST, MLIR is produced by a **tree walk using the MLIR C++ `OpBuilder`**, the same pattern as `MLIRGen` in the Toy tutorial. `--emit-mlir` prints the module as text, so hand-written `.mlir` files and generated ones are interchangeable inputs to the rest of the pipeline.

### 3.1 Program shape

* One `builtin.module`.
* The language has no user functions (removed Oct 18). All top-level statements go into one `func.func @vyoma_main() -> i32`, which the runtime `main` calls. Other `func.func` ops are only runtime declarations (`@vy_print_*`, ...).
* A global string table (`llvm.mlir.global` is awkward in text emission, so strings are `vyoma.string "text" : !vyoma.str` constants lowered later).

### 3.2 Value representation (decided once, used by both sides)

All checking has already happened, so the IR does not repeat unit-safety. Quantities are plain numbers in base units. Frames matter to optimisation, so vectors stay frame-typed.

| Vyoma type | MLIR type in emitted text | Notes |
|---|---|---|
| `Int` | `i64` | |
| `Double` | `f64` | |
| `Boolean` | `i1` | |
| `Distance` | `f64` | metres |
| `Angle` | `f64` | radians |
| `Duration` | `f64` | seconds |
| `Epoch` | `f64` | seconds since 2000-01-01T12:00:00Z (J2000). Literal strings parsed **in the front end** (S-D5 validates the shape; constant folding O1a converts it); non-literal strings go through the runtime |
| `TimeGrid` | `!vyoma.grid` | three f64 (start, end, step), lowered to a `vector<3xf64>`. Iteration count = `floor((end - start)/step) + 1` |
| `String` | `!vyoma.str` | pointer + length, immutable; only constants and `print` |
| `SpatialVector<F>` | `!vyoma.vec<F>` | F in `eci, ecef, enu, body`. Lowers to `vector<3xf64>`. Immutable SSA value |
| `Orbit` | `!vyoma.orbit` | immutable. Always normalised to Keplerian elements + epoch: lowers to `vector<7xf64>` = `[a, e, i, raan, argp, M0, t0]`; `CartesianState(...)` checks constant components during semantic analysis when available and validates dynamic state at runtime, then converts inline to this representation with standard arithmetic, math and vector operations |
| `Array<Orbit>` | `memref<?x7xf64>` | one seven-field normalised orbit row per propagation sample |
| `Satellite` | `memref<16xf64>` | mutable aggregate, **copied on assignment** (value semantics; default, record in the evolution log). Column layout in §3.3 |
| `GroundStation`, `Target` | `memref<5xf64>` | `[lat, lon, alt, min_elevation, label_id]` |
| `Sensor` | embedded in `Satellite` columns | `Sensor` as a standalone value is `memref<8xf64>` |
| `FOV` | `vector<3xf64>` | `[kind, a, b]` (kind 0 circular `a=half_angle`; 1 rectangular `a=azimuth, b=elevation`) |
| `AttitudeLaw` | `vector<2xf64>` | `[kind, target_index]` (0 nadir, 1 sun, 2 target tracking) |
| `Constellation` | `memref<?x16xf64>` | one row per satellite; fixed size after creation |
| `GroundNetwork` | `memref<?x5xf64>` | rows as `GroundStation` / `Target`; `GroundAsset` (semantic D5) is this row |
| `Array<T>` (scalar T) | `memref<?xT>` | bounds-checked indexing, see §5 |
| `Array<Array<Double>>` | `memref<?x?xf64>` | dimensions checked at runtime for `mult`, `inverse` |
| `Frame` | `i32` | enum constant (0 ECI, 1 ECEF, 2 ENU, 3 Body); usually folded away |

### 3.3 Satellite row layout (Dialect owns; this is the proposal)

| Col | Field | Col | Field |
|---|---|---|---|
| 0 to 6 | orbit `[a, e, i, raan, argp, M0, t0]` | 11 | sensor present (0/1) |
| 7 | mass | 12 | sensor `range_limit` (m) |
| 8 | drag_coefficient | 13 | sensor FOV kind |
| 9 | attitude kind | 14 | sensor FOV param a |
| 10 | attitude target index | 15 | label_id |

Defaults from `semantic-plan.md` §4.6 are written by the constructor lowering (`Satellite { orbit: o }` emits `memref.alloca` + a `vyoma.make_sat` op that fills defaults), so the semantic table and the layout table must agree: **one shared table (`domain_types`) generates both** if time permits; otherwise T tests that they agree.

### 3.4 Control flow and variables

* **Variables that are never reassigned are plain SSA values** (the AST optimizer marks them, `semantic-plan.md` O1e). This covers almost every variable in sweep bodies, so the domain passes see clean data flow without any memory-to-register pass.
* **Mutated variables are stack slots**: `%x = memref.alloca() : memref<f64>`, reads `memref.load`, writes `memref.store`. A small `mem2reg-lite` (optimization-plan O6) cleans up simple cases; LLVM's `mem2reg` handles the rest after lowering.
* **Settled (L20, confirmed 2026-10-24):** the language has no user functions and no `if`/`while`/`for`/`return`/`break`/`continue`, so none of that is lowered.
* The only control flow in the language is `when` (a conditional) and `sweep` (the only loop). There are no `if`/`else`, `while`, `for`, `break`, `continue` or `return`, so **no `cf` blocks are needed**: a `when` is `scf.if`, and a `sweep` is `vyoma.sweep` and later `scf.for`. This also means a function body has a single exit, which simplifies cleanup.
* `&&` and `||` are **short-circuit**: `scf.if` with the right operand in the else/then region (the AST makes this easy).
* `sweep` is **one `vyoma.sweep` operation with a single region**, not a loop nest (§3.5). This is what lets the middle end choose the loop order.
* `when (c) { ... }` inside a sweep body: `scf.if %c { ... }`.

### 3.5 The `vyoma` dialect (31 op definitions today, including the print ops; Dialect owns the ODS file, `src/dialect/Vyoma.td`)

| Op | Signature | Purity | Meaning |
|---|---|---|---|
| `vyoma.sweep` | `(%sats: memref<?x16xf64>, %stations: memref<?x5xf64>, %grid: !vyoma.grid) { ^bb(%s: index, %g: index, %t: f64): ... vyoma.yield }` | none | the multi-axis iteration, 1+ asset axes, exactly 1 time axis; attribute `axes = ["sat", "station", "time"]` recording kinds and order |
| `vyoma.sat_position` | `(%sat_row: memref<16xf64> or index+memref, %t: f64) -> !vyoma.vec<eci>` | Pure | two-body Kepler propagation of one satellite to time `t` (the expensive op) |
| `vyoma.station_position` | `(%station) -> !vyoma.vec<ecef>` | Pure | geodetic to ECEF (WGS84) |
| `vyoma.frame_matrix` | `(%t: f64) -> vector<9xf64>` | Pure | ECI to ECEF rotation at time `t` (depends only on `t`) |
| `vyoma.rotate` | `(%m: vector<9xf64>, %v: !vyoma.vec<F>) -> !vyoma.vec<G>` | Pure | apply a frame matrix; the result frame is an attribute |
| `vyoma.elevation` | `(%v: !vyoma.vec<ecef>, %station) -> f64` | Pure | elevation angle (rad) of `v` above the station horizon |
| `vyoma.sin_elevation` | `(%v, %station) -> f64` | Pure | `sin(elevation)` without `asin` (introduced by the optimizer, optimization-plan §2.4) |
| `vyoma.orbit_prep` | `(%sat) -> prep` | Pure | satellite-invariant constants (`n`, J2 rates, `sqrt(1-e^2)`, `cos i`, `sin i`); first half of the O3 split, produced by `OrbitPositionSplit` |
| `vyoma.orbit_eval` | `(%prep, %t) -> !vyoma.vec<eci>` | Pure | position at epoch `t` from `orbit_prep` results; second half of the O3 split |
| `vyoma.timegrid` | `(%start, %end, %step) -> !vyoma.timegrid` | Pure | time grid value used as the time axis of a `sweep` |
| `vyoma.yield` | `()` | Terminator | ends a `sweep` body |
| `vyoma.call` | `(%args...) {callee, arg_names}` | none | built-in or domain call by name (`print`, `Keplerian`, ...); not yet `Pure` |
| `vyoma.construct` | `(%args...) {arg_names} -> domain value` | Pure | constructor of a domain value (`Satellite`, `GroundStation`, ...) |
| `vyoma.get_field` | `(%v) {field} -> T` | Pure | attribute read such as `s.mass` |
| `vyoma.symbol` | `() {name} -> enum` | Pure | enum constant such as `Frame::ECI` or `Sensor::None` |
| `vyoma.make_array`, `vyoma.index` | `(%elems...) -> !vyoma.array<T>`, `(%a, %i) -> T` | Pure | array literal and element access |
| `vyoma.const_string` | `() {value} -> !vyoma.string` | Pure | string literal |
| `vyoma.cast` | `(%v) -> U` | Pure | type conversion between domain types (for example array to constellation) |
| `vyoma.has_los` | `(%v, %station) -> i1` | Pure | geometric line of sight above the station's mask |
| `vyoma.print_*` | `print_f64`, `print_i64`, `print_bool`, `print_str` | side effect | lowered to runtime calls |

Vector arithmetic (`+`, `-`, `*`, `dot`, `cross`, `magnitude`, `unit`, `distance`) is **not** dialect ops: it is emitted directly as `arith`/`math` on `vector<3xf64>` (`vector.extract` + arithmetic; helper functions generated once per module). This keeps the dialect small, and `canonicalize` + CSE + LICM then optimise vector math for free. `Pure` (`NoMemoryEffect`) on the domain ops is what enables hoisting.

`Orbit.propagate(start, duration, step)` uses inclusive sampling, matching `SweepToLoops`: `floor(duration / step) + 1` rows. Stage 1 allocates the result and emits an `scf.for` that updates mean anomaly and epoch using standard MLIR operations. The runtime validates the orbit and bounds and computes the checked result count. Dynamic matrix methods keep their storage and result allocation in MLIR; `transpose`, both forms of `mult`, `det` and `inverse` call checked runtime kernels because their dimensions are dynamic. The runtime uses partial pivoting for determinant and inverse and aborts on dimension mismatch or singular inverse.

Everything else in the language maps to standard dialects:

| Vyoma | MLIR |
|---|---|
| `+ - * /` | `arith.addf subf mulf divf` (`addi` ...), `%` is `arith.remsi` |
| `== != < <= > >=` | `arith.cmpf` (ordered) / `arith.cmpi` |
| `&& \|\|` | `arith.andi` / `arith.ori` (eager evaluation, §8 limitation L1) |
| unary `-`, `!` | `arith.negf`, `arith.xori %x, %true` |
| `Int`/`Double` promotion | `arith.sitofp` |
| built-in call (`print`, constructors) | `vyoma.*` op or `func.call` to the runtime |
| array literal / `Array<T>(n, fill)` | `memref.alloc` + stores / a fill loop |
| `a[i]` | bounds check, then `memref.load` (§5) |
| `x.mass`, `x.size` | `memref.load` at a fixed column; `memref.dim` |
| `print` | `vyoma.print_*` |

### 3.6 A concrete example (what the §3.1 program must emit)

```mlir
func.func @vyoma_main() -> i32 {
  %orb = vyoma.make_orbit %a, %e, %i, %raan, %argp, %nu, %t0 : !vyoma.orbit
  %sat1 = memref.alloca() : memref<16xf64>
  vyoma.make_sat %sat1, %orb ... 
  %fleet = memref.alloc() : memref<1x16xf64>  ...
  %grid = vyoma.make_grid %start, %end, %step : !vyoma.grid
  vyoma.sweep (%fleet, %network, %grid) axes = ["sat","station","time"] {
  ^bb0(%s: index, %g: index, %t: f64):
    %sat_pos   = vyoma.sat_position %fleet[%s], %t : !vyoma.vec<eci>
    %m         = vyoma.frame_matrix %t : vector<9xf64>
    %sat_ecef  = vyoma.rotate %m, %sat_pos : !vyoma.vec<ecef>
    %el        = vyoma.elevation %sat_ecef, %network[%g] : f64
    %mask      = memref.load %network[%g, 3] : memref<?x5xf64>
    %ok        = arith.cmpf oge, %el, %mask : f64
    scf.if %ok { ... vyoma.print_f64 %slant ... }
    vyoma.yield
  }
  ...
}
```

The whitepaper's `...` placeholders (`SpatialVector<Frame::ECEF> sat_pos = ...;`) are not valid Vyoma. Programs need real expressions, which requires two **built-ins that the semantic phase must add** (open gap 3 of the design notes; the sooner the better, **tell Domain by Sat Oct 18**):

* `Satellite.position(Epoch) -> SpatialVector<Frame::ECI>` (lowers to `vyoma.sat_position`).
* `GroundStation.position() -> SpatialVector<Frame::ECEF>` and `Target.position()` (lowers to `vyoma.station_position`).

The canonical sweep body then reads: `SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);`. MLIR generation emits `frame_matrix` + `rotate` directly for `in_frame`; there is no separate `in_frame` op.

---

## 4. Work split

The master table for all 7 people across every stage is **`full-plan.md` §5**. Summary of the backend streams:

* **Toolchain (toolchain, driver, runtime):** MLIR install and CMake, `vyoma-opt`, driver stages, C runtime, test runner, OpenMP linking.
* **Dialect (dialect and lowering):** `Vyoma.td` (types, ops, verifiers), type converter, lowering patterns (`optimization-plan.md` §4), naive `SweepToLoops`, layout header, hand-written golden `.mlir` tests.
* **Kernels (kernels and domain passes):** numeric kernels, O1 sweep scheduling, O2 tabulation, O3 expansion, O4 strength reduction (`optimization-plan.md` §2), benchmarks with Testing.
* **Core, Expressions, Domain:** MLIR generation from the typed AST (§6) and the AST optimizations (`semantic-plan.md` §5).
* **Testing:** end-to-end tests, Python reference, differential tests, benchmark harness, demo script.

### Toolchain: build, tool, runtime, driver (integrator)

| Task | Files |
|---|---|
| Install and verify the MLIR toolchain, CMake integration (`VYOMA_BUILD_BACKEND`) | `CMakeLists.txt` |
| `vyoma-opt` tool: registers the dialect + standard dialects, `MlirOptMain`, the named pipeline `--vyoma-pipeline` | `src/mlirtool/vyoma_opt.cpp` |
| Driver glue: `vyoma file.vy` runs front end, backend passes, `mlir-translate`, `clang`; every stage can be dumped; exit codes; temp files | `src/driver/` |
| Domain runtime `runtime/vyoma_rt.c` + `.h`: `main`, print functions, string table, ISO-8601 parser, bounds-failure handler, Cartesian-state validation, `WalkerDelta`/`LoadTLE`/`LoadGroundStations` | `runtime/` |
| `tests/run_codegen_tests.sh` (compile, run, diff stdout) | `tests/` |

### Dialect: dialect and lowering of domain ops (architect)

| Task | Files |
|---|---|
| ODS definition of types and ops (§3.5), verifiers, assembly format, `NoMemoryEffect` traits | `src/dialect/Vyoma.td`, `.cpp` |
| Lowering patterns for every dialect op, type converter | `src/lowering/` |
| Hand-written golden `.mlir` for every Vyoma feature (the backend's own test input, §7) | `tests/codegen/` |

### Kernels: kernels and domain passes

| Task | Files |
|---|---|
| Numeric kernels as MLIR builder helpers: Kepler solve, GMST, geodetic to ECEF, ENU, elevation (`optimization-plan.md` §4.2) | `src/lowering/kernels.cpp` |
| Domain passes (`optimization-plan.md` §2): O1 to O4 first | `src/passes/` |
| Benchmarks (with Testing) | `bench/` |

Dialect and Kernels pair on Oct 19 to settle the kernel interface (what is an op, what is a runtime call).

## 5. Runtime semantics that codegen must get right

* **Bounds checking** (whitepaper §2.2: every read and write is checked): `a[i]` emits `arith.cmpi ult` against `memref.dim` then `cf.cond_br` to a block calling `@vy_bounds_fail(line, col)`. Constant in-range indices are skipped by `canonicalize`.
* **Integer division by zero:** `@vy_div_zero(line, col)` check for `/` and `%` on `Int` (a constant zero divisor is a semantic error, S-U7).
* **Int overflow:** wraps (two's complement); documented, no check.
* **Floating division by zero:** IEEE (inf/NaN), documented.
* **Printing:** `Double` with `%.9g`; `Distance` in metres with suffix `m`, `Angle` in radians with `rad`, `Duration` in seconds with `s`, `Epoch` as ISO-8601 UTC. Quantities print in base units unless the program converts (`print` receives a static kind tag from MLIRGen, taken from the argument's type, so the runtime can add the suffix). Decide the exact formats in the first week; the tester's golden files depend on them.
* **Evaluation order:** left to right for arguments and operands.
* **Memory:** arrays and constellations are `memref.alloc`; freed at the end of the scope that declared them by MLIRGen (`memref.dealloc`; there are no early `return`s, so no cleanup blocks). Leaks of main-program arrays are acceptable but ASan reports them: use `ASAN_OPTIONS=detect_leaks=0` for end-to-end runs, and test leaks on small programs only.

---

## 6. MLIR generation from the typed AST (Core, Expressions, Domain; skeletons from Oct 25, bulk Oct 28 to Nov 1)

`MLIRGen` (`src/mlirgen/mlirgen.{h,cpp}`) walks the optimized typed AST (`semantic-plan.md` Parts 1 to 3) and builds the module with `mlir::OpBuilder`. It is a visitor with one method per node kind, as in the Toy tutorial (chapter 2). Because every `Expr` already carries `type`, `cv` (constant), flags and `deps`, generation is mostly one line per node:

```cpp
mlir::Value MLIRGen::gen(Binary* e)       // Expressions
{ auto l = gen(e->l), r = gen(e->r);  return builder.create<arith::AddFOp>(loc(e), l, r); }  // chosen by e->type
```

* Entry: `mlir::OwningOpRef<ModuleOp> generate(Program&)`. Nothing is generated if any lexical, syntax or semantic error was reported.
* Constants: if `e->cv` is set, emit `arith.constant` and do not visit the children.
* A symbol table maps `Symbol*` to its `mlir::Value` (SSA variable) or to its slot `memref` (mutated variable).
* Unsupported constructs produce `error: <construct> is not supported by the backend` with a location (for example `Frame::Body` conversions), never a crash.

| Owner | Generates |
|---|---|
| **Core** | module and `func.func`, `@vyoma_main` for top-level statements, declarations, assignment and compound assignment (already desugared by the parser), `print`, slot allocation for mutated variables and sweep reductions, memory cleanup |
| **Expressions** | literals, unary/binary operators (operator chosen from `e->type`: `Epoch - Epoch` is `arith.subf`, `Int*Double` inserts `sitofp`), short-circuit `&&`/`||`, comparison, indexing with the bounds check, array literals, `Range` (`vyoma.make_grid`) |
| **Domain** | block initialisers (`make_sat`, `make_station`), constructors and built-ins (`Keplerian`, `CartesianState`, `WalkerDelta`, `LoadTLE`, `LoadGroundStations`), vector methods, `in_frame`, `elevation`, `has_line_of_sight`, `propagate`, member access to domain attributes, **`sweep`/`when`** (builds `vyoma.sweep` with a region, binds `s`, `g`, `t` to its block arguments, `scf.if` for `when`) |

Short-circuit `&&`/`||` is straightforward in a tree walk, and with no loops other than `sweep` the statement generator is small.

Budget **4 days** (Oct 28 to Nov 1). The statement and expression skeletons (Core, Expressions) start Sun Oct 25 against the finished AST, in the `codegen` branch.

---

## 7. Tests (Testing leads, Toolchain provides the runner)

* `tests/codegen/*.mlir` + `.expected`: hand-written MLIR run through `vyoma-opt` and the rest of the chain; stdout compared. Written by Dialect/Kernels from Oct 19; **these keep the backend testable if MLIR generation is late**.
* `tests/codegen/pass/*.vy` + `.expected` (stdout): end-to-end programs. Number formatting fixed by §5.
* `tests/codegen/mlir/*.vy` + `.mlir.expected`: golden `--emit-mlir` output for small programs (checks the §3 conventions and MLIRGen). Changing the contract means regenerating these in the same PR.
* `tests/codegen/opt/*.mlir` + `FileCheck`-style expectation: for passes, run the pass and check the structure (loop order, op placement). `FileCheck` ships with `llvm-21-tools`; if unavailable use `grep`-based checks.
* **Numeric golden tests:** the Python reference (`tests/reference/vyoma_ref.py`) computes positions, elevations and the pass windows for the §3.1 scenario; the compiled program's output must agree within 1e-6 relative (positions) / 1e-9 rad (angles). A disagreement is either a kernel bug or a reference bug; the reference is the tie-breaker, written from the equations independently of the kernels (Kernels writes kernels, Testing writes the reference).
* **Differential optimisation test:** every end-to-end program is compiled with and without `--no-domain-opts` and the outputs must be **identical** (apart from allowed last-bit differences in the strength-reduced elevation test, so the tests print booleans and `Int` counts, not the raw floats that go through the rewritten comparison).
* **Failing programs for the viva** stay semantic failures (already in the semantic test plan); codegen never sees them.
* ASan/UBSan on the runtime C file; `valgrind` on one end-to-end binary.

---

## 8. Known limitations to document (not bugs)

| ID | Limitation |
|---|---|
| L1 | (removed: `&&`/`||` short-circuit, now that an AST exists) |
| L2 | Propagation is two-body Kepler, as in the whitepaper's §3 example; `orbit_prep` is documented in `Vyoma.td` as also computing J2 secular rates, but no J2 kernel exists (`LoadTLE` loads orbital elements only) |
| L3 | Earth rotation uses GMST only (no precession/nutation/polar motion); good to a few hundred metres, enough for access analysis |
| L4 | `Epoch` precision: f64 seconds since J2000 is about 1e-7 s at +30 years |
| L5 | No `Frame::Body` conversions unless time permits (`in_frame(Frame::Body, ...)` is accepted by the checker but the backend rejects it with a clear message). Sensor FOV is circular only |
| L6 | `Satellite` and other assets copy on assignment |

---

## 9. Scope tiers and cut lines

| Tier | Must work by | Contents |
|---|---|---|
| **T0 (slice)** | **Wed Oct 21** | Hand-written `.mlir` with scalar arithmetic and `print` goes through `vyoma-opt` to a running binary. Proves the toolchain, CMake, driver, runtime |
| **T1 (the demo)** | **Fri Nov 14** | Scalars, units, arrays, print; domain ops `sat_position`, `station_position`, `frame_matrix`, `rotate`, `elevation`, `distance`; `sweep` + `when` lowering; the whitepaper §3.1 and §3.2 programs run end to end; **O1 hoisting + O3 elevation strength reduction already applied** |
| **T2** | Tue Nov 17 | Remaining optimisations (Kepler specialisation, constant orbit elements), benchmarks with numbers, §3.3 (conjunction) and §3.4 (eclipse) programs, matrix methods |
| **T3** | Thu Nov 19 | OpenMP parallel sweep (needs the reduction rule, optimization-plan §2.6), affine tiling, SoA layout. Only if T1 and T2 are solid |

**If behind, cut in this order:** T3 entirely; matrix methods (`inverse`, `det`); `WalkerDelta`/`LoadTLE` real implementations (generate in the runtime from fixed parameters); Target/GroundAsset distinction. **Never cut:** the end-to-end §3.1 program, the MLIRGen-to-backend conventions (§3), and two optimisations with measured numbers (the grade depends on them).

---

## 10. Schedule (updated 2026-11-03)

| Date | Toolchain | Dialect | Kernels | Core / Expressions / Domain / Testing |
|---|---|---|---|---|
| Oct 17 to Nov 3 (done) | MLIR toolchain, CMake option, dialect draft, `--emit-mlir` | Dialect draft, MLIR generation (38/38 fixtures) | | AST, semantic analysis, AST optimization 1 |
| Nov 4 to 10 | `vyoma-opt`, runtime, driver stages, T0 slice; lowering patterns, naive `SweepToLoops`; end-to-end §3.1 | Lowering bugs | Kernels | T: golden and end-to-end tests |
| Nov 11 to 13 | Passes on generated IR (O1 to O4), V0 to V3 numbers | | Benchmarks | Optimisation numbers for slides |
| **Fri Nov 14** | **Code freeze**; clean-clone build test | | | |
| Nov 15 to 19 | T2 items; viva rehearsal (2 working, 2 failing); report sections (§11), final videos | | Benchmarks, T3 attempt | Viva packages |
| **Fri Nov 20** | **Submit codegen, viva, final presentation** | | | slides PDF, 2-min design video, 5-min demo video, changelog, LOC per member, tutorial, manual, report, 15-min video |

---

## 11. How this feeds the final report (Nov 20)

| Report section | Source in the plans |
|---|---|
| Compiler architecture (architect) | §1 pipeline, §3 contract, `semantic-plan.md` §4 |
| Development environment (integrator) | §2 toolchain, `scripts/`, CMake targets, CI/test commands |
| Test plan and suites (tester) | §7, `semantic-plan.md` §6 |
| Language evolution (guru) | `docs/language-evolution.md` (add rows: `position()` built-ins, value-semantics copy, D1 to D10) |
| Project plan (manager) | the schedules in the three plans plus what slipped |
| Language tutorial and reference manual | semantic rule IDs and error catalog; the domain type and attribute tables |

---

## 12. Risks

| Risk | Likelihood | Mitigation |
|---|---|---|
| MLIR install or version mismatch costs days | medium | Install on Oct 17 to 18; one major version team-wide; source-build fallback run overnight |
| ODS/tablegen learning curve | high | Toy tutorial first; the dialect grew to 31 op definitions; copy the Toy tutorial's CMake |
| AST or semantic phase late | medium | Backend is tested with hand-written MLIR; MLIRGen is about one line per node; cut line in §9 keeps the demo to §3.1 |
| Numeric disagreement hard to debug | medium | Independent Python reference (Testing), unit tests per kernel |
| `/mnt/c` build slowness | high | Build in the Linux filesystem |
| Three people editing MLIRGen | medium | One file per node family (Core statements, Expressions, Domain), shared header frozen early |
| Everything lands on Nov 14 | high | T0 slice (now Nov 6) and a mid-point integration day (Nov 10) are non-negotiable |
