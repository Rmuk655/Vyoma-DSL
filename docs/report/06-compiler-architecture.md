# 6. Compiler Architecture
Author: Praneeth Kodavati

## 6.1 Overview

```
 .vy source
   | flex lexer                                   src/lexer
   v
 tokens
   | bison parser, builds the AST                 src/parser
   v
 AST
   | semantic analysis: names, types, units,
   |   frames, sweep/when rules                    src/semantic
   v
 typed AST
   | AST optimization (O1a-O1j): folding, propagation, simplification,
   |   dead code, purity, sweep dependencies       src/semantic
   v
 optimized typed AST
   | MLIR generation (tree walk, OpBuilder)        src/mlirgen, src/dialect
   v
 MLIR module: `vyoma` dialect + func/scf/arith/math/memref/vector
   | domain passes: O3, O6, visibility pruning, O1, O4, step skipping,
   |   O2, O5, O7, canonicalize/CSE/LICM, O8        src/passes
   v
 optimized MLIR module
   | SweepToLoops, VyomaToStd, ConvertStandardToLLVM  src/lowering
   v
 LLVM-dialect MLIR
   | mlir-translate -> LLVM IR -> clang -O2 + runtime/vyoma_rt.c
   v
 native executable
```

| Component | Source | Note |
|---|---|---|
| Lexer, parser, AST | `src/lexer`, `src/parser` | Always built; no MLIR needed |
| Semantic checker, AST optimizer | `src/semantic` | Header-only |
| `vyoma` dialect (30 ops) and MLIR generation | `src/dialect/Vyoma.td`, `src/mlirgen` | Backend build |
| Domain passes | `src/passes` | One MLIR pass per optimization, registered in `PassPipeline.cpp` |
| Lowering | `src/lowering` | `SweepToLoops`, `VyomaToStd`, `ConvertStandardToLLVM`, `TypeConverter`, numeric `kernels.cpp` |
| Runtime | `runtime/vyoma_rt.{c,h}` | Printing, bounds and matrix failures, epoch parsing, TLE and ground-station loading, small matrix kernels |
| Driver | `src/driver` | `vyoma`; also `vyoma-opt` (`src/mlirtool`) |

The `vyoma` driver accepts `--dump-tokens`, `--parse`, `--dump-ast`, `--dump-typed-ast`, `--dump-optimized-ast`, `--dump-constant-propagated-ast`, `--dump-combined-optimized-ast`, `--check` (the default), `--emit-mlir`, `--emit-opt-mlir`, `--emit-llvm`, `-o <exe>`, `-O0/-O1/-O2` (default `-O2`), `--no-domain-opts`, `--no-ast-opt`, `--parallel`, `--dump-passes` and `--eop <file>` (Earth orientation data for a native build). `build/vyoma` contains only the front-end modes; `build-backend/vyoma` contains all of them. If the lexer or parser reports any error, no tree is checked; if any semantic error is reported, no MLIR is generated.

Limits of the implementation: orbit propagation is two-body Kepler (no perturbations); the Earth-fixed frame has precession and nutation, and polar motion and UT1-UTC only when an EOP file is given; the `Body` frame and rectangular-sensor attitude handling are out of scope (decision I12 in the evolution log); of the whitepaper's section 4 techniques, trajectory sharing and interpolation (4.6) and a structure-of-arrays layout (4.4) are not implemented, and `--parallel` marks sweeps but does not lower to OpenMP (see 6.7).

## 6.2 Front end

### Why an AST

Early designs checked meaning inside grammar actions. Building a tree instead avoids mid-rule action tricks, emits short-circuit `&&`/`||` correctly, lets parsing, checking, optimizing and generation run and be tested as separate passes, and turns MLIR generation into a plain tree walk (the pattern of the MLIR Toy tutorial). Semantic errors appear in a stable order and are never mixed with syntax errors. The parser is a bison C-skeleton grammar (`%union`, `%locations`) with a `%destructor` for every pointer type; the lexer passes values through the global `vyoma_lval`.

