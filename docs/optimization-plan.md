# Vyoma Optimization and LLVM/MLIR Lowering Plan

**Deadline:** the passes that matter ship with code generation on Tue Nov 3; the rest by the viva (Mon Nov 9) and final (Wed Nov 11).
**Companion plans:** `codegen-plan.md` (pipeline, IR contract, dialect, front-end emission, **7-person split**, schedule), `semantic-plan.md` (the facts the optimizer uses).
**Two optimization stages exist in the project.** *Optimization 1* works on the typed AST (constant folding and propagation, simplification, dead code, purity, sweep dependency analysis; `semantic-plan.md` §5). *Optimization 2*, this file, works on MLIR (`vyoma` dialect and standard dialects). Optimization 1 feeds optimization 2: it hands over `deps`, purity, `mutated` and constant-orbit hints through the generated IR.
**Scope of this file:** (1) the domain-specific MLIR optimizations, (2) lowering from the `vyoma` dialect through the standard dialects to LLVM IR, (3) the numeric kernels and runtime they need, (4) benchmarks that prove the optimizations, (5) who does what.

Marks are given for "implementation of some optimizations" and "linking with MLIR/LLVM", so **two or three optimizations with measured speed-ups beat ten unmeasured ones**. The rest of this plan is organised so that each optimization has a legality argument, a test and a benchmark.

---

## 1. The workload being optimized

The whitepaper's central pattern (§2.9, §3.1, §3.2):

```
sweep (s in fleet, g in network) over (t in window) {
    sat_pos  = s.position(t).in_frame(Frame::ECEF, t);     // propagate + frame transform
    stn_pos  = g.position();                               // geodetic -> ECEF
    el       = sat_pos.elevation(g, t);
    when (el >= g.min_elevation) { range = sat_pos.distance(stn_pos); print(...); }
}
```

Costs per innermost iteration (naive, everything recomputed): Kepler solve (about 40 flops, `sin`, `cos`, `atan`, `sqrt`), GMST rotation (`sin`, `cos`), geodetic to ECEF (`sin`, `cos`, `sqrt` x2), elevation (`asin`, `sqrt`, a few dot products). With `S` satellites, `G` stations, `T` time steps, the naive cost is `S x G x T x (all of it)`. The dependencies are far smaller:

| Quantity | Depends on | Naive repeats it | Needed |
|---|---|---|---|
| orbit constants (`n`, J2 rates, `sqrt(1-e^2)`, `cos i`, `sin i`, ...) | `s` | `S x G x T` | `S` |
| satellite position (Kepler solve) | `s, t` | `S x G x T` | `S x T` |
| ECI to ECEF matrix | `t` | `S x G x T` | `T` |
| station ECEF position, local "up" vector, `sin(mask)` | `g` | `S x G x T` | `G` |
| elevation test | `s, g, t` | `S x G x T` | `S x G x T` (cheap after reduction) |

Closing that gap is the optimizer's job. Expected ratio for a realistic case (`S=100, G=20, T=8640`): the expensive part falls from `S*G*T` to `S*T`, about `G` = 20 times, plus the cheaper elevation test (§2.4).

---

## 2. Domain optimizations (all in `vyoma-opt`, on the `vyoma` dialect, before lowering)

Each pass is an MLIR pass over `ModuleOp`, written as rewrite patterns where possible. Rows O1 to O4 are **Tier 1** (required for Nov 3); O5 to O7 Tier 2; O8 Tier 3.

### 2.0 Prerequisite: purity and dependency facts

* Domain ops are declared `Pure` (`NoMemoryEffect`) in ODS (`codegen-plan.md` §3.5), so MLIR's CSE and LICM may already move them. These domain passes add what generic LICM cannot do: placing ops at **the right nesting level of a multi-axis `sweep`** and tabulating per-axis values.
* **Dependency set.** For every op inside a `vyoma.sweep` body, `deps(op) ⊆ {axis0, axis1, ...}`:
  * a block argument depends on its own axis;
  * `memref.load %fleet[%s, c]` depends on `{s}` (the memref itself is read-only inside a sweep: semantic rule S-S3/S-S4);
  * any other pure op depends on the union of its operands;
  * an op with side effects (`print`, stores into outer memory) is pinned to the innermost level in program order.
  The AST optimizer already computes the same `deps` per expression (`semantic-plan.md` O1g); the backend **recomputes it from the IR**, so the pass is correct even if the front-end analysis is imperfect, and the two can be compared in a test.

