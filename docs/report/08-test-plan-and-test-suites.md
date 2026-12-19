# 8. Test Plan and Test Suites
Author: Praneeth Kodavati

## 8.1 Approach

Each compiler stage has its own suite, so a failure points at one stage:

| Stage | Method |
|---|---|
| Lexer, parser | Input files with expected output; accept/reject sets (`pass/` and `fail/` directories) |
| AST | Golden `--dump-ast` output |
| Semantic analysis | Positive programs must be accepted; each negative program triggers one named rule (`S-U4`, `S-F2`, ...) and its expected diagnostic is compared |
| AST optimizer | Golden dumps of the optimized AST |
| MLIR generation | Golden `--emit-mlir` output; deterministic output; emitted MLIR must re-parse with `vyoma-opt` and re-print identically; every semantic and parser failure fixture must be rejected before any MLIR is produced |
| Domain passes | One pass at a time on hand-written `.mlir` with `vyoma-opt`, checked with `+REGEX`, `-REGEX` and ordering directives |
| Optimization effects | Compile a `.vy` program and check that each optimization actually fired in `--emit-opt-mlir` |
| Native code | Compile to a binary, run it and compare stdout; same program at `-O0`, `-O1`, `-O2` and `--no-domain-opts` must print identical output (differential testing) |
| Numerics | An independent pure-Python reference (`tests/reference/vyoma_ref.py`: two-body Kepler, IAU-76/FK5 Earth rotation, WGS84 station, elevation) is compared with the numbers printed by compiled programs |

The pass runner supports `xfail` tests for known gaps: such a test is reported as `XFAIL` while the gap is open and as `XPASS` once it is closed, and is then promoted to a normal test. There are none at present.

## 8.2 Suites

Counts were taken from the test directories and from runs of the suites.

| Suite | Runner | Cases | Needs |
|---|---|---|---|
| Lexer | `tests/run_lexer_tests.sh` | 20 | `build/vyoma` |
| Parser smoke | `tests/run_parser_tests.sh` | 17 | `build/vyoma` |
| Parser requirements | `tests/run_vyoma_parser_tests.sh` | 56 | `build/vyoma` |
| AST goldens | `tests/run_ast_tests.sh` | 34 | `build/vyoma` |
| Semantic (14 positive + 33 negative programs) | `tests/run_semantic_tests.sh` | 47 | `build/vyoma` |
| Optimized AST | `tests/run_optimized_ast_tests.sh` | 28 | `build/vyoma` |
| Single passes and lowerings | `tests/run_pass_tests.sh` | 49 | `vyoma-opt` |
| Codegen and driver | `tests/run_codegen_tests.sh` | 79 | `build-backend/vyoma` |
| Optimization effects (O1, O2, O3, O4, O5, O8) | `tests/run_optimization_tests.sh` | 13 | `build-backend/vyoma` |
| Native regression (mutation, step skipping, visibility pruning) | `tests/run_regression_tests.py` | 16 checks | `build-backend/vyoma` |
| Numeric reference | `tests/reference/vyoma_ref.py --vyoma build-backend/vyoma` | 4 | `build-backend/vyoma` |
| Whitepaper demos | `demos/run.sh` | 5 programs x 4 configurations | `build-backend/vyoma` |
| C runtime unit tests (CTest) | `tests/runtime/*.c` | 2 | backend build |

The first six rows are `make test`. `make test-all` runs all of them and exits non-zero if any fails. All suites passed on this branch (`make test-all` at `dee9dbe`, 2026-11-20). `when_hoist_sweep_invariant` was an xfail until the loop-unswitching pattern was added to `vyoma-when-hoist`; it is now a normal pass test.

Semantic negative tests are named after the rule they exercise and include the examples used in the demo: `Epoch + Epoch`, mixing `SpatialVector<ECI>` with `<ECEF>`, `Distance d = 5;`, a missing `orbit` in a `Satellite`, `when` outside a `sweep`, writes to a satellite or outer variable inside a `sweep`, and invalid `Keplerian` eccentricity.