### Node set (`src/parser/ast.hpp`)

Plain C++ classes with a virtual destructor, public fields and raw owning pointers; every node has `line` and `col`.

| Group | Nodes |
|---|---|
| Program | `ProgramNode { statements }` |
| Helpers | `Argument { name, value }` (name empty when positional), `FieldInit`, `SweepAxis { var_name, collection }`, `TypeNode { type_name, type_params }` |
| Statements | `BlockNode`, `VarDeclNode`, `AssignNode` (compound `+= -= *= /=` are rewritten by the parser to `x = x op e`), `ExprStmtNode`, `SweepStmtNode { iteration_axes, temporal_axis, body }`, `WhenStmtNode { condition, body }` |
| Expressions | `LiteralNode` (`Int Double String Distance Angle Duration Bool`), `IdentifierNode`, `UnaryExprNode`, `BinaryExprNode`, `TimeGridNode { start, end, step }`, `AttributeAccessNode` (also `Frame::ECI`), `MethodCallNode`, `FunctionCallNode`, `ArrayIndexNode`, `TypeConstructorNode` (`Epoch("...")`), `StructInitNode` (`Satellite { ... }`), `ArrayLiteralNode` |

Assignment is a statement, not an expression; the left side is any postfix expression and its legality is checked later (rule S-A1).

Every `ExprNode` carries annotation slots that later phases fill, so the tree is the single data structure from parser to MLIR generation:

```cpp
TypeNode* inferred_type;                       // checked type
const semantic::Type* semantic_type;
semantic::Symbol* resolved_symbol;             // resolved variable or built-in
semantic::ConstVal* constant_value;            // folded value in base units (m, rad, s)
uint32_t flags;                                // ExprPure, ExprReadOnlyPath, ExprConstant, ExprParallelSafe
uint32_t dependencies;                         // bitset of sweep axes the value depends on
bool no_bounds_check;                          // constant in-range index
int orbit_eccentricity_class;                  // 0 circular, 1 e<0.1, 2 e<0.5, 3 otherwise, -1 unknown
```

### Semantic analysis (`src/semantic/sema.hpp`)

`SemanticAnalyzer` runs in three phases, then an annotation pass:

| Phase | What it does |
|---|---|
| Declare | Declares every top-level variable up front (the built-in functions, constructors and constants are registered when the analyzer is created); this is why a use before the declaration passes `--check` (see the known bugs in `docs/CHANGELOG.md`) |
| Type | Walks the statements with a scope stack; resolves identifiers, computes types, folds constants, checks operators, calls, members, constructors, initializers and sweeps |
| Flow | `when` placement (S-S5), sweep write rules (S-S3, S-S4), assignment targets (S-A1, S-A2) |
| Annotate (`SemanticAnnotationPass`) | Sets `is_mutated` on symbols, `ExprPure`, `ExprReadOnlyPath`, `ExprParallelSafe`, and `dependencies` for expressions inside sweeps |

Types, symbols, scopes and diagnostics are in `types.hpp`, `symtab.hpp` and `diag.hpp`. The operator, method and built-in tables are data (`domain_schema.hpp`), so a new method or operator is one table row. Diagnostics carry a rule ID such as `S-U4` (`Epoch + Epoch`) or `S-F2` (mixing frames).

### AST optimization

Run after a successful check; `--no-ast-opt` disables everything except the folding used by the checker, and `--dump-typed-ast` prints the result with annotations.