### O1. Sweep scheduling and hoisting (Tier 1; Kernels first version, then C)

**What:** `vyoma.sweep` is an abstract multi-axis iteration. This pass picks a loop order and places every pure op at the **shallowest loop level that binds all its dependencies**, producing a nest of `scf.for` loops.

**Canonical order** (default and for `-O0` of the domain passes): time outermost, then the asset axes in source order (`t`, then `s`, then `g`). The language says iteration order is unspecified (semantic rule S-S3 makes iterations independent), but golden tests need a deterministic output, so the implementation fixes this order and documents it. Loop *interchange* is only allowed for sweeps that have no ordered side effects (§2.8).

**Placement:**
* `frame_matrix(t)`: deps `{t}` placed in the `t` loop (computed `T` times, not `S*G*T`).
* `orbit_eval(prep, t)`: deps `{s,t}` placed in the `s` loop inside `t`.
* anything depending on `{g}` only: see O2.
* `elevation`, `has_los`, `distance`: deps `{s,g,t}`, innermost.

**Legality:** moving a `Pure` op to a level that dominates all its uses and binds all its operands does not change results; a hoisted op executes at least once even if the loop it was moved out of has zero iterations, which is also harmless for pure ops (no traps; division by a zero is IEEE). Ops guarded by `when` (inside an `scf.if`) are **not** speculated if they can fail; since domain ops are total functions on f64 this holds for all of them, but the pass checks a `Speculatable` trait rather than assuming it.

**Implementation sketch:**
```
for each vyoma.sweep:
    compute deps for every op                      // map<Operation*, bitset>
    build the nest according to the chosen order    // scf.for per axis, trip counts from memref.dim / grid
    for each pure op in program order:
        level = max over axes in deps(op) of position(axis in order)
        move the op to the start of that loop body (keeping relative order)
    replace remaining ops (side effects) in the innermost body
```
Done as a single `matchAndRewrite` on `SweepOp`. Output is ordinary `scf.for`, so generic `canonicalize`/`cse`/`licm` continue afterwards.

### O2. Per-axis tabulation (Tier 1; Kernels)

**What:** values that depend on a single *inner* axis (typically `g`, the stations) would be recomputed in every outer iteration after O1 (the `g` loop is innermost, so `{g}` ops sit inside it and still repeat `S x T` times). Tabulate them: before the nest, compute them once per element of the axis into a small buffer, and replace the in-loop computation with a load.

* Candidates: ops with `|deps| = 1` whose axis is not the outermost, and whose cost is above a threshold (`sin`, `cos`, `sqrt`, `asin`, anything calling the kernels): `station_position`, the local up-vector, `sin(min_elevation)`, `sin^2(min_elevation)`, `orbit_prep`.
* Buffer: `memref<?xK x f64>` (K = number of scalars tabulated), allocated before the loop nest with `memref.alloc`, freed after.
* Memory cost: `8*K*N_axis` bytes, trivial. Guard: do not tabulate if `N_axis` times K exceeds a threshold (default 4M doubles) or the op's cost is tiny.

**Legality:** purity and the fact that the asset memrefs are not written inside a sweep (S-S3). (If the sweep body writes through a `Satellite` the checker already rejected it.)

**Result:** satellite orbit constants once per `s` (not per time step), station constants once per `g`. After this, the inner loop does only vector arithmetic.

### O3. `orbit_prep` / `orbit_eval` split (Tier 1; Kernels, with kernels §4.2)

The front end emits one `vyoma.sat_position %sat, %t`. A canonicalization pattern **expands** it into

```
%p = vyoma.orbit_prep %sat_row            // Pure, deps {s}: n, J2 rates (raan_dot, argp_dot, M_dot), sqrt(1-e^2), cos/sin i, ...
%r = vyoma.orbit_eval %p, %t              // Pure, deps {s,t}: M(t), Newton solve, perifocal vector, rotate by the three angles
```

