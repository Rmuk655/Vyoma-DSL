# Vyoma Code Generation Plan

**Deadline:** Tue Nov 3 (code generation + demo). Viva Mon Nov 9. Final Wed Nov 11 (strict).
**Weight:** code generation + optimization = 25%, and the MLIR/LLVM link is the project's main USP.
**Companion plans:** `semantic-plan.md` (front end, produces the facts codegen needs), `optimization-plan.md` (passes, lowering to LLVM, runtime, benchmarks).
**Status note (2026-10-26):** the lexer, AST-building parser, initial semantic checker, and first AST optimization passes are present on `main`. See `CHANGELOG.md` and `semantic-plan.md` for frontend evidence and limitations. This document remains the backend plan; do not interpret planned MLIR/codegen work below as implemented merely because it is specified here. Verify backend/toolchain status against the current repository before claiming completion. The master plan and team assignment are in `full-plan.md`.

---

## 0. Reality check: why this plan starts today

Semantic analysis ends Tue Oct 27 and code generation is due 7 days later. If codegen starts on Oct 27, it will not finish. The plan therefore:

1. **Decouples the backend from the front end with the MLIR file** (§3). The backend team writes and tests against hand-written `.mlir` files, starting now, without waiting for the AST or the checker.
2. **Has 3 people on the backend from today** (Toolchain, Dialect, Kernels). The 4 on the semantic phase (Core, Expressions, Domain, Testing) join the backend after Oct 27 with MLIR generation from the typed AST (§6) and the AST optimizations (`semantic-plan.md` §5). The full assignment of all 7 people is in `full-plan.md` §5.
3. **Defines a vertical slice first** (one tiny program all the way to a running binary), then widens. Anything not on the slice has a cut line (§9).
4. **Pins the minimum that must work on Nov 3 and Nov 9**: the whitepaper §3.1 program (ground-station pass analysis) compiled and run, printing results. That is the viva "working example".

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
| `Orbit` | `!vyoma.orbit` | immutable. Always normalised to Keplerian elements + epoch: lowers to `vector<7xf64>` = `[a, e, i, raan, argp, M0, t0]` (`CartesianState(...)` is converted at construction by `vyoma.orbit_from_cartesian`) |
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

### 3.5 The `vyoma` dialect (about 10 ops; Dialect owns the ODS file, `src/dialect/Vyoma.td`)

| Op | Signature | Purity | Meaning |
|---|---|---|---|
| `vyoma.sweep` | `(%sats: memref<?x16xf64>, %stations: memref<?x5xf64>, %grid: !vyoma.grid) { ^bb(%s: index, %g: index, %t: f64): ... vyoma.yield }` | none | the multi-axis iteration, 1+ asset axes, exactly 1 time axis; attribute `axes = ["sat", "station", "time"]` recording kinds and order |
| `vyoma.sat_position` | `(%sat_row: memref<16xf64> or index+memref, %t: f64) -> !vyoma.vec<eci>` | Pure | Kepler + J2 propagation of one satellite to time `t` (the expensive op) |
| `vyoma.station_position` | `(%station) -> !vyoma.vec<ecef>` | Pure | geodetic to ECEF (WGS84) |
| `vyoma.frame_matrix` | `(%t: f64) -> vector<9xf64>` | Pure | ECI to ECEF rotation at time `t` (depends only on `t`) |
| `vyoma.rotate` | `(%m: vector<9xf64>, %v: !vyoma.vec<F>) -> !vyoma.vec<G>` | Pure | apply a frame matrix; the result frame is an attribute |
| `vyoma.in_frame` | `(%v, %arg...) -> !vyoma.vec<G>` | Pure | high-level form of `v.in_frame(...)`; lowered by canonicalisation into `frame_matrix` + `rotate` (ECI to ECEF) or an ENU transform |
| `vyoma.elevation` | `(%v: !vyoma.vec<ecef>, %station) -> f64` | Pure | elevation angle (rad) of `v` above the station horizon |
| `vyoma.sin_elevation` | `(%v, %station) -> f64` | Pure | `sin(elevation)` without `asin` (introduced by the optimizer, optimization-plan §2.4) |
| `vyoma.has_los` | `(%v, %station) -> i1` | Pure | geometric line of sight above the station's mask |
| `vyoma.orbit_from_cartesian` | `(%pos, %vel) -> !vyoma.orbit` | Pure | state vectors to elements |
| `vyoma.propagate` | `(%orbit, %start, %duration, %step) -> memref<?x...>` | none | `Orbit.propagate`: array of orbit states (Tier 2; cut line §9) |
| `vyoma.print_*` | `print_f64`, `print_i64`, `print_bool`, `print_str` | side effect | lowered to runtime calls |