| ID | Pass | Effect |
|---|---|---|
| O1a | Constant folding | Literals, unit conversions (`km` to metres, `deg` to radians), arithmetic, comparisons, `Epoch(literal)` to seconds since J2000 |
| O1b | Constant propagation | Never-mutated variables initialized from a constant are replaced at their uses |
| O1c | Algebraic simplification | `x*1`, `x+0`, `!!b`, `-(-x)`; `when (true)` replaced by its body, `when (false)` removed |
| O1d | Dead-code elimination | Unused declarations with pure initializers; constant-false `when` bodies |
| O1e | Mutation analysis | Per-variable `is_mutated`; unmutated variables become SSA values in MLIR, mutated ones stack slots |
| O1f | Purity analysis | `ExprPure` |
| O1g | Sweep dependency analysis | `dependencies` bitset per expression: input to MLIR scheduling and tabulation |
| O1h | Reduction detection | Sweeps whose only outer writes are reductions (`+=`, `*=`) and that contain no `print` are marked `ExprParallelSafe` |
| O1i | Constant orbit hints | `orbit_eccentricity_class` on constant `Keplerian(...)` calls; it reaches the `Keplerian` call (as `ecc_class`) but not `orbit_prep` through a `Satellite` |
| O1j | Bounds-check elimination | Constant in-range indices into arrays of known size set `no_bounds_check` |

Each pass is local and checked by differential tests: program output with and without AST optimization must be identical.

## 6.3 MLIR generation and the `vyoma` dialect

Everything downstream of MLIR generation sees only an MLIR module, so passes and lowerings can be tested on hand-written `.mlir` files as well as generated ones. `MLIRGen` (`src/mlirgen/mlirgen.cpp`) walks the optimized typed AST with `mlir::OpBuilder`, one method per node kind: constants (`constant_value`) become `arith.constant`, symbols map to SSA values or to slots, and constructs the backend does not support produce an error with a source location rather than a crash.

### Program shape and control flow

* One `builtin.module`. The language has no user functions, so all top-level statements go into one entry `func.func` (`@vyoma_main`); the other `func.func` ops are runtime declarations.
* Never-reassigned variables are SSA values; reassigned variables are `memref.alloca` slots (promoted by O6 where possible).
* The only control flow is `when` (`scf.if`) and `sweep`. `&&` and `||` short-circuit through `scf.if`.
* A `sweep` is one `vyoma.sweep` operation with a single region, not a loop nest, so the middle end chooses the loop order (6.4). The region arguments are the asset axes and, if present, the time axis.

### Value representation

Quantities are plain numbers in base units (metres, radians, seconds); unit safety was settled by the checker. Vectors stay frame-typed so passes can reason about frames.

| Vyoma type | MLIR type | Note |
|---|---|---|
| `Int`, `Double`, `Boolean` | `i64`, `f64`, `i1` | |
| `Distance`, `Angle`, `Duration` | `f64` | metres, radians, seconds |
| `Epoch` | `f64` | seconds since 2000-01-01T12:00:00Z |
| `TimeGrid` | `!vyoma.timegrid` | `vector<3xf64>` (start, end, step); count `floor((end-start)/step)+1` |
| `String` | `!vyoma.string` | `!llvm.struct<(ptr, i64)>` after lowering |
| `SpatialVector<F>` | `!vyoma.vector<F>` | `vector<3xf64>`, F in `eci, ecef, enu, body` |
| `Orbit` | `!vyoma.orbit` | normalized Keplerian elements `vector<7xf64>` = `[a, e, i, raan, argp, M0, t0]` |
| `Satellite` | `memref<16xf64>` | mutable aggregate, copied on assignment |
| `GroundStation`, `Target` | `memref<5xf64>` | `[lat, lon, alt, min_elevation, label_id]` |
| `Constellation`, `GroundNetwork` | `memref<?x16xf64>`, `memref<?x5xf64>` | one row per asset, fixed size after creation |
| `Array<T>` | `memref<?xT>` (`memref<?x?xf64>` for matrices) | bounds-checked indexing |
| `Frame` | enum constant | usually folded away |

A satellite row holds the orbit in columns 0 to 6, then mass, drag coefficient, attitude kind, attitude target, sensor present, sensor range limit, sensor FOV kind, FOV parameter and label id. Constructors write defaults, so the semantic table and the layout must agree; tests cover this.

### The dialect (`src/dialect/Vyoma.td`)