## 8.3 Running the tests

```bash
make test                                   # six front-end suites
make test TEST=units                        # only tests whose name contains "units"
tests/run_lexer_tests.sh -b build/vyoma arrays   # one suite with a name filter
make test-all                               # everything (backend build required)
```

Individual backend suites:

```bash
bash tests/run_pass_tests.sh         -b ./build-backend/vyoma-opt
bash tests/run_codegen_tests.sh      -b ./build-backend/vyoma
bash tests/run_optimization_tests.sh -b ./build-backend/vyoma
python3 tests/run_regression_tests.py -b ./build-backend/vyoma
python3 tests/reference/vyoma_ref.py --vyoma build-backend/vyoma
bash demos/run.sh build-backend/vyoma
```

Each runner prints `passed N / M` and ends with `all tests passed` on success. A name filter must be given as `TEST=...` to `make`; `make test arrays` treats `arrays` as another target.

## 8.4 Layout of the test directories

| Directory | Contents |
|---|---|
| `tests/lexer`, `tests/parser`, `tests/vyoma_parser_tests` | `.vy` inputs with `.expected` output; the parser requirement suite is split into `pass/vy` and `fail/vy` |
| `tests/ast`, `tests/optimized-ast` | `.vy` inputs with golden AST dumps |
| `tests/semantic` | `pass/vy` and `fail/vy` programs with expected diagnostics in `expected/` |
| `tests/passes` | `pass/` (and `xfail/` when a gap is recorded): `NAME.mlir` + `NAME.flags` (`vyoma-opt` flags) + `NAME.check` (directives) |
| `tests/codegen` | `mlir/` (golden `--emit-mlir`), `opt/` (golden optimized MLIR with `--no-ast-opt`), `ecc/` (eccentricity classes), `native/` (programs with `.expected` stdout) |
| `tests/optimizations` | `O<N>/pass`, `O<N>/fail` programs with `.check` directives |
| `tests/runtime` | C unit tests for the runtime (Cartesian-state validation, matrix kernels) |
| `tests/reference` | `vyoma_ref.py`, the independent numeric reference |

Check directives (`+REGEX` must match, `-REGEX` must not match, `<A|B` means the first line matching A precedes the first matching B) are shared by the pass and optimization runners. Goldens are regenerated only after reviewing the diff.

## 8.5 Testing the optimizations

### Pass flags

| Opt | `vyoma-opt` flag | What the test checks |
|---|---|---|
| O1 | `--vyoma-sweep-schedule` | `frame_matrix` and other invariant ops leave the innermost body |
| O2 | `--vyoma-tabulate` | `vyoma.tabulate` before the sweep, `vyoma.lookup` inside it |
| O3 | `--vyoma-orbit-split` | `sat_position` becomes `orbit_prep` + `orbit_eval` |
| O4 | `--vyoma-strength-reduce` | `vyoma.elevation` comparison replaced by squared-distance geometry using `station_up_vector` |
| O5 | `--vyoma-kepler-specialize` | `solver_mode` attribute per eccentricity class (circular, low-e, fixed iteration count) |
| O6 | `--vyoma-mem2reg-lite` | non-escaping slots removed |
| O7 | `--vyoma-when-hoist` | constant `when` guards folded; an `scf.if` guard computed from loop-invariant values is moved in front of the loop (`scf.if` before `scf.for`) |
| O8 | `--vyoma-parallel-sweep` | parallel-safe sweeps marked `parallelized`; a sweep with `print` is not |
| Step skipping | `--vyoma-step-skip` | `skip_min_el` and `skip_rate` attributes on the sweep |
| Visibility pruning | `--vyoma-visibility-prune` | provably impossible visibility predicates replaced and dead guards removed |
| All | `--vyoma-pipeline` | options `opt-level`, `enable-domain-opts`, `enable-standard-opts`, `enable-parallel` |

