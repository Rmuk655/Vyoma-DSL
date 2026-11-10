# Vyoma Full Plan: from today to the final submission

> **Schedule update (2026-11-03, user-stated):** codegen, viva and final are all re-planned to a single deliverable date, **Nov 20** (final presentation). Dates before Nov 3 are history; every later date in this file was rewritten to fit Nov 3 to Nov 20. Original dates (Nov 3 / 9 / 11) are retired.
> **Backend status (2026-11-05, branch `feature/vyoma-mlir-codegen`):** see the status check in §2 and `codegen-plan.md`: MLIR generation, the O1 to O8 passes, `vyoma-opt`, the lowering passes, the runtime and `bench/` exist and build; two lowering passes fail and there is no native binary yet.

**Written:** Sat 2026-10-17. **Final (strict):** Wed 2026-11-11. **Viva:** Mon 2026-11-09.
**Team:** 7 members. **This file is the master plan.** Details live in the stage plans:
`lexer-plan.md`, `parser-plan.md`, `semantic-plan.md` (AST, semantic checks, optimization 1), `codegen-plan.md` (MLIR dialect, MLIR generation, runtime), `optimization-plan.md` (optimization 2, lowering to LLVM, benchmarks), `language-evolution.md` (decision log).

## Which document do I read?

**Start here (this file):** the whole flow, status, owners, dates. The other files are details for one stage; you only need yours.

| I work on | Read | Due |
|---|---|---|
| Lexer, parser (done) | `lexer-plan.md`, `parser-plan.md` | Oct 7, Oct 15 |
| AST, semantic checks, AST optimization | `semantic-plan.md` | AST Oct 19, semantic **Oct 27** |
| MLIR dialect, MLIR generation, runtime, driver, tests | `codegen-plan.md` | **Nov 20** |
| MLIR optimization, lowering to LLVM, benchmarks | `optimization-plan.md` | **Nov 20** (internal freeze Nov 14) |
| Core language decision | `language-evolution.md` | log every change |

Approximate dates for the whole flow: AST Oct 19 (done) · semantic analysis Oct 27 (done) · AST optimization v0 Oct 27 (done) · MLIR generation (emits verified MLIR, Nov 10) · lowering, runtime, native binary Nov 4 to 10 · MLIR optimization with measured numbers Nov 11 to 13 · code freeze **Nov 14** · codegen submission, viva and final presentation (report, tutorial, manual, videos) all **Nov 20**.

Legend: ✅ done and verified in the repo · 🟡 partly done · ❌ not started · 📝 planned in writing, no code.

---

## 1. The compiler, end to end

```
 .vy source
   |  [S1] flex lexer                                           ✅ done
   v
 tokens
   |  [S2] bison parser + AST construction                       ✅ merged on main
   v
 AST
   |  [S4] semantic analysis: names, types, units, frames,
   |       sweep/when rules (passes P1-P3)                      🟡 initial checker; see semantic-plan.md
   v
 typed AST
   |  [S5] OPTIMIZATION 1 on the AST: constant folding and propagation,
   |       simplification, dead code, mutation/purity, sweep dependency
   |       analysis                                             ✅ initial passes and regression tests; see CHANGELOG.md
   v
 optimized typed AST
   |  [S6] MLIR generation (tree walk, OpBuilder) into the
   |       `vyoma` dialect + scf/cf/arith/math/memref/vector    🟡 emits verified MLIR (38/38 fixtures); see §2.3
   v
 MLIR module (domain level)
   |  [S7] OPTIMIZATION 2 on MLIR: sweep scheduling and hoisting,
   |       per-axis tabulation, elevation strength reduction,
   |       Kepler specialisation, canonicalize/CSE/LICM         🟡 O1, O2, O3, O5 fire; O4 and O6 to O8 not implemented
   v
 optimized MLIR module
   |  [S8] lowering: `vyoma` ops -> arith/math/vector/scf/memref/func,
   |       then -> `llvm` dialect                               🟡 two lowering passes fail, no llvm conversion
   v
 LLVM-dialect MLIR
   |  [S9] mlir-translate -> LLVM IR -> clang -O2 + C runtime -> binary   ❌ not started (C runtime exists)
   v
 native executable
```

Cross-cutting: [S0] build, driver, tests and CI scripts (🟡), [S10] docs, slides, videos, report (🟡).

---

## 2. Status: what is done and what is not