Vector arithmetic (`+`, `-`, `*`, `dot`, `cross`, `magnitude`, `unit`, `distance`) is **not** dialect ops: it is emitted directly as `arith`/`math` on `vector<3xf64>` (`vector.extract` + arithmetic; helper functions generated once per module). This keeps the dialect small, and `canonicalize` + CSE + LICM then optimise vector math for free. `Pure` (`NoMemoryEffect`) on the domain ops is what enables hoisting.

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

The canonical sweep body then reads: `SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);`.

---

## 4. Work split

The master table for all 7 people across every stage is **`full-plan.md` §5**. Summary of the backend streams:

* **Toolchain (toolchain, driver, runtime):** MLIR install and CMake, `vyoma-opt`, driver stages, C runtime, test runner, OpenMP linking.
* **Dialect (dialect and lowering):** `Vyoma.td` (types, ops, verifiers), type converter, lowering patterns (`optimization-plan.md` §4), naive `SweepToLoops`, layout header, hand-written golden `.mlir` tests.
* **Kernels (kernels and domain passes):** numeric kernels, O1 sweep scheduling, O2 tabulation, O3 expansion, O4 strength reduction (`optimization-plan.md` §2), benchmarks with Testing.
* **Core, Expressions, Domain (from Oct 28; skeletons earlier):** MLIR generation from the typed AST (§6) and the AST optimizations (`semantic-plan.md` §5).
* **Testing:** end-to-end tests, Python reference, differential tests, benchmark harness, demo script.

### Toolchain: build, tool, runtime, driver (integrator)

| Task | Files |
|---|---|
| Install and verify the MLIR toolchain, CMake integration (`VYOMA_BUILD_BACKEND`), `scripts/build-backend.sh` | `CMakeLists.txt`, `scripts/` |
| `vyoma-opt` tool: registers the dialect + standard dialects, `MlirOptMain`, the named pipeline `--vyoma-pipeline` | `src/mlirtool/vyoma_opt.cpp` |
| Driver glue: `vyoma file.vy` runs front end, backend passes, `mlir-translate`, `clang`; every stage can be dumped; exit codes; temp files | `src/driver/` |
| Domain runtime `runtime/vyoma_rt.c` + `.h`: `main`, print functions, string table, ISO-8601 parser, bounds-failure handler, Cartesian-to-Keplerian conversion, `WalkerDelta`/`LoadTLE`/`LoadGroundStations` | `runtime/` |
| `tests/run_codegen_tests.sh` (compile, run, diff stdout) | `tests/` |

### Dialect: dialect and lowering of domain ops (architect)