so that O1/O2 hoist `orbit_prep` out of the time loop automatically. This is where most of the speed-up comes from, and it needs no knowledge of the numerical values. Add both ops to `Vyoma.td`; they are never emitted by the front end.

### O4. Elevation strength reduction (Tier 1; Kernels)

Pattern: a comparison of an `elevation` result against an angle, which is the idiom `when (el >= g.min_elevation)` and `has_los`.

```
%el = vyoma.elevation %v, %stn          // = asin( u.d / |d| ),  d = v - stn_ecef,  u = local up
%c  = arith.cmpf oge, %el, %mask
```
becomes (all quantities already available from O2: `u`, `stn_ecef`, `sin(mask)` and `sin^2(mask)` per station):

```
%x = u.d                                // dot product
%d2 = d.d                               // |d|^2, no sqrt
; if sin(mask) >= 0:    c = (x >= 0) && (x*x >= sin2_mask * d2)
; if sin(mask) <  0:    c = (x >= 0) || (x*x <= sin2_mask * d2)
```

**Why it is correct:** `asin` is monotone increasing on [-1, 1] and `mask` is in [-pi/2, pi/2], so `el >= mask` is equivalent to `sin(el) >= sin(mask)`, i.e. `x/|d| >= s_m`. For `s_m >= 0`, with `|d| > 0`, this is `x >= s_m*|d|`, which holds iff `x >= 0` and `x^2 >= s_m^2 d^2`. For `s_m < 0` the right side is negative, so the test is true whenever `x >= 0`, otherwise `x^2 <= s_m^2 d^2`. Removes `asin`, `sqrt`, and the division. The same rewrite handles `>`, `<`, `<=`.

**Edge cases** (all tested): `d = 0` (satellite at the station): `x = 0`, `d2 = 0`; both forms give `true` for `mask <= 0` and for `mask > 0` the original is `asin(0/0) = NaN` so the comparison is false; the rewritten gives `0 >= 0 && 0 >= 0` = true, which differs. The pass emits `d2 > 0` as an extra conjunct to make the NaN case false, matching the original. `mask` exactly ±pi/2 handled by the same formulas. Rounding: results may differ from the original only when `el` is within 1e-15 of `mask`; differential tests print booleans and counts and use test scenarios not on that boundary (§6).

If `el` is also used elsewhere (printed, stored), the original `vyoma.elevation` stays for those uses and only the comparison is rewritten.

### O5. Kepler solver specialisation (Tier 2; B after Oct 27)

Inside `orbit_eval` (and in `orbit_prep` for classification):
* **Fixed iteration count** (no data-dependent loop; enables unrolling and vectorisation): Newton from `E0 = M + e sin M` with `K` iterations, `K` chosen from `e` (`e < 1e-3`: 2; `< 0.1`: 4; `< 0.7`: 6; else 10) when `e` is a compile-time constant. When `e` is runtime, use `K = 8` with early exit disabled, accurate to 1e-12 for `e < 0.9`; the semantic phase guarantees `0 <= e < 1`, and test elements stay below 0.9.
* **Circular orbit path (`e == 0`):** `E = M`, perifocal vector `a(cos M, sin M, 0)`; no solve. Selected statically when the constant is visible, otherwise via `scf.if %e == 0` guarded in `orbit_prep` (the test is per satellite after O2, so it is a one-time branch).
* Statistics: the test scenarios include `e = 0`, `e = 0.001` (whitepaper), `e = 0.3`, `e = 0.7`.

### O6. Standard pipeline and unit/constant folding (Tier 1; A)

* `canonicalize`, `cse`, `inline`, `symbol-dce`, `loop-invariant-code-motion` between and after the domain passes. These come free from MLIR.
* The front end already folds unit literals to base units and constant expressions (semantic S-U7), so `arith.constant` operands appear directly; `canonicalize` handles the rest.
* **Slot promotion:** with the AST, variables that are never reassigned are generated as SSA values (`semantic-plan.md` O1e), so sweep bodies already have clean data flow. Mutated variables are `memref.alloca` slots. A small `mem2reg-lite` (about 100 lines, Core writes it: forward stores to loads of the same slot within a region, remove slots whose address does not escape) simplifies those before the domain passes; LLVM's `mem2reg`/SROA does the rest after lowering. MLIR's own `mem2reg` is used instead if it supports `memref.alloca` in the installed version (check in week one). This is Tier 2: the Tier 1 passes do not depend on it.
* **Bounds-check elimination:** with no `for`/`while`, indices are constants or come from expressions; only a constant index into an array of known size can be proven in range (Tier 2, cut first; this is semantic pass O1j).