### 2.1 Done (verified from the repository)

| Item | Evidence |
|---|---|
| Whitepaper (language design, 20% of marks) | `Whitepaper.pdf`, submitted about Oct 1 |
| **S1 Lexer** | `src/lexer/lexer.l` (253 lines), 20 lexer tests, units, error recovery, overflow check; demo `--dump-tokens` |
| **S2 Parser** | Validating parser delivered Oct 15 (`41a4864`, 102/102 tests on that date; 196 across six suites on 2026-11-05). Since then the parser builds an AST (Praneeth `c190716`, Nehith, `Xen00n`); the AST parser is merged on `main` and builds the AST; see the current parser and AST tests. Control flow and functions were removed on Oct 18, restored briefly on Oct 23 and removed again on Oct 24 (L20 confirmed) |
| Driver (lex, parse) | `src/driver/main.cpp`: `--dump-tokens`, `--parse` |
| Build | `CMakeLists.txt` and fallback `Makefile` for flex/bison; `make test`, CMake `test-frontend` target, CTest runtime tests; `Makefile.tests` |
| Test infrastructure | `tests/run_lexer_tests.sh`, `run_parser_tests.sh`, `run_vyoma_parser_tests.sh`, `run_ast_tests.sh` (34 goldens), `run_semantic_tests.sh` (40 tests), `run_optimized_ast_tests.sh` (29 tests), expected files |
| Decision log | `docs/language-evolution.md` (L1 to L22, W1 to W6, I1 to I11; L1/L3/L4/L7 changed Oct 18) |
| Phase docs | `docs/lexer-plan.md`, `docs/parser-plan.md`, `CHANGELOG.md` (lexer and parser entries, LOC per member), `.mailmap` |

### 2.2 Partly done / needs a check

| Item | State | Action |
|---|---|---|
| Parser deliverables (slides PDF, 2-min and 5-min videos) | The slides PDF `docs/Vyoma Parser Phase Slides.pdf` is untracked in git; a commit message from Oct 14 says "report, video pending"; the deadline (Oct 15) has passed | PM confirms what was submitted; commit the slides PDF if it should live in the repo |
| `language-evolution.md` | Section 3 uses id `I7` twice | Fix the ids (Core, Oct 18) |
| Whitepaper §2.8 snippets | do not parse verbatim (`Bool`, `...`, `Quaternion`) | Known (K3); tests use substituted forms |
| Plans for the remaining stages | written today: `semantic-plan.md`, `codegen-plan.md`, `optimization-plan.md`, this file. `semantic-plan.md` (first version) is pushed as commit `cbc06a7`; **this revision and the other three are not committed** | Review, then commit |

### 2.3 Not done

**Status check 2026-11-05 (supersedes the 2026-11-03 and 2026-10-26 checks; describes branch `feature/vyoma-mlir-codegen`, to be merged into `main`):** `src/mlirgen`, `src/dialect` (31 op definitions, including `print` and typed print ops; opaque `!vyoma.*` types), `src/passes` (O1 to O8 and `--vyoma-pipeline`), `src/lowering` (`--convert-vyoma-sweep-to-loops`, `--convert-vyoma-to-std`), `src/mlirtool` (`vyoma-opt`), `runtime/vyoma_rt.c` and `bench/` build with MLIR 21; `--emit-mlir` and `--emit-opt-mlir` work on all 38 positive fixtures (also under AddressSanitizer), and `bench/run.sh` runs (V0 to V5, 24x to 26x end to end). Backend tests: `tests/run_pass_tests.sh`, `tests/run_codegen_tests.sh`, `tests/run_optimization_tests.sh` (see README.md "Testing and Optimizations"). To do: `--convert-vyoma-sweep-to-loops` ("cannot infer dynamic collection bound") and `--convert-vyoma-to-std` (crash), assigned to Jeshwanth; MLIR O4 (required) and O6 to O8 (optional) are not implemented in the pipeline; the driver ignores `-O0/-O1/-O2`, `--parallel` and `--no-domain-opts`; there is no LLVM-dialect conversion, `--emit-llvm` or `-o`, so no program runs to a binary and T0 is still open; `examples/` is empty. CI has frontend, backend-build and ASan MLIR-integration jobs. All deliverables are due Fri Nov 20.

**To do (backend), removed from the test suites until implemented:**