The lowering passes are `--convert-vyoma-sweep-to-loops`, `--convert-vyoma-to-std` and `--convert-standard-to-llvm`. The driver maps `-O0`/`-O1`/`-O2`, `--no-domain-opts` and `--parallel` onto the pipeline options: `-O0` and `--no-domain-opts` run only canonicalization (the V0 baseline), `-O1` runs only O3, O1, O4, O2, O5 and O7 (no slot promotion, no standard cleanups, no visibility pruning or step skipping), and `-O2` (the default) adds slot promotion O6, the standard cleanups, visibility pruning and step skipping. `--dump-passes` prints the pipeline.

### Before and after

```bash
f=tests/semantic/pass/vy/05_sweep_when.vy
./build-backend/vyoma --emit-mlir     $f > before.mlir
./build-backend/vyoma --emit-opt-mlir $f > after.mlir
diff -u before.mlir after.mlir
```

The AST optimizer removes sweep bodies that have no effect, so optimization tests pass `--no-ast-opt` to keep the body alive; most of the 41 older front-end fixtures (14 semantic and 27 optimized-AST positive programs) have no station, elevation or frame code in a sweep and therefore only exercise O3 and O5. The programs under `tests/optimizations/` are built for the passes. The O8 test is a `fail` case on purpose: it asserts that a sweep containing `print` is not parallelized, so output order is preserved.

### Safety tests

`tests/run_regression_tests.py` compiles native binaries and compares output: the mutation programs (`mutable_array`, `mutable_orbit`) at every level and flag combination; step skipping on variants of example 01 (one day at 10 s, several stations, constant masks, negative mask) that must match `--no-domain-opts`, and shapes where the pass must not fire (output before the guard, mutated station, high eccentricity, wrong epoch, nested condition, `-O1`, `--parallel`); equality at the mask threshold; and visibility pruning (impossible pairs pruned, `-O1`, `--no-domain-opts` and mixed cases preserved).

## 8.6 Benchmarks

`bench/run.sh` (driving `bench/run.py`) generates a Vyoma sweep program (`workload()` in `bench/run.py`), compiles it with the compiler pipeline at several configurations, and times the native binaries. `bench/results.md` and `bench/results.json` record the run of 2026-11-12 on an AMD Ryzen 7 7840HS (Clang 21.1.8): 8 satellites x 8 stations x 8641 epochs at 10 s; two warmups and seven timed runs per configuration in shuffled order; all outputs byte-identical (32076 lines).

| Configuration | Median (ms) | Speed-up vs V0 |
|---|---:|---:|
| V0 (canonicalization only) | 151.444 | 1.00x |
| V1 (+ O3, slot promotion, CSE, O1) | 149.777 | 1.01x |
| V2 (+ O2) | 143.241 | 1.06x |
| V3 (+ O4) | 139.171 | 1.09x |
| V3 + step skipping | 42.853 | 3.53x |
| driver `-O0` | 150.651 | 1.01x |
| driver `-O2` | 37.138 | 4.08x |

Driver `-O2` is 4.06x faster than driver `-O0`; step skipping alone gives 3.25x over V3 and cuts the number of elevation predicates evaluated from 553,024 to 137,090 (75.2% fewer). The times include process start-up and output; the measurements apply to this machine and workload. A separate set of hand-written C++ kernel benchmarks (`bash bench/run.sh --kernels`) times the numeric kernels in `src/lowering/kernels.cpp` through stages V0 to V5 and is not compiler output.

## 8.7 Other checks

* **Sanitizers:** the backend is built with AddressSanitizer in CI, which runs `--emit-mlir` on every positive fixture; the parser's fail tests were run under ASan, UBSan and LeakSanitizer with no errors or leaks (2026-10-15).
* **Fuzzing and differential testing:** all 269 `.vy` files under `tests/`, `bench/` and `demos/`  were compiled at `-O0`, `-O1`, `-O2`, `--no-domain-opts` and `-O2 --parallel` and their outputs compared; random sweep programs were compared with the Python reference. Bugs found this way are listed in `docs/CHANGELOG.md`.
* **Clean clone:** `scripts/check-clean-clone.py` rebuilds everything from a fresh clone and runs all suites (record in `tests/clean-clone-check.md`).