### O7. Cheap pre-filters and loop-invariant `when` (Tier 2; Kernels, optional)

* `when (cond)` where `cond` depends only on outer axes (for example `when (range_s_t <= limit)` before the `g` loop in §3.2) is moved outside the loops it does not depend on, turning the inner iteration into a skipped one. Only valid because `when` bodies are free of ordered side effects other than `print`, which stays in order; if the body contains `print`, the guard is still hoisted (a `when` that is false prints nothing in either version).
* Whitepaper §4.3 "predictive step skipping" (Lipschitz bounds) is **not** implemented: scope cut, listed as future work.

### O8. Parallel sweep, tiling, layout (Tier 3; only if Tier 1 and 2 are solid)

* **Reduction rule (decision D6 of `semantic-plan.md`, needs Language Guru approval by Oct 19):** `x += expr;` / `x *= expr;` on a scalar `Int`/`Double` variable declared **outside** the sweep, and nowhere else outside (semantic S-S4 has this one exception). This is the only way a sweep can produce a result in parallel without ordered output, and it is exactly what coverage and access-count programs need (`Int hits = 0; ... when (...) { hits += 1; }`). `print` inside a sweep stays allowed but marks it **ordered**.
* **Legality for parallel execution:** no `print`, only the above reductions, no writes to assets. The semantic phase already computes this (S-S3, S-S4 and the `pure` flag); the backend re-derives it from the IR and refuses to parallelise anything else.
* Lowering: outermost axis to `scf.parallel` with `scf.reduce`, then `convert-scf-to-openmp`, `convert-openmp-to-llvm`, linked with `-fopenmp`. Sums of `Double` reassociate (document; results differ in the last bits).
* **Tiling:** `affine`-style tiling of the `(s, g)` pair for cache locality; only after benchmarking shows the inner loops are memory-bound (they should not be: after O2 the inner loop touches a few KB).
* **SoA layout:** convert `memref<?x16xf64>` rows to column arrays (`16` separate `memref<?xf64>`); worthwhile only for vectorised inner loops over `s`. Whitepaper §4.4.

---

## 3. What is deliberately not optimized

Trajectory sharing/interpolation (§4.6), compile-time visibility pruning (§4.5), Lipschitz step skipping (§4.3), GPU, Chebyshev interpolation. Mentioned in the report as future work; the semantic facts are in place for them.

---

## 4. Lowering: `vyoma` dialect to LLVM IR (Dialect with Toolchain)

### 4.1 Pass pipeline (one `vyoma-opt` invocation; order matters)

```
vyoma-opt in.mlir
  # --- domain level ---
  --vyoma-expand-composites          # sat_position -> orbit_prep + orbit_eval; in_frame -> frame_matrix + rotate
  --mem2reg-lite                     # slot promotion (O6)
  --canonicalize --cse
  --vyoma-sweep-schedule             # O1 + O2: nest, hoist, tabulate
  --vyoma-strength-reduce            # O4
  --vyoma-kepler-specialize          # O5
  --canonicalize --cse --loop-invariant-code-motion
  # --- lowering ---
  --convert-vyoma-to-std             # remaining domain ops -> arith/math/vector/memref/func (dialect conversion)
  --convert-scf-to-cf
  --convert-vector-to-llvm
  --convert-math-to-llvm --convert-math-to-libm   # sin, cos, atan2, asin, sqrt
  --convert-arith-to-llvm
  --finalize-memref-to-llvm
  --convert-cf-to-llvm
  --convert-func-to-llvm
  --reconcile-unrealized-casts
> out.llvm.mlir
mlir-translate --mlir-to-llvmir out.llvm.mlir > out.ll
clang -O2 out.ll runtime/vyoma_rt.c -lm [-fopenmp] -o prog
```