| Item | Owner | Note |
|---|---|---|
| `--convert-vyoma-sweep-to-loops` | Jeshwanth | stops with "cannot infer dynamic collection bound for sweep axis 0" |
| `--convert-vyoma-to-std` | Jeshwanth | segmentation fault in `vyoma-opt` |
| O4 strength reduction (required, Tier 1) | Dialect | `vyoma.elevation` is never rewritten to `vyoma.sin_elevation` |
| O6, O7, O8 (optional) | Dialect | do not fire through the driver (O8 is off by default) |
| Driver flags `-O0/-O1/-O2`, `--parallel`, `--no-domain-opts` | Core | next: `--parallel` and `--no-domain-opts` are accepted but not forwarded to the pass pipeline; `-O*` is not handled |
| `--emit-llvm`, LLVM-dialect conversion, `-o`, native binary | Core | next: not started |
| `tests/reference/vyoma_ref.py` | Testing | needed: independent numeric check of positions and elevations once programs run end to end |
| ISSUE: `Sensor` attributes `fov`, `boresight`, `range_limit` not readable | Semantic | whitepaper §2.5 and §3.2 (`s.primary_sensor.range_limit`) fail with `type 'Sensor' has no attribute 'range_limit'`; `boresight` is also missing from `src/semantic/domain_schema.hpp`; the §3.2 program does not compile |
| ISSUE: `in_frame(Frame::ENU, GroundStation or Target)` rejected | Semantic | whitepaper §2.8; `src/semantic/sema.hpp` ~1008 accepts only an Epoch or AttitudeLaw as second argument; `semantic-plan.md` §6.2 says it is supported |
| ISSUE: mixed `GroundNetwork [gs, target]` rejected | Semantic | whitepaper §2.4 allows it; error `array elements must have consistent types: GroundStation vs Target`; `semantic-plan.md` D5 (`GroundAsset`) says it is supported |
| ISSUE: `semantic-plan.md` §6.2, D5 and the `Sensor` table (~339) describe the three items above as working | Semantic | update the doc once the code is fixed |
| ISSUE: `Quaternion` form `v.in_frame(Frame::Body, quaternion)` | Language | whitepaper §2.8 uses it but defines no `Quaternion` type; docs D7/W1 say "not a type"; decide to add the type or get the whitepaper corrected |
| ISSUE: whitepaper uses `target1` in §2.4 `GroundNetwork` but declares `tgt1` | Language | docs W2; tests use `tgt1`; whitepaper typo to confirm |
| ISSUE: `Bool` (whitepaper §2.6, §2.8) vs `Boolean` (§2.1, §3.4) | Language | docs W-note; the lexer accepts only `Boolean`; decide on one spelling or accept both |
| ISSUE: `Void` as a function return type (whitepaper §2.1) vs no function definitions (docs L20, 2026-10-18) | Language | `void f() {}` is a syntax error today; the whitepaper never shows a function declaration; confirm with the team whether functions are in scope |
| TODO: driver `--emit-llvm`, `-O0/-O1/-O2`, `-o`, `--dump-passes` | Core | `codegen-plan.md` ~60 lists them; none exist |
| TODO: dialect op names in `codegen-plan.md` (185, 187) and `optimization-plan.md` (213) | Dialect | `make_grid`, `make_sat`, `orbit_from_cartesian` are not ops; the dialect uses `timegrid` and `construct`; align the docs with `Vyoma.td` |
| TODO: whitepaper §3.1 and §3.2 programs end to end (Tier 1 demo) | Testing | blocked by the Sensor and lowering issues above; no native binary yet |
| O4 on MLIR (required) | Dialect | next in line; the V3 benchmark row uses a hand-written kernel until then |
| `bench/results.md`, `examples/` | Testing | filled in when the benchmarks and viva programs are run (not a mismatch) |


**Status check 2026-10-26 (historical):** the backend has not started. `src/mlirgen`, `src/dialect`, `src/passes`, `src/lowering`, `src/mlirtool`, `runtime/`, `tests/backend`, `tests/codegen` and `bench/` do not exist on `main` or any remote branch, so T0 (due Oct 21) is still open. The MLIR/LLVM 21 toolchain (flex, bison, cmake, clang-21, `mlir-opt`, `mlir-translate`, `mlir-tblgen`, FileCheck, libomp) is installed on the Linux side; configure with `-DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir`. The dates in §7 for Oct 20 to Oct 25 were not met. The plan and deadlines (Nov 3, Nov 9, Nov 11) are unchanged; the §7.1 minimal vertical slice is the Nov 3 target.