| Task | Files |
|---|---|
| ODS definition of types and ops (§3.5), verifiers, assembly format, `NoMemoryEffect` traits | `src/dialect/Vyoma.td`, `.cpp` |
| Layout tables (§3.3) and a header shared with the runtime | `include/vyoma/dialect/layout.h` |
| Lowering patterns for every dialect op, type converter | `src/lowering/` |
| Hand-written golden `.mlir` for every Vyoma feature (the backend's own test input, §7) | `tests/backend/` |

### Kernels: kernels and domain passes

| Task | Files |
|---|---|
| Numeric kernels as MLIR builder helpers: Kepler solve, J2 rates, GMST, geodetic to ECEF, ENU, elevation (`optimization-plan.md` §4.2) | `src/lowering/kernels.cpp` |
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

* `tests/backend/*.mlir` + `.expected`: hand-written MLIR run through `vyoma-opt` and the rest of the chain; stdout compared. Written by Dialect/Kernels from Oct 19; **these keep the backend testable if MLIR generation is late**.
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
| L2 | Propagation is two-body Kepler + J2 secular terms; no drag, no SGP4 (`LoadTLE` loads elements, no SGP4 model) |
| L3 | Earth rotation uses GMST only (no precession/nutation/polar motion); good to a few hundred metres, enough for access analysis |
| L4 | `Epoch` precision: f64 seconds since J2000 is about 1e-7 s at +30 years |
| L5 | No `Frame::Body` conversions unless time permits (`in_frame(Frame::Body, ...)` is accepted by the checker but the backend rejects it with a clear message). Sensor FOV is circular only |
| L6 | `Satellite` and other assets copy on assignment |

---

## 9. Scope tiers and cut lines

| Tier | Must work by | Contents |
|---|---|---|
| **T0 (slice)** | **Wed Oct 21** | Hand-written `.mlir` with scalar arithmetic and `print` goes through `vyoma-opt` to a running binary. Proves the toolchain, CMake, driver, runtime |
| **T1 (the demo)** | **Tue Nov 3** | Scalars, units, arrays, print; domain ops `sat_position`, `station_position`, `frame_matrix`, `rotate`, `elevation`, `distance`; `sweep` + `when` lowering; the whitepaper §3.1 and §3.2 programs run end to end; **O1 hoisting + O3 elevation strength reduction already applied** |
| **T2** | Sat Nov 7 | Remaining optimisations (Kepler specialisation, constant orbit elements), benchmarks with numbers, §3.3 (conjunction) and §3.4 (eclipse) programs, `propagate`, matrix methods |
| **T3** | Tue Nov 10 | OpenMP parallel sweep (needs the reduction rule, optimization-plan §2.6), affine tiling, SoA layout. Only if T1 and T2 are solid |

**If behind, cut in this order:** T3 entirely; matrix methods (`inverse`, `det`); `propagate` returning `Array<Orbit>`; `WalkerDelta`/`LoadTLE` real implementations (generate in the runtime from fixed parameters); Target/GroundAsset distinction. **Never cut:** the end-to-end §3.1 program, the MLIRGen-to-backend conventions (§3), and two optimisations with measured numbers (the grade depends on them).

---

## 10. Schedule (today is Sat Oct 17)

| Date | Toolchain | Dialect | Kernels | Core / Expressions / Domain / Testing |
|---|---|---|---|---|
| Sat Oct 17 to Sun 18 | `apt install` MLIR 21; CMake `find_package(MLIR)`; Toy ch. 1 to 3 | Toy ch. 1 to 3; draft `Vyoma.td` (types, `sweep`, `sat_position`) | Toy ch. 1 to 3; write Python reference for Kepler + frames | AST (semantic-plan Part 1). **C: add `position()` built-ins (S-F8)** |
| Mon Oct 19 | **Freeze §3 conventions with Core.** CMake option `VYOMA_BUILD_BACKEND` | Dialect builds, round-trips a hand-written `.mlir` | Kernel interface agreed with Dialect | AST merged and building (parser tests green); decisions D5, D6, D11 |
| Tue Oct 20 | `vyoma-opt` + driver + runtime `main`/print | Lowering of standard-dialect program to LLVM (pipeline) | Hand-written §3.1 `.mlir` | |
| **Wed Oct 21** | **T0 slice done** | | | |
| Thu Oct 22 to Sat 24 | Driver stages, `tests/run_codegen_tests.sh`, runtime functions | Lower `sat_position`, `station_position`, `frame_matrix`, `rotate`, `elevation` | Kernels + hoisting pass v1 on hand-written sweep | Semantic integration (Oct 24) |
| Sun Oct 25 to Mon 26 | `--emit-mlir` plumbing, golden tests | Lower `vyoma.sweep` (naive nest first), `when` | Strength reduction pass; benchmark harness | Core, Expressions: MLIRGen skeletons (statements, expressions) from Oct 25. Semantic freeze Oct 26 noon |
| Tue Oct 27 | | | | **Semantic submitted.** Branch `codegen` created from it |
| Oct 28 to Nov 1 | Integration, bug triage | | Passes on generated (not hand-written) IR | **Core, Expressions, Domain: MLIRGen (§6)** and AST optimizations O1b to O1j, 4 days. T: end-to-end tests |
| Sun Nov 1 to Mon 2 | Clean-clone build test | Lowering bugs | Optimisation numbers for slides | Code freeze **Mon Nov 2 evening** |
| **Tue Nov 3** | | **Submit codegen** | | slides PDF, 2-min design video, 5-min demo video, changelog, LOC per member |
| Nov 4 to 8 | T2 items; viva rehearsal | | Benchmarks, T3 attempt | Viva packages (2 working, 2 failing) |
| Mon Nov 9 | **Viva** | | | |
| Nov 10 to 11 | Report sections (§11), final videos | | | **Final (strict) Nov 11** |

---

## 11. How this feeds the final report (Nov 11)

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
| ODS/tablegen learning curve | high | Toy tutorial first; keep the dialect to about 10 ops; copy the Toy tutorial's CMake |
| AST or semantic phase late | medium | Backend is tested with hand-written MLIR; MLIRGen is about one line per node; cut line in §9 keeps the demo to §3.1 |
| Numeric disagreement hard to debug | medium | Independent Python reference (Testing), unit tests per kernel |
| `/mnt/c` build slowness | high | Build in the Linux filesystem |
| Three people editing MLIRGen | medium | One file per node family (Core statements, Expressions, Domain), shared header frozen early |
| Everything lands on Nov 2 | high | T0 on Oct 21 and the Oct 23 integration day are non-negotiable |