30 operations. Domain ops are declared `Pure` (`NoMemoryEffect`) unless noted, which is what lets CSE and loop-invariant code motion move them. Vector arithmetic (`+`, `-`, `dot`, `cross`, ...) is not a dialect op: it is emitted as `arith`/`math` on `vector<3xf64>`.

| Op | Purity | Meaning |
|---|---|---|
| `vyoma.sweep`, `vyoma.yield` | none, terminator | Multi-axis iteration (attributes `n_axes`, `has_time`, `has_print`) and the end of its region |
| `vyoma.sat_position` | Pure | Two-body Kepler propagation of one satellite to time `t` |
| `vyoma.orbit_prep`, `vyoma.orbit_eval` | Pure | Satellite-invariant constants and position at `t`; the two halves produced by the O3 split |
| `vyoma.frame_matrix`, `vyoma.rotate` | Pure | ECI to ECEF rotation at `t` and its application |
| `vyoma.station_position`, `vyoma.station_up_vector` | Pure | Geodetic position (WGS84) and local up vector of a station |
| `vyoma.elevation`, `vyoma.sin_elevation`, `vyoma.has_los`, `vyoma.distance` | Pure | Elevation angle, its sine, line-of-sight above the mask, range |
| `vyoma.timegrid` | Pure | Time grid value |
| `vyoma.construct`, `vyoma.symbol`, `vyoma.make_array`, `vyoma.const_string`, `vyoma.cast` | Pure | Constructors, enum constants, array and string literals, domain casts |
| `vyoma.get_field`, `vyoma.index` | MemRead | Field and element reads |
| `vyoma.set_field`, `vyoma.set_index` | MemWrite | Field and element writes (give mutation its ordering) |
| `vyoma.tabulate`, `vyoma.tabulate_yield`, `vyoma.lookup` | Pure, terminator, Pure | Per-axis tables built by O2 |
| `vyoma.call` | none | Built-in or domain call by name |
| `vyoma.print`, `print_i64`, `print_f64`, `print_bool`, `print_str` | side effect | Lowered to runtime calls |

The remaining language constructs map to standard dialects (`arith`, `math`, `scf`, `memref`, `vector`, `func`). `Orbit.propagate(start, duration, step)` samples inclusively (`floor(duration/step)+1` rows) with an `scf.for`; dynamic matrix methods (`transpose`, `mult`, `det`, `inverse`) call checked runtime kernels that abort on a dimension mismatch or a singular inverse.

### Example

For one satellite, one ground station, a ten-minute `TimeGrid` and `when (s.position(t).in_frame(Frame::ECEF, t).elevation(g, t) > 10.0deg) { print(t); }`, `--emit-mlir` produces this sweep:

```mlir
  "vyoma.sweep"(%8, %10, %15) <{has_print, has_time, n_axes = 2 : i64}> ({
  ^bb0(%arg0: !vyoma.satellite, %arg1: !vyoma.ground_asset, %arg2: f64):
    %16 = "vyoma.sat_position"(%arg0, %arg2) : (!vyoma.satellite, f64) -> !vyoma.vector<eci>
    %17 = "vyoma.symbol"() <{name = "Frame::ECEF"}> : () -> !vyoma.frame
    %18 = "vyoma.frame_matrix"(%arg2) : (f64) -> !vyoma.matrix
    %19 = "vyoma.rotate"(%18, %16) : (!vyoma.matrix, !vyoma.vector<eci>) -> !vyoma.vector<ecef>
    %20 = "vyoma.elevation"(%19, %arg1) : (!vyoma.vector<ecef>, !vyoma.ground_asset) -> f64
    %cst_12 = arith.constant 0.17453292519943295 : f64
    %21 = arith.cmpf ogt, %20, %cst_12 : f64
    scf.if %21 {
      "vyoma.print"(%arg2) <{type_name = "val"}> : (f64) -> ()
    }
    vyoma.yield
  }) : (!vyoma.constellation, !vyoma.ground_network, !vyoma.timegrid) -> ()
```