Frontend progress: AST construction and initial semantic checking are present; initial AST optimization passes and regression tests are recorded in `CHANGELOG.md`. Semantic coverage and remaining work are documented in `semantic-plan.md`. Backend implementation, MLIR toolchain, code generation, lowering, runtime, end-to-end tests, and benchmarks must be checked against the current repository before being marked complete. Tutorial, reference manual, final report, and final videos remain submission deliverables.

---

## 3. Deadlines and what each must contain

| Date | Deadline | Must exist |
|---|---|---|
| Mon Oct 19 (internal) | AST merged and building | all parser tests green after rewriting the 17 that used removed constructs; `--dump-ast` goldens; interfaces frozen: `ast.hpp`, MLIR conventions (`codegen-plan.md` §3) |
| Wed Oct 21 (internal) | Backend slice T0 | hand-written `.mlir` with `print` goes to a running binary |
| **Tue Oct 27** | **Semantic analysis** (30%) | checker for the rules in `semantic-plan.md` §4, constant folding v0, AST mutation/purity flags; slides PDF, 2-min design video, 5-min demo video, changelog with known bugs, LOC per member, code on GitHub |
| **Fri Nov 20** | **Code generation + optimization** (25%), **viva**, **final** (all deliverables) | Whitepaper §3.1 and §3.2 programs compiled and run end to end; MLIR optimization 2 with measured V0 to V3 speed-ups; slides PDF, 2-min design video, 5-min demo video, changelog, LOC per member; two working and two failing programs; tutorial (K&R ch. 1 style), reference manual (K&R App. A style), report, 15-min video |
| Fri Nov 14 (internal) | Code freeze | clean-clone `make test` + `bench/run.sh`; two non-trivial working and two failing programs; live-change rehearsal started |
| **Fri Nov 20** | **Viva** (10 to 15 min) | same day as the above; everyone can explain every line; live demo; possible live feature change |
| **Fri Nov 20** | **Final** | see the first Nov 20 row |

Marks: language design 20% (done), lexer 15% (done), parser 10% (done), semantic 30%, code generation + optimization 25%. The remaining 55% of the grade is the part still to build; the USP marks come from the strong semantic checker, the optimizations, and the MLIR/LLVM link.

---

## 4. Stages: what each one is, in one place

| # | Stage | Input to output | Plan | Due | Status |
|---|---|---|---|---|---|
| S1 | Lexer | text to tokens | `lexer-plan.md` | Oct 7 | ✅ |
| S2 | Parser (validate) | tokens to accept/reject + `line:col` errors | `parser-plan.md` | Oct 15 | ✅ |
| S3 | AST construction | tokens to AST; `--dump-ast`; golden fixtures | `semantic-plan.md` Part 1 (§2) | Oct 19 | ✅ merged on `main` |
| S4 | Semantic analysis | AST to typed AST + diagnostics | `semantic-plan.md` Part 2 (§3, §4) | Oct 27 | ✅ Semantic checker and regression fixtures implemented; 40/40 semantic tests passed. See `semantic-plan.md` §0 for explicitly deferred scope |
| S5 | **Optimization 1** (AST) | typed AST to optimized typed AST | `semantic-plan.md` Part 3 (§5) | v0 Oct 27, full Nov 1 | ✅ Initial AST optimization passes and annotation logic implemented; optimized-AST regression tests passed. Program-output differential testing awaits codegen |
| S6 | MLIR generation | optimized AST to MLIR module (`vyoma` dialect + standard) | `codegen-plan.md` §3, §6 | Nov 10 | ✅ `src/mlirgen`, 31-op `vyoma` dialect, `--emit-mlir` and `--emit-opt-mlir` on 38/38 positive fixtures (ASan clean); `vyoma-opt` reads the output (dialect `parseType`/`printType` added) |
| S7 | **Optimization 2** (MLIR) | MLIR to optimized MLIR | `optimization-plan.md` §2 | Tier 1 Nov 13, rest Nov 17 | 🟡 O1, O2, O3, O5 fire (pipeline and alone), O8 fires alone; O4 (required) not implemented; O6, O7 optional, not implemented; V0 to V5 benchmark runs (`bench/run.sh`) |
| S8 | Lowering to LLVM dialect | MLIR to `llvm` dialect | `optimization-plan.md` §4 | Nov 10 | 🟡 `src/lowering` builds; sweep-to-loops and to-std not implemented yet (see the To do table); no LLVM-dialect conversion |
| S9 | LLVM IR and native code | `mlir-translate`, `clang`, C runtime | `codegen-plan.md` §1, §5 | Nov 10 | ❌ |
| S0 | Build, driver, tests, benchmarks | all of the above | `codegen-plan.md` §2, §7; `optimization-plan.md` §5 | continuous | 🟡 CI: frontend, backend build, ASan MLIR integration (`.github/workflows/ci.yml`); codegen, per-pass and optimization runners exist (`make test-backend`); CI does not run them yet, no golden/bench runner |
| S10 | Docs, slides, videos, report | final submission | §9 below | Nov 20 | 🟡 |