Pass names are those of the MLIR 21 toolchain; if a name differs, `vyoma-opt --help` lists the registered passes (Toolchain checks in week one, and wraps the whole pipeline in a named `--vyoma-pipeline` so nobody types it by hand). `--dump-passes` prints the IR after each stage, a demo item.

### 4.2 Numeric kernels (Kernels writes, Testing cross-checks against the Python reference)

These are the formulas. Units: metres, radians, seconds. Constants: `mu = 3.986004418e14`, `J2 = 1.08262668e-3`, `Re = 6378137.0`, `omega_E = 7.2921150e-5`, WGS84 `f = 1/298.257223563`, `e2 = f(2-f)`.

**`orbit_prep` (per satellite):** `n = sqrt(mu/a^3)`, `p = a(1-e^2)`, `k = 0.75 J2 (Re/p)^2 n`, `raan_dot = -2 k cos i`, `argp_dot = k (5 cos^2 i - 1)`, `M_dot = n + k sqrt(1-e^2)(3 cos^2 i - 1)`, `sqrt(1-e^2)`, `cos i`, `sin i`. (`raan_dot = -1.5 n J2 (Re/p)^2 cos i`, same as `-2k cos i`.)

**`orbit_eval(prep, t)`:** `dt = t - t0`; `M = M0 + M_dot dt` (reduced to [-pi, pi]); `raan = raan0 + raan_dot dt`; `argp = argp0 + argp_dot dt`. Solve `E - e sin E = M` by Newton `E <- E - (E - e sin E - M)/(1 - e cos E)` from `E0 = M + e sin M`. Perifocal: `x_p = a(cos E - e)`, `y_p = a sqrt(1-e^2) sin E` (no true anomaly needed, no `atan2`). Rotate `R3(-raan) R1(-i) R3(-argp)` to ECI.

**GMST and the frame matrix:** `d = t / 86400` (days since J2000, `t` is seconds since J2000), `theta = 280.46061837 deg + 360.98564736629 deg * d` (mod 2 pi). `frame_matrix(t) = Rz(theta)`; `ECEF = Rz(theta) * ECI`.

**Station:** `phi=lat, lambda=lon, h=alt`; `N = a/sqrt(1 - e2 sin^2 phi)`; `x = (N+h) cos phi cos lambda`, `y = (N+h) cos phi sin lambda`, `z = (N(1-e2) + h) sin phi`. Local up (geodetic): `u = (cos phi cos lambda, cos phi sin lambda, sin phi)`.

**Elevation:** `d = r_sat_ecef - r_stn_ecef`, `el = asin( (u.d) / |d| )`. `has_los` = `el >= min_elevation`. `distance` = `|d|`.

Accuracy statement for the report: two-body + J2 secular, GMST rotation, WGS84 station. No drag, precession, nutation, polar motion (limitations L2, L3). Cross-checked against the independent Python reference to 1e-6 relative.

### 4.3 What each lowering pattern becomes

| Op | Lowered to |
|---|---|
| `vyoma.make_grid` | `vector<3xf64>` constant/insert |
| `vyoma.orbit_prep`, `orbit_eval`, `frame_matrix`, `station_position`, `elevation`, `sin_elevation`, `has_los`, `rotate` | **inline arithmetic** (`arith`, `math`, `vector`), generated by C++ builder helpers in `kernels.cpp`, so LLVM can optimise and vectorise them. Not runtime calls. |
| `vyoma.orbit_from_cartesian`, `ISO-8601 epoch parse`, `WalkerDelta`, `LoadTLE`, `LoadGroundStations` | `func.call` to `runtime/vyoma_rt.c` (not performance sensitive) |
| `vyoma.print_*` | `func.call @vy_print_*` (private decls added by the lowering) |
| `vyoma.string` | global constant + `(ptr, len)` pair |
| `vyoma.sweep` | after O1, already `scf.for` nest. If the scheduling pass is disabled (`--no-domain-opts`), the naive lowering in `SweepToLoops.cpp` emits the same canonical nest with **every op left at the innermost level** — this is the benchmark baseline |