`in_frame` generates `frame_matrix` + `rotate` directly; there is no separate op.

## 6.4 Domain optimizations (`src/passes`)

### The workload

The whitepaper's central pattern is

```
sweep (s in fleet, g in network) over (t in window) {
    sat_pos = s.position(t).in_frame(Frame::ECEF, t);   // propagate + frame transform
    el      = sat_pos.elevation(g, t);
    when (el >= g.min_elevation) { range = sat_pos.distance(g.position()); print(...); }
}
```

A naive implementation recomputes everything in the innermost iteration. The dependencies are far smaller:

| Quantity | Depends on | Naive repeats | Needed |
|---|---|---|---|
| orbit constants (`n`, `sqrt(1-e^2)`, `cos i`, `sin i`, trig of `raan` and `argp`) | `s` | S x G x T | S |
| satellite position (Kepler solve) | `s, t` | S x G x T | S x T |
| ECI to ECEF matrix | `t` | S x G x T | T |
| station ECEF position, local up, `sin(mask)` | `g` | S x G x T | G |
| elevation test | `s, g, t` | S x G x T | S x G x T (cheap after O4) |

### Passes

| ID | Flag | Pass | What it does |
|---|---|---|---|
| O1 | `--vyoma-sweep-schedule` | `SweepSchedule.cpp` | Computes, from the IR, which sweep axes each op depends on and places each pure op at the shallowest loop level binding all its operands; records `schedule_order` and `schedule_level`. The canonical order puts time outermost when the sweep has no `print` |
| O2 | `--vyoma-tabulate` | `PerAxisTabulation.cpp` | Values depending on one inner axis (station position, up vector, `sin(mask)`, `orbit_prep`) are computed once per element into a table before the loop nest (`vyoma.tabulate`) and read with `vyoma.lookup` |
| O3 | `--vyoma-orbit-split` | `OrbitSplit.cpp` | Expands `sat_position` into `orbit_prep` (per satellite) and `orbit_eval` (per satellite and time) so O1/O2 hoist the preparation out of the time loop. `orbit_prep` yields a 13-element vector `[a, e, n, sqrt(1-e^2), cos i, sin i, cos raan, sin raan, cos argp, sin argp, M0, t0, ecc_class]` |
| O4 | `--vyoma-strength-reduce` | `StrengthReduction.cpp` | Rewrites `elevation(...) >= mask` into `x = u.d >= 0 && x^2 >= sin^2(mask) d.d` (and the negative-mask form), plus a `d.d > 0` guard so a satellite at the station stays false as with `asin(0/0)`. Removes `asin`, `sqrt` and the division. If the elevation is also used elsewhere, the original op stays for those uses |
| O5 | `--vyoma-kepler-specialize` | `KeplerSpecialize.cpp` | Selects `solver_mode` on `orbit_eval` from the eccentricity class: circular closed form, low-eccentricity, or fixed-iteration Newton (`unrolled_fixed8`). Driver programs normally get `unrolled_fixed8` |
| O6 | `--vyoma-mem2reg-lite` | `Mem2RegLite.cpp` | Forwards stores to loads of non-escaping `memref.alloca` slots and removes the slots; LLVM's `mem2reg` does the rest after lowering |
| O7 | `--vyoma-when-hoist` | `WhenHoisting.cpp` | Two patterns. (1) A `when` directly inside a sweep with a constant condition is removed (false) or inlined (true). (2) Loop unswitching: an `scf.for` whose body is only side-effect-free ops (or `vyoma.get_field` reads) on loop-invariant values followed by an `scf.if` without else becomes `scf.if cond { scf.for { ... } }`, so the guard is evaluated once before the loop. After `--convert-vyoma-sweep-to-loops` this puts a guard that depends on the station only in front of the time loop. In the driver pipeline O7 runs before lowering, so pattern 2 only sees `scf.for` loops that already exist inside a sweep body (such as `propagate` loops) |
| O8 | `--vyoma-parallel-sweep` | `ParallelSweep.cpp` | Marks a parallel-safe sweep (no `print`, only reductions, no asset writes) with `parallelized` and `parallel_runtime = "openmp"`; `SweepToLoops` then emits `scf.parallel`. Off by default |
| | `--vyoma-visibility-prune` | `VisibilityPrune.cpp` | Whitepaper 4.5: for constant Keplerian elements and station fields proves that a satellite can never reach the mask (a cone test on the orbit's latitude band and minimum range), replaces the predicate with false and removes the dead guard. Gives up on any mutation, opaque call or escaping store |
| | `--vyoma-step-skip` | `StepSkip.cpp` | Whitepaper 4.3: for a time sweep whose body is one elevation guard over a Keplerian satellite and constant stations, bounds the elevation rate (perigee speed plus Earth rotation) and stores `skip_min_el`/`skip_rate`; `SweepToLoops` then jumps over steps where the satellite cannot reach the mask. Any mutation disables it |

`vyoma-opt --vyoma-pipeline` runs, in this order: O3; O6 with canonicalize and CSE; visibility pruning (`-O2`); O1; O4; step skipping (`-O2`, not with `--parallel`); O2; O5; O7; canonicalize, CSE, loop-invariant code motion and symbol DCE; O8 if enabled. Options: `opt-level`, `enable-domain-opts`, `enable-standard-opts`, `enable-parallel`. The driver maps `-O0` and `--no-domain-opts` to canonicalization only (the baseline), `-O1` to O3, O1, O4, O2, O5 and O7 only (no O6, no canonicalize/CSE/LICM cleanups, no visibility pruning or step skipping), and `-O2` to the full pipeline. `--dump-passes` prints the pipeline.

Legality of O1 and O2 rests on purity (domain ops are `Pure`) and on the checker's rule that assets are read-only inside a sweep; a sweep body that writes an outer variable (other than a reduction) is rejected before any pass runs. `vyoma.sin_elevation` is defined, but O4 does not emit it: it rewrites the comparison with squared distances.

Measured effect: see section 8 (`bench/results.md`): driver `-O2` is about 4x faster than `-O0` on the benchmark workload, of which step skipping contributes most.

## 6.5 Lowering and code generation

```
vyoma-opt in.mlir --vyoma-pipeline
          --convert-vyoma-sweep-to-loops      # sweep -> scf.for / scf.parallel / scf.while (step skipping)
          --convert-vyoma-to-std              # domain ops -> arith/math/vector/memref/func
          --convert-standard-to-llvm          # scf -> cf, then standard dialects -> llvm
mlir-translate --mlir-to-llvmir -> out.ll
clang -O2 out.ll runtime/vyoma_rt.c -lm -o prog
```

The `vyoma` driver performs this chain itself for `--emit-llvm` and `-o` (`src/driver/llvm_emitter.cpp`). Without the scheduling pass (`--no-domain-opts`), `SweepToLoops` emits the canonical loop nest with every op at the innermost level, which is the benchmark baseline.

Numeric ops (`orbit_prep`, `orbit_eval`, `station_position`, `elevation`, `sin_elevation`, `has_los`, `rotate`) are lowered to inline `arith`/`math`/`vector` code generated by builder helpers in `kernels.cpp`, so LLVM can optimize and vectorize them; `frame_matrix` is a call to `vy_frame_matrix` in the runtime, which fills a 3x3 matrix on the stack. The constants in `kernels.h` are `mu = 3.986004418e14`, `Re = 6378137.0 m` and WGS84 `f = 1/298.257223563`; step skipping derives the Earth rotation rate (about `7.2921e-5 rad/s`) from the GMST rate below, plus a margin for the precession and nutation rates:

* `orbit_eval(prep, t)`: `M = M0 + n (t - t0)` reduced to `[-pi, pi]`; Newton iteration for `E - e sin E = M` from `E0 = M + e sin M`; perifocal `x = a (cos E - e)`, `y = a sqrt(1-e^2) sin E`; rotation `R3(-raan) R1(-i) R3(-argp)` to ECI. `raan`, `argp` and `i` stay fixed.
* Frame matrix (IAU-76/FK5 reduction, as in GMAT and Vallado, *Fundamentals of Astrodynamics*, 4th ed., §3.7): `ECEF = R3(GAST) N P ECI`, with IAU-1976 precession `P`, IAU-1980 nutation `N` (106-term series), GMST from the IAU-1982 formula and the equation of the equinoxes (1994 form). `t` is used as TT. Without Earth orientation data it is also UT1 and polar motion is not applied; with an IERS EOP file (`--eop` or `VYOMA_EOP_FILE`) GMST uses `UT1 = t + (UT1-UTC)` and `ITRF = R1(-y_p) R2(-x_p) PEF` adds polar motion, both interpolated linearly by day.
* Station: `N = a / sqrt(1 - e2 sin^2 phi)`; `x = (N+h) cos phi cos lambda`, `y = (N+h) cos phi sin lambda`, `z = (N(1-e2)+h) sin phi`; local up `u = (cos phi cos lambda, cos phi sin lambda, sin phi)`.
* Elevation: `d = r_sat_ecef - r_stn_ecef`, `el = asin(u.d / |d|)`; `has_los` is `el >= min_elevation`; `distance` is `|d|`.

The model is two-body Kepler, the IAU-76/FK5 Earth rotation above and a WGS84 station; no perturbations, and polar motion and UT1-UTC only with an EOP file (language limitations L2 and L3). Compiled output is cross-checked against an independent Python reference (section 8).

Remaining lowerings: `vyoma.timegrid` to a `vector<3xf64>`, `vyoma.print_*` to `vy_print_*` calls, strings to a global constant plus `(ptr, len)`, `WalkerDelta`, `LoadTLE` and `LoadGroundStations` to runtime calls, and `Epoch(String)` to `vy_epoch_parse` (proleptic Gregorian calendar, UTC, no leap seconds). A single `TypeConverter` handles `!vyoma.vector<F>` (`vector<3xf64>`), `!vyoma.orbit` (`vector<7xf64>`), `!vyoma.timegrid` and `!vyoma.string`. Every dialect op has a verifier, so a bad emission fails at `vyoma-opt` naming the op.

## 6.6 Runtime

`runtime/vyoma_rt.c` is linked into every native binary. It provides print functions (`vy_print_i64`, `vy_print_f64`, `vy_print_bool`, `vy_print_str`), epoch parsing, bounds-check and matrix-dimension failure handlers, orbit propagation sample counts, checked matrix transpose/multiply/determinant/inverse (partial pivoting; abort on mismatch or singular input), Cartesian-state validation, and TLE and ground-station file loading. Two C unit tests under `tests/runtime/` run through CTest.

## 6.7 Known limitations

Open compiler bugs are listed in the known limitations of the reference manual (section 3, §13) and the known-bugs lists in `docs/CHANGELOG.md`. Architectural gaps relative to the whitepaper:

| Item | Status | Note |
|---|---|---|
| Whitepaper 4.2 loop tiling | Not implemented | Loop order is chosen by O1; no tiling |
| `--parallel` | Partial | O8 marks safe sweeps and `SweepToLoops` emits `scf.parallel`, but `ConvertStandardToLLVM` lowers it with SCF-to-CF only (no OpenMP conversion), so the binary runs serially; a sweep with `print` is never parallel |
| Whitepaper 4.4 contiguous (SoA) layout | Not implemented | Constellations are arrays of structs (16 doubles per satellite) |
| Whitepaper 4.6 trajectory sharing | Not implemented | |
| User control of schedule and layout | Partial | Only driver flags (`-O0/1/2`, `--parallel`, `--no-domain-opts`) |