Naming in the stage plans: AST optimizations are `O1a` to `O1j` (semantic plan §5); MLIR optimizations are `O1` to `O8` (optimization plan §2). Say "AST O1b" or "MLIR O1" to avoid confusion.

### 4.1 Repository layout (✅ exists today, ❌ still to be created)

Only what the compiler needs. The front end is header-only under `src/parser` and `src/semantic`.

```
Vyoma-DSL/
├── CMakeLists.txt  Makefile  Makefile.tests  README.md  CHANGELOG.md   ✅
├── Whitepaper.pdf  .github/workflows/ci.yml                            ✅
├── docs/             full-plan, lexer/parser/semantic/codegen/optimization plans,
│                     language-evolution, semantic-errors               ✅
├── src/
│   ├── lexer/        lexer.l                                           ✅
│   ├── parser/       parser.y  ast.hpp  visitor.hpp                    ✅
│   ├── semantic/     sema, types, symtab, diag, domain_schema,
│   │                 ast_optimizer, constant_propagation (.hpp)        ✅
│   ├── mlirgen/      mlirgen.h  mlirgen.cpp                            ✅
│   ├── dialect/      Vyoma.td  VyomaDialect.h/.cpp                     ✅
│   ├── driver/       main.cpp  lexer_adapter.cpp  ast_printer.hpp      ✅ (--emit-llvm, -o still ❌)
│   ├── passes/       O1 to O8 (sweep-schedule, tabulate, orbit-split, ...)  🟡 O4, O6 to O8 not firing
│   ├── lowering/     vyoma dialect to std (patterns, kernels)            🟡 to-std crashes, sweep-to-loops errors
│   └── mlirtool/     vyoma_opt.cpp                                     ✅
├── runtime/          vyoma_rt.c  vyoma_rt.h  (print, bounds, TLE/JSON)    🟡 builds, not linked to a binary yet
├── tests/
│   ├── lexer/ parser/ vyoma_parser_tests/ ast/ semantic/ optimized-ast/  ✅
│   ├── codegen/ passes/ optimizations/  MLIR goldens, per-pass, O1-O8 effects   ✅ (run scripts: run_codegen/pass/optimization_tests.sh)
│   └── reference/    vyoma_ref.py (independent numeric reference)      ❌
├── bench/            gen_sweep.py, run.sh, bench_optimizations.cpp  ✅ (results.md still to write)
└── examples/         viva programs (2 working, 2 failing), §3.1 and §3.2 ❌
```

Rules: a change to someone else's file goes through a PR they review. New directories are added by the stage owner in the stage's first PR. Generated files (`build/`) are never committed.

---

## 5. Who does what: the split is defined in each stage plan

Each plan has its own work-split section with named workstreams and task tables. Read only the one for your stage.

| Stage plan | Where the split is | Workstreams |
|---|---|---|
| `semantic-plan.md` | §7 (AST, semantic checks, AST optimization) | Core, Expressions, Domain, Testing |
| `codegen-plan.md` | §4 (toolchain, dialect, kernels) and §6 (MLIR generation) | Toolchain, Dialect, Kernels; Core, Expressions, Domain for MLIR generation |
| `optimization-plan.md` | §7 (which workstream owns which optimization) | Kernels, Dialect, Toolchain, Core, Expressions, Domain, Testing |

Workstreams are roles, not people: the team decides who takes each one in the first meeting. Rules: every workstream is reviewed by one other workstream; every member must be able to explain every line (viva).

---

## 6. Decisions to close (owner, date)