Types: `!vyoma.vec<F>` becomes `vector<3xf64>`; `!vyoma.orbit` becomes `vector<7xf64>`; `!vyoma.grid` becomes `vector<3xf64>`; `!vyoma.str` becomes `!llvm.struct<(ptr, i64)>`. One `TypeConverter` in `TypeConverter.cpp`.

### 4.4 Verification of the lowering

* Every dialect op has a verifier (`verify()` in ODS) so a bad emission fails at `vyoma-opt` with a message naming the op, not as an LLVM crash.
* `mlir-opt --verify-diagnostics` style tests for the verifiers (`tests/backend/invalid/*.mlir`).
* After lowering, `mlir-translate` and then `llvm-as`/`opt -verify` on the `.ll` as part of the test script.

---

## 5. Benchmarks (Testing and Kernels; the evidence for the viva and report)

* **Scenario generator** `bench/gen_sweep.py` writes `.vy` programs with parameters `S, G, T` (default `S=100, G=20, T=8640` = one day at 10 s; also a smaller 10x5x1000 for quick runs) using `WalkerDelta`-like generated elements, and prints only an access **count** (reduction) or boolean summary per satellite, so output size does not dominate.
* **Variants (the speed-up table):**

| Variant | Flags | What it measures |
|---|---|---|
| V0 naive | `--no-domain-opts`, `clang -O2` | baseline: every op innermost |
| V1 +O1/O3 | hoist, orbit split | recomputation removed |
| V2 +O2 | tabulation | per-station and per-satellite constants |
| V3 +O4 | strength reduction | `asin`/`sqrt` removed |
| V4 +O5 | Kepler specialisation | fewer iterations/branches |
| V5 +O8 | OpenMP, `-t 8` | scaling (Tier 3) |

* **External baseline:** one hand-written C++ file implementing the V0 algorithm naively (what an engineer would write) and one pure-Python version of the same scenario (what Orekit-style scripting looks like), timed on the smaller size. This supports the whitepaper's motivation (compiled vs scripted) with a measurement.
* Measure with `perf stat`/`/usr/bin/time` over 5 runs, median, `taskset` to one core for V0 to V4. Report time, `S*G*T` iterations per second, and the speed-up over V0. WSL timings are noisy; report the machine and run count.
* **Pass statistics** (`vyoma-opt --mlir-pass-statistics`): number of ops hoisted, tabulated, comparisons rewritten. Shown in the demo next to the IR dump, so the optimization is visible, not just a number.

---

## 6. Test plan for optimizations

| Test | How | Owner |
|---|---|---|
| Structure | `FileCheck`-style tests on pass output (`tests/codegen/opt/*.mlir`): after `--vyoma-sweep-schedule` the `frame_matrix` is in the `t` loop, `orbit_prep` is before the loops, `station_position` is tabulated | Kernels |
| Differential | every end-to-end `.vy` compiled with and without `--no-domain-opts`; stdout identical (programs print integers/booleans/counts, with scenarios away from the elevation boundary, plus a few that print floats rounded to 6 digits) | Testing |
| Numeric | outputs vs `tests/reference/vyoma_ref.py` (tolerances in `codegen-plan.md` §7) | Testing |
| Edge | zero iterations in an axis, one satellite/one station/one step, `e = 0`, `mask = 0`, `mask < 0`, satellite exactly at the station, negative `d.u` | Testing, Expressions |
| Soundness | a sweep body with a write to an outer variable is a *semantic* error and never reaches O1; a fuzz test applies random order of passes (`--vyoma-pipeline` pieces) and checks identical output | Kernels, Testing |
| Sanitizers | ASan/UBSan on `vyoma_rt.c`; `opt -verify` on every `.ll` | Toolchain |
| Performance regression | `bench/run.sh` compares V1 to V4 against recorded numbers and fails if a variant is slower than its predecessor by more than 10% | Testing |

---

## 7. Who does what (the combined 7-person split; same table as `codegen-plan.md` §4)