| # | Decision | Owner | By |
|---|---|---|---|
| D1 | **AST yes** (supersedes I7). Record as I10 in the evolution log | PM + Architects | Oct 17 (this plan) |
| D2 | Continue after the first semantic error, with an `Error` type to stop cascades | Guru | Oct 19 |
| D4 | Implicit `Int` to `Double` only | Guru | Oct 19 |
| D5 | `GroundNetwork` element type is the internal `GroundAsset` (union of `GroundStation` and `Target` attributes) | Gurus | Oct 19 |
| D6 | Results leave a `sweep` via `print` and the **reduction rule** (`x += e;` on an outer scalar), which enables parallel sweeps | Gurus | Oct 19 |
| D11 | `Satellite sat = fleet[0];` copies (value semantics) | Architects | Oct 19 |
| New built-ins | `Satellite.position(Epoch)`, `GroundStation.position()`, `Target.position()` (replace the whitepaper's `...`) | Gurus | Oct 18 |
| Print formats | exact text for each quantity type (golden test files depend on it) | Testing + Toolchain | Oct 24 |
| Canonical sweep order | time outermost, then asset axes in source order, documented as implementation behaviour (the language leaves order unspecified) | Gurus + Kernels | Oct 24 |
| Languages cut from scope | Body-frame conversions in the backend, rectangular FOV | Gurus | Oct 19 |

---

## 7. Master timeline

| Date | Language / front end (Core, Expressions, Domain, Testing) | Backend (Toolchain, Dialect, Kernels) | Milestone |
|---|---|---|---|
| Oct 17 to Nov 3 (done) | Lexer, parser, AST, semantic analysis (40/40), AST optimization 1 (29/29); MLIR generation emits verified MLIR for 38/38 positive fixtures | MLIR 21 toolchain, `vyoma` dialect, `--emit-mlir`, CI with ASan | Semantic submitted Oct 27 |
| Nov 3 to 6 | `vyoma-opt`, C runtime, driver stages, T0 slice (hand-written `.mlir` to a binary); decide dialect vs plan §3.5 | Lowering patterns, naive `SweepToLoops`, purity traits | |
| Nov 7 to 10 | End-to-end §3.1 and §3.2 programs; `tests/run_codegen_tests.sh` | Numeric kernels; lowering bugs | |
| Nov 11 to 13 | Golden and end-to-end tests; §3.3 and §3.4 programs | O1 to O4 passes, V0 to V3 numbers on generated IR | |
| **Fri Nov 14** | **Code freeze**; clean-clone `make test` + `bench/run.sh` | | |
| Nov 15 to 17 | Viva rehearsal (live change in under 10 minutes by each person); two working and two failing programs; report drafts | Remaining optimizations, optional OpenMP (Tier 3) | |
| Nov 18 to 19 | Tutorial, reference manual, report assembly, final slides and videos | Environment and architecture sections | |
| **Fri Nov 20** | **SUBMIT EVERYTHING** (codegen, viva, final presentation) | | **Single deadline** |

**Slack:** Nov 3 to Nov 20 is 17 days; code freeze Nov 14 leaves 6 days for report, tutorial, manual and videos. The cut list in §8 still applies.

---

## 7.1 Contingency: parallel execution if AST optimization slips (revision 2026-10-25)

**Trigger:** AST Optimization 1 (S5) was not ready by Mon Oct 26 (now implemented). Do not block backend work on the optimized AST. Keep the Nov 14 code freeze as a *minimum end-to-end vertical slice*, and target the broader optimization set by Nov 19. This section makes the existing parallel strategy actionable; it does not claim that backend prerequisites are already working.

### Work in parallel, against frozen contracts

| Track | Owner(s) | Start now / work without waiting for AST O1 | Integration deliverable |
|---|---|---|---|
| A. AST O1 (S5) | Core, Expressions, Domain; Testing reviews | Implement and test the smallest useful set first: constant folding v0 and annotation correctness. Defer propagation/simplification extras if needed. Keep changes inside `src/semantic/ast_optimizer.hpp` and its public interface. | `optimize(typed AST) -> optimized typed AST`; documented annotation invariants and tests. |
| B. MLIR toolchain + runtime (S0/S8/S9) | Toolchain | Confirm the same MLIR major version on the Linux filesystem; finish CMake/tool scripts, `vyoma-opt`, runtime entry point and print functions. Use hand-written MLIR until MLIRGen is ready. | A checked-in command/script that takes a small hand-written `.mlir` file through lowering, `mlir-translate`, clang and runtime to a working executable. |
| C. Dialect + lowering (S6/S8) | Dialect | Freeze ODS operation names, types, operand/result conventions, memory layout and runtime-call ABI. Implement verification and lower each supported op independently of the AST. | Dialect tests plus hand-written IR that lowers successfully to LLVM dialect. |
| D. Kernels + MLIR O2 (S7) | Kernels, with Expressions/Domain review | Implement domain kernels and Tier-1 passes against hand-written MLIR: sweep scheduling/hoisting, per-axis tabulation, elevation strength reduction. Do not wait for generated IR. | Pass tests and before/after IR; each pass has a legality note and a benchmark hook. |
| E. MLIRGen (S6) | Core, Expressions, Domain | Build the AST visitor in separate statement/expression/domain regions. Initially emit only the supported vertical slice (scalars, arithmetic, print), then add arrays, domain ops, `sweep`/`when`. Compile against the frozen dialect API. | `.vy -> typed AST -> MLIR` for the vertical-slice example; later the whitepaper §3.1 program. |
| F. Integration + tests | Testing + one reviewer from each track | Maintain one end-to-end smoke test and a Python/reference comparison. Keep frontend tests green; add backend golden tests from hand-written IR. | Reproducible clean-clone command and test log; record unsupported cases explicitly. |

### Dependency graph: what blocks what

```
Toolchain/runtime ──> hand-written MLIR ──> lowering ──> LLVM IR ──> native binary
        │                    │
        │                    └──> MLIR O2 passes + pass tests/benchmarks
        │
Frozen dialect contract ─────┘
        │
Typed AST ──> AST O1 (in parallel) ──> MLIRGen ──> generated MLIR ──> same backend pipeline
```

Only the **MLIRGen-to-dialect boundary** needs the typed AST and its stable annotations. Backend teams should use hand-written MLIR to test their stages while AST O1 and MLIRGen are still in progress.

### Integration checkpoints

| When | Checkpoint / exit criterion |
|---|---|
| Oct 26 | Toolchain status confirmed; MLIR version and clean build documented; dialect/ABI contract frozen; one owner per track and no overlapping edits to shared files. |
| Oct 27 | Semantic milestone: checker suite green; AST O1 v0 either integrated or explicitly cut to constant-folding/required annotations. Hand-written MLIR still runs independently. |
| Oct 28–29 | MLIRGen scalar/arithmetic/print slice reaches the existing backend pipeline; one `.vy` program produces a native executable. |
| Oct 30 | Whitepaper §3.1 end-to-end example is the priority. If it fails, stop adding features and fix the vertical slice. |
| Nov 4–13 | Integration, runtime, lowering, passes, and regression freeze: end-to-end output matches the reference; measure V0–V3 for MLIR O1–O4 where implemented. Code freeze Nov 14. |
| Nov 20 | Deliver the working supported subset and evidence. Do not claim unsupported language constructs or unmeasured speed-ups. |
| Nov 15–19 | Add remaining O2 passes / broader language coverage, benchmarks, and robustness only after the core path is stable; report, tutorial, manual, videos. |

### Scope cuts if the schedule is slipping

1. **Keep:** frontend semantic correctness; the minimal `.vy -> MLIR -> LLVM IR -> native executable` path; whitepaper §3.1 demo; runtime print; tests and honest limitations.
2. **Keep if possible for the Nov 14 freeze:** MLIR O1–O4 (sweep scheduling/hoisting, orbit split, tabulation, strength reduction) with measured V0–V3 results, as required by the original plan.
3. **Defer first:** AST propagation/simplification beyond constant folding, AST bounds-check elimination, MLIR O5–O8, OpenMP/tiling, extra domain constructs and nonessential polish. Follow §8 for the full cut order.
4. Never make AST O1 a hard prerequisite for backend development; never merge untested dialect/API changes directly into the integration branch.

**Daily coordination (Nov 3–Nov 20):** one 10-minute stand-up; each track posts (a) commit/PR, (b) exact command and test result, (c) blocker, (d) next integration contract. Integrate small PRs daily. Every shared API change must be announced before dependent tracks code against it.

---

## 8. Cut list (in this order, if schedule slips)

1. OpenMP / tiling / SoA layout (MLIR O8).
2. `when` hoisting (MLIR O7), AST bounds-check elimination (O1j), Kepler specialisation beyond a fixed iteration count (MLIR O5).
3. Warnings in the checker; `Orbit` variant tracking; matrix methods (`inverse`, `det`); `propagate` returning `Array<Orbit>`.
4. Real `LoadTLE` / `WalkerDelta` (generate fixed data in the runtime).
5. AST propagation and simplification beyond folding (O1b, O1c).

**Never cut:** the semantic rules marked as viva material (`semantic-plan.md` §8: `Epoch + Epoch`, frame mismatch, missing mandatory field, write inside `sweep`), the end-to-end §3.1 program, MLIR O1 to O4 (hoisting, orbit split, tabulation, strength reduction) with the measured V0 to V3 table, and the final report.

---

## 9. Final submission checklist (Nov 20) and who writes what

Per the course template (whitepaper roles).

| Item | Source material | Writer |
|---|---|---|
| Introduction | whitepaper §1, this plan | whole team |
| Language tutorial (K&R chapter 1 style) | the five whitepaper programs, growing from `Hello` to a sweep | Expressions and Domain |
| Language reference manual (K&R appendix A style) | `semantic-plan.md` §4 rule IDs as sentences, tables §6.3, grammar from `parser.y` | Expressions and Domain |
| Project plan | the schedules in these plans, what slipped, meeting minutes | Core (PM) |
| Language evolution | `language-evolution.md` (L, W, I rows, D1 to D11) | Expressions and Domain (Language Gurus) |
| Compiler architecture | §1 pipeline, AST design, dialect, passes | Dialect with Core |
| Development environment | build scripts, toolchain versions, `make test`, CI commands | Toolchain and Kernels |
| Test plan and test suites | `semantic-plan.md` §8, `codegen-plan.md` §7, `optimization-plan.md` §6 | Testing |
| Conclusions and lessons learned | team retrospective | whole team |
| Appendix: complete source listing | generated by script from `src/`, `include/`, `runtime/` | Toolchain |
| Slides PDF (Google Slides) | demo and USP: AST dump, rule errors, IR dump before/after, speed-up table | Testing drafts, all review |
| 15-min video | 5-min presentation + 10-min demo | Core presents, Domain demos sweep, Kernels demos optimizations |
| Viva: 2 working + 2 failing programs | §3.1 pass analysis and §3.2 coverage (working); `Epoch + Epoch` and frame mismatch (failing) | Testing with Domain |

Per phase (semantic Oct 27 done; codegen, viva and final Nov 20): slides PDF, 2-min design video, 5-min demo video, changelog with known bugs, LOC per member, readable and commented code, everything on GitHub (each member pushes their own code).

---

## 10. Process rules

* **Authorship:** each member commits their own work under their own name and email (per-member lines of code are graded; `.mailmap` merges aliases).
* **Understanding:** every member must be able to explain every line of the compiler and may be asked to implement a new feature live in the viva.
* **Branches:** `main` is always green. Integration branches `semantic` and `codegen`; feature branches per person; small PRs; one reviewer; `make test` must pass before merge.
* **Builds:** MLIR builds in a clone on the Linux filesystem (not `/mnt/c`); WSL has 9 GB of RAM, so one heavy job at a time (`-j4`).
* **Tests first:** every rule ID and every optimization has a failing-then-passing test before it is called done.
* **Weekly:** Mon and Thu 20 minutes: status marks, blockers, decisions. PM updates §2 of this file.
* **Daily during Nov 3 to Nov 20:** 10-minute stand-up.

---

## 11. Top risks

| Risk | Impact | Mitigation |
|---|---|---|
| AST work (3 days) delays the checker | semantic late | Core and Expressions start type/symbol code before the tree is done; fallback day Tue Oct 20 |
| MLIR install or ODS learning curve | codegen late | install today; backend streams work on hand-written `.mlir`; Toy tutorial; source-build fallback overnight |
| Only 7 days between semantic and codegen | demo shows less than planned | backend runs in parallel from Oct 17; Tier 1/2/3 scope with explicit cuts |
| Numeric results disagree with a reference | wrong demo output | independent Python reference by Testing; tolerances in `codegen-plan.md` §7 |
| Merge conflicts in `parser.y` and `MLIRGen` | lost days | regions per owner; frequent rebase; one file per node family in MLIRGen |
| Someone cannot explain their code in the viva | marks | pair reviews, the Nov 15 to 17 live-change rehearsal |
| Parser deliverables not actually submitted | unknown | PM checks today (§2.2) |