| Person | Role in this plan |
|---|---|
| **Toolchain** (integrator) | Toolchain install, `vyoma-opt` tool and `--vyoma-pipeline`, driver, runtime C file, OpenMP linking, pass-statistics plumbing, build scripts |
| **Dialect** (architect) | `Vyoma.td` (incl. `orbit_prep/eval`, `sin_elevation`), type converter, lowering patterns (§4.3), naive `SweepToLoops`, verifiers, layout header |
| **Kernels** | Numeric kernels (§4.2), O1 sweep scheduling, O2 tabulation, O3 expansion, O4 strength reduction |
| **Core** (from Oct 28) | O6: `mem2reg-lite`, standard pipeline wiring; AST dead-code elimination; MLIRGen for statements |
| **Expressions** (from Oct 28) | O5 Kepler specialisation (consumes AST hint O1i), AST constant propagation/simplification; MLIRGen for expressions |
| **Domain** (from Oct 28) | O7 `when` hoisting, O8 parallel lowering, AST dependency/purity/reduction analyses (O1f to O1h), MLIRGen for domain constructs and `sweep`. The reduction rule itself is decision D6 in `semantic-plan.md` |
| **Testing** (tester) | Benchmarks, reference implementation, differential/numeric/edge tests, speed-up table, demo script |

Everyone must be able to explain every line (viva rule). Pair reviews on every PR: the author explains the change to the reviewer in a 5-minute call.

---

## 8. Schedule (today is Sat Oct 17)

| Date | Milestone |
|---|---|
| Oct 17 to 19 | Toolchain installed; Toy tutorial; `Vyoma.td` skeleton; **Python reference** for kernels; IR contract frozen Oct 19 |
| Oct 20 to 21 | **T0 slice:** hand-written `.mlir` with `arith` + `print` runs to a binary |
| Oct 22 to 24 | Kernels as MLIR builder helpers; lowering of `station_position`, `frame_matrix`, `rotate`, `elevation`; naive `SweepToLoops`; V0 benchmark running on a hand-written §3.1-style `.mlir` |
| Oct 25 to 27 | O1 + O3 working on hand-written IR (V1 number); O4 prototype |
| Oct 28 to Nov 1 | Front-end emission (Core, Expressions, Domain); O2 and O4 final; V1 to V3 numbers on **emitted** IR |
| **Mon Nov 2** | Freeze. `make test` and `bench/run.sh` from a clean clone |
| **Tue Nov 3** | **Submit** codegen: end-to-end §3.1 and §3.2 programs; O1 to O4 with V0 to V3 numbers in the slides |
| Nov 4 to 7 | O5, O6, O7; §3.3 and §3.4 programs; V4 number |
| Nov 8 | Viva rehearsal (live change: a new unit, operator or built-in) |
| Mon Nov 9 | Viva |
| Nov 10 to 11 | O8 only if everything above is green; report; final videos |

**Cut order:** O8, then O7, bounds-check elimination, O5 (keep only fixed iteration count), then SoA/tiling. **Never cut:** O1, O2, O3, O4 and the V0 to V3 table. (O1/O2 etc. here are the MLIR passes of this file; the AST passes are named O1a to O1j in the semantic plan.)

---

## 9. Risks

| Risk | Mitigation |
|---|---|
| Slot promotion not supported by `memref.alloca` in the installed MLIR | Matters little: only mutated variables use slots (AST O1e). Plan B in O6 (own small pass), Tier 2 |
| O1 touches pass infrastructure nobody knows | Start from the Toy tutorial's `ShapeInference`/rewrite-pattern chapter; Kernels pairs with Dialect on Oct 19; prototype on a hand-written sweep |
| Output order changes under optimization | Canonical order fixed (time, then assets in source order); no interchange for ordered sweeps; differential tests catch it |
| Float results differ by last bits between variants | Tests print counts/booleans or rounded floats; document in L-list |
| Speed-ups smaller than expected (LLVM `-O2` already hoists some libm-free math) | Still report V0 honestly; `sin`/`cos` are not hoisted by LLVM because it cannot prove purity across the loop nest in the naive form (it can for `readnone` libm calls, so the V0 baseline may be better than feared: measure early, Oct 24) |
| Reduction rule not approved | O8 is Tier 3 anyway; sweeps stay serial; `print` ordering is preserved |
