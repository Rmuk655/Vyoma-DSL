# Vyoma Full Plan: from today to the final submission

**Written:** Sat 2026-10-17. **Final (strict):** Wed 2026-11-11. **Viva:** Mon 2026-11-09.
**Team:** 7 members. **This file is the master plan.** Details live in the stage plans:
`lexer-plan.md`, `parser-plan.md`, `semantic-plan.md` (AST, semantic checks, optimization 1), `codegen-plan.md` (MLIR dialect, MLIR generation, runtime), `optimization-plan.md` (optimization 2, lowering to LLVM, benchmarks), `language-evolution.md` (decision log).

## Which document do I read?

**Start here (this file):** the whole flow, status, owners, dates. The other files are details for one stage; you only need yours.

| I work on | Read | Due |
|---|---|---|
| Lexer, parser (done) | `lexer-plan.md`, `parser-plan.md` | Oct 7, Oct 15 |
| AST, semantic checks, AST optimization | `semantic-plan.md` | AST Oct 19, semantic **Oct 27** |
| MLIR dialect, MLIR generation, runtime, driver, tests | `codegen-plan.md` | **Nov 3** |
| MLIR optimization, lowering to LLVM, benchmarks | `optimization-plan.md` | **Nov 3** (core), Nov 7 (rest) |
| Core language decision | `language-evolution.md` | log every change |

Approximate dates for the whole flow: AST **Oct 19** · semantic analysis **Oct 27** · AST optimization v0 Oct 27, full Nov 1 · MLIR generation Nov 1 · MLIR optimization and lowering Nov 1 to 3 (rest by Nov 7) · code generation + optimization submission **Nov 3** · viva **Nov 9** · final report, tutorial, manual, videos **Nov 11**.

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
   |       `vyoma` dialect + scf/cf/arith/math/memref/vector    ❌ Oct 25-Nov 1
   v
 MLIR module (domain level)
   |  [S7] OPTIMIZATION 2 on MLIR: sweep scheduling and hoisting,
   |       per-axis tabulation, elevation strength reduction,
   |       Kepler specialisation, canonicalize/CSE/LICM         ❌ Oct 22-Nov 7
   v
 optimized MLIR module
   |  [S8] lowering: `vyoma` ops -> arith/math/vector/scf/memref/func,
   |       then -> `llvm` dialect                               ❌ Oct 20-Nov 1
   v
 LLVM-dialect MLIR
   |  [S9] mlir-translate -> LLVM IR -> clang -O2 + C runtime -> binary   ❌ Oct 19-Nov 1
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
| **S2 Parser** | Validating parser delivered Oct 15 (`41a4864`, 102/102 tests). Since then the parser builds an AST (Praneeth `c190716`, Nehith, `Xen00n`); the AST parser is merged on `main` and builds the AST; see the current parser and AST tests. Control flow and functions were removed on Oct 18, restored briefly on Oct 23 and removed again on Oct 24 (L20 confirmed) |
| Driver (lex, parse) | `src/driver/main.cpp`: `--dump-tokens`, `--parse` |
| Build | `CMakeLists.txt` and fallback `Makefile` for flex/bison; `make test` and CMake `test` target; `Makefile.tests` |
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

**Status check 2026-10-26:** the backend has not started. `src/mlirgen`, `src/dialect`, `src/passes`, `src/lowering`, `src/mlirtool`, `runtime/`, `tests/backend`, `tests/codegen` and `bench/` do not exist on `main` or any remote branch, so T0 (due Oct 21) is still open. The MLIR/LLVM 21 toolchain (flex, bison, cmake, clang-21, `mlir-opt`, `mlir-translate`, `mlir-tblgen`, FileCheck, libomp) is installed on the Linux side; configure with `-DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir`. The dates in §7 for Oct 20 to Oct 25 were not met. The plan and deadlines (Nov 3, Nov 9, Nov 11) are unchanged; the §7.1 minimal vertical slice is the Nov 3 target.

Frontend progress: AST construction and initial semantic checking are present; initial AST optimization passes and regression tests are recorded in `CHANGELOG.md`. Semantic coverage and remaining work are documented in `semantic-plan.md`. Backend implementation, MLIR toolchain, code generation, lowering, runtime, end-to-end tests, and benchmarks must be checked against the current repository before being marked complete. Tutorial, reference manual, final report, and final videos remain submission deliverables.

---

## 3. Deadlines and what each must contain

| Date | Deadline | Must exist |
|---|---|---|
| Mon Oct 19 (internal) | AST merged and building | all parser tests green after rewriting the 17 that used removed constructs; `--dump-ast` goldens; interfaces frozen: `ast.hpp`, MLIR conventions (`codegen-plan.md` §3) |
| Wed Oct 21 (internal) | Backend slice T0 | hand-written `.mlir` with `print` goes to a running binary |
| **Tue Oct 27** | **Semantic analysis** (30%) | checker for the rules in `semantic-plan.md` §4, constant folding v0, AST mutation/purity flags; slides PDF, 2-min design video, 5-min demo video, changelog with known bugs, LOC per member, code on GitHub |
| **Tue Nov 3** | **Code generation + optimization** (25%) | Whitepaper §3.1 and §3.2 programs compiled and run end to end; AST optimization 1 (basic); MLIR optimization 2 (sweep hoisting, tabulation, strength reduction) with measured V0 to V3 speed-ups; same deliverables as above |
| Sun Nov 8 (internal) | Viva package | two non-trivial working and two failing programs (semantic failures), live-change rehearsal done |
| **Mon Nov 9** | **Viva** (10 to 15 min) | everyone can explain every line; live demo; possible live feature change |
| **Wed Nov 11 (strict)** | **Final** | tutorial (K&R chapter 1 style), reference manual (K&R appendix A style), project report (all sections of the course template), 15-min video (5-min presentation + 10-min demo), slides PDF |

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
| S6 | MLIR generation | optimized AST to MLIR module (`vyoma` dialect + standard) | `codegen-plan.md` §3, §6 | Nov 1 | ❌ |
| S7 | **Optimization 2** (MLIR) | MLIR to optimized MLIR | `optimization-plan.md` §2 | Tier 1 Nov 2, rest Nov 7 | ❌ |
| S8 | Lowering to LLVM dialect | MLIR to `llvm` dialect | `optimization-plan.md` §4 | Nov 1 | ❌ |
| S9 | LLVM IR and native code | `mlir-translate`, `clang`, C runtime | `codegen-plan.md` §1, §5 | Nov 1 | ❌ |
| S0 | Build, driver, tests, benchmarks | all of the above | `codegen-plan.md` §2, §7; `optimization-plan.md` §5 | continuous | 🟡 |
| S10 | Docs, slides, videos, report | final submission | §9 below | Nov 11 | 🟡 |

Naming in the stage plans: AST optimizations are `O1a` to `O1j` (semantic plan §5); MLIR optimizations are `O1` to `O8` (optimization plan §2). Say "AST O1b" or "MLIR O1" to avoid confusion.

### 4.1 Repository layout (✅ exists today, ❌ to be created; owner in brackets)

```
Vyoma-DSL/
├── CMakeLists.txt  Makefile  Makefile.tests  README.md  CHANGELOG.md  .mailmap      ✅  [Toolchain builds, Core changelog]
├── Whitepaper.pdf                                                                  ✅
├── docs/
│   ├── full-plan.md  lexer-plan.md  parser-plan.md  language-evolution.md           ✅
│   ├── semantic-plan.md  codegen-plan.md  optimization-plan.md                      ✅
│   └── semantic-errors.md                                                          ❌  [Testing]  error-message catalog
├── include/vyoma/
│   ├── lexer/        lexer.h  token.h  tokeninfo.h                                 ✅
│   ├── ast/          ast.h  arena.h                                                ❌  [Core]  S3
│   ├── semantic/     type.h  symtab.h  diag.h  builtins.h                          ❌  [Core, Domain]  S4
│   ├── opt/          astopt.h                                                      ❌  [Core, Expressions, Domain]  S5
│   ├── mlirgen/      mlirgen.h                                                     ❌  [Core, Expressions, Domain]  S6
│   └── dialect/      layout.h  (shared with runtime)                               ❌  [Dialect]
├── src/
│   ├── lexer/        lexer.l                                                       ✅
│   ├── parser/       parser.y   (gains AST-building actions)                       ✅ → ❌  [Core, Expressions, Domain]  S3
│   ├── ast/          ast.cpp  printer.cpp   (--dump-ast)                           ❌  [Core]
│   ├── semantic/     type.cpp symtab.cpp diag.cpp stmt.cpp flow.cpp                ❌  [Core]
│   │                 expr.cpp ops.cpp constfold.cpp lvalue.cpp                     ❌  [Expressions]
│   │                 domain_types.cpp construct.cpp builtins.cpp callmatch.cpp
│   │                 methods.cpp frames.cpp sweep.cpp                              ❌  [Domain]
│   ├── opt/          dce.cpp mutation.cpp   [Core]   constprop.cpp simplify.cpp   [Expressions]
│   │                 purity.cpp deps.cpp   [Domain]                                     ❌  S5 (AST optimization 1)
│   ├── mlirgen/      mlirgen.cpp (module, statements) [Core]  expr [Expressions]  domain, sweep [Domain]   ❌  S6
│   ├── dialect/      Vyoma.td  Vyoma.cpp                                           ❌  [Dialect]
│   ├── passes/       SweepSchedule.cpp  Tabulate.cpp  StrengthReduce.cpp           ❌  [Kernels]  S7 (optimization 2)
│   │                 KeplerSpecialize.cpp [Expressions]  Mem2RegLite.cpp [Core]  WhenHoist.cpp [Domain]
│   ├── lowering/     TypeConverter.cpp  Patterns.cpp  SweepToLoops.cpp  [Dialect]
│   │                 kernels.cpp  [Kernels]                                             ❌  S8
│   ├── mlirtool/     vyoma_opt.cpp                                                 ❌  [Toolchain]
│   └── driver/       main.cpp  lexer_adapter.cpp                                   ✅ (grows: --dump-ast, --check, --emit-*)  [Core, Toolchain]
├── runtime/          vyoma_rt.c  vyoma_rt.h                                        ❌  [Toolchain]  S9
├── scripts/          build-backend.sh                                              ❌  [Toolchain]
├── tests/
│   ├── lexer/  parser/  vyoma_parser_tests/  run_*_tests.sh                        ✅
│   ├── ast/            --dump-ast goldens                                          ❌  [Testing]
│   ├── semantic/       pass/ fail/ expected/  run_semantic_tests.sh (14)           🟡  [Testing]
│   ├── backend/        hand-written .mlir + expected                               ❌  [Dialect, Kernels]
│   ├── codegen/        pass/ mlir/ opt/ expected  run_codegen_tests.sh             ❌  [Testing, Toolchain]
│   └── reference/      vyoma_ref.py  (independent numeric reference)               ❌  [Testing]
├── bench/            gen_sweep.py  run.sh  results.md                              ❌  [Testing, Kernels]
├── examples/         the viva programs (2 working, 2 failing) and demo programs     ❌  [Testing, Domain]
├── demos/            demo scripts for the phase videos                              ❌  [Testing]
└── cmake/            helper modules (MLIR find)                                    ❌  [Toolchain]
```

Rules: one owner per file (the bracket); a change to someone else's file goes through a PR they review. New directories are added by the stage owner in the stage's first PR. Generated files (`build/`) are never committed.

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
| Languages cut from scope | Body-frame conversions in the backend, rectangular FOV, SGP4, drag (already listed as future work) | Gurus | Oct 19 |

---

## 7. Master timeline

| Date | Language / front end (Core, Expressions, Domain, Testing) | Backend (Toolchain, Dialect, Kernels) | Milestone |
|---|---|---|---|
| **Sat Oct 17** | Core drafts `ast.hpp` (done: Praneeth landed it Oct 18); Domain adds `position()` built-ins to the plan; Testing starts error catalog and AST goldens | `apt install` MLIR 21 (all three); Toy tutorial ch. 1 to 3 | Plans reviewed |
| **Sun Oct 18** | `ast.hpp` frozen; Core: fix the build, `Loc`, printer; Expressions, Domain: grammar regions; Core and Expressions start `Type`/`Symbol`/`Scope`/`Diag` | CMake `VYOMA_BUILD_BACKEND`; draft `Vyoma.td`; Python reference for the kernels | |
| **Mon Oct 19** | Core, Expressions, Domain finish grammar regions. **AST merged, build fixed, parser tests green.** Decisions D2 to D12 closed | Conventions frozen (`codegen-plan.md` §3); Dialect and Kernels agree the kernel interface | **AST milestone** |
| Tue Oct 20 | Semantic: P1, scopes, declarations, literals, arithmetic, attribute tables | `vyoma-opt` + runtime `main`/print; first hand-written `.mlir` lowers | |
| **Wed Oct 21** | Assignment, `sweep`/`when` scopes, quantities, built-in registry | **T0: hand-written `.mlir` runs as a binary** | **Backend slice** |
| Thu Oct 22 | Flow checks, `Range`/`Index`/`ArrayLit`, frames, `sweep`/`when` | Lower `station_position`, `frame_matrix`, `rotate`, `elevation`; V0 benchmark on hand-written sweep | |
| Fri Oct 23 | Cascade review, mutation (O1e) and purity (O1f), constant folding v0 | Hoisting pass v1 on hand-written IR (V1 number) | |
| **Sat Oct 24** | **Semantic integration day** | Naive `SweepToLoops`; strength-reduction prototype | |
| Sun Oct 25 | Fixes; docs; slides. Core, Expressions start MLIRGen skeletons | `--emit-mlir` plumbing | |
| **Mon Oct 26** | **Semantic freeze at noon**; clean-clone test; record videos | | |
| **Tue Oct 27** | **SUBMIT SEMANTIC** | | **Deadline 1** |
| Wed Oct 28 | MLIRGen (Core, Expressions, Domain) + AST optimization 1 (O1b to O1j) | Passes on generated IR; tabulation (O2) | |
| Thu Oct 29 | MLIRGen continues; first end-to-end `.vy` (scalars + print) | Lowering bugs; `sweep` lowering | |
| Fri Oct 30 | End-to-end §3.1 program | Numeric tests against the reference | |
| Sat Oct 31 | Integration day for codegen | | |
| Sun Nov 1 | Bug fixes; all O1a to O1h in | V1 to V3 numbers on generated IR | |
| **Mon Nov 2** | **Code freeze evening**; clean-clone `make test` + `bench/run.sh` | | |
| **Tue Nov 3** | **SUBMIT CODE GENERATION** (slides, 2-min and 5-min videos, changelog, LOC) | | **Deadline 2** |
| Nov 4 to 7 | §3.3 and §3.4 programs; remaining optimizations (Kepler specialisation, `when` hoisting); report drafts | V4 number; optional OpenMP (Tier 3) | |
| Sun Nov 8 | Viva rehearsal: live change in under 10 minutes by each person | | |
| **Mon Nov 9** | **VIVA** | | |
| Tue Nov 10 | Tutorial, reference manual, report assembly, final slides | Environment and architecture sections | |
| **Wed Nov 11** | **SUBMIT FINAL** (strict) | | **Deadline 3** |

**Slack:** zero between Oct 27 and Nov 3 for the main path, which is why the backend starts today and the cut list in §8 exists.

---

## 7.1 Contingency: parallel execution if AST optimization slips (revision 2026-10-25)

**Trigger:** AST Optimization 1 (S5) is not ready by Mon Oct 26. Do not block backend work on the optimized AST. Keep the Nov 3 goal as a *minimum end-to-end vertical slice*, and target the broader optimization set by Nov 7. This section makes the existing parallel strategy actionable; it does not claim that backend prerequisites are already working.

### Work in parallel, against frozen contracts

| Track | Owner(s) | Start now / work without waiting for AST O1 | Integration deliverable |
|---|---|---|---|
| A. AST O1 (S5) | Core, Expressions, Domain; Testing reviews | Implement and test the smallest useful set first: constant folding v0 and annotation correctness. Defer propagation/simplification extras if needed. Keep changes inside `src/opt/` and its public interface. | `optimize(typed AST) -> optimized typed AST`; documented annotation invariants and tests. |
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
| Oct 31–Nov 2 | Integration and regression freeze: end-to-end output matches the reference; run clean-clone tests; measure V0–V3 for MLIR O1–O4 where implemented. |
| Nov 3 | Deliver the working supported subset and evidence. Do not claim unsupported language constructs or unmeasured speed-ups. |
| Nov 4–7 | Add remaining O2 passes / broader language coverage, benchmarks, and robustness only after the core path is stable. |

### Scope cuts if the schedule is slipping

1. **Keep:** frontend semantic correctness; the minimal `.vy -> MLIR -> LLVM IR -> native executable` path; whitepaper §3.1 demo; runtime print; tests and honest limitations.
2. **Keep if possible for the Nov 3 core:** MLIR O1–O4 (sweep scheduling/hoisting, orbit split, tabulation, strength reduction) with measured V0–V3 results, as required by the original plan.
3. **Defer first:** AST propagation/simplification beyond constant folding, AST bounds-check elimination, MLIR O5–O8, OpenMP/tiling, extra domain constructs and nonessential polish. Follow §8 for the full cut order.
4. Never make AST O1 a hard prerequisite for backend development; never merge untested dialect/API changes directly into the integration branch.

**Daily coordination (Oct 26–Nov 3):** one 10-minute stand-up; each track posts (a) commit/PR, (b) exact command and test result, (c) blocker, (d) next integration contract. Integrate small PRs daily. Every shared API change must be announced before dependent tracks code against it.

---

## 8. Cut list (in this order, if schedule slips)

1. OpenMP / tiling / SoA layout (MLIR O8).
2. `when` hoisting (MLIR O7), AST bounds-check elimination (O1j), Kepler specialisation beyond a fixed iteration count (MLIR O5).
3. Warnings in the checker; `Orbit` variant tracking; matrix methods (`inverse`, `det`); `propagate` returning `Array<Orbit>`.
4. Real `LoadTLE` / `WalkerDelta` (generate fixed data in the runtime).
5. AST propagation and simplification beyond folding (O1b, O1c).

**Never cut:** the semantic rules marked as viva material (`semantic-plan.md` §8: `Epoch + Epoch`, frame mismatch, missing mandatory field, write inside `sweep`), the end-to-end §3.1 program, MLIR O1 to O4 (hoisting, orbit split, tabulation, strength reduction) with the measured V0 to V3 table, and the final report.

---

## 9. Final submission checklist (Nov 11) and who writes what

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

Per phase (Oct 27, Nov 3): slides PDF, 2-min design video, 5-min demo video, changelog with known bugs, LOC per member, readable and commented code, everything on GitHub (each member pushes their own code).

---

## 10. Process rules

* **Authorship:** each member commits their own work under their own name and email (per-member lines of code are graded; `.mailmap` merges aliases).
* **Understanding:** every member must be able to explain every line of the compiler and may be asked to implement a new feature live in the viva.
* **Branches:** `main` is always green. Integration branches `semantic` and `codegen`; feature branches per person; small PRs; one reviewer; `make test` must pass before merge.
* **Builds:** MLIR builds in a clone on the Linux filesystem (not `/mnt/c`); WSL has 9 GB of RAM, so one heavy job at a time (`-j4`).
* **Tests first:** every rule ID and every optimization has a failing-then-passing test before it is called done.
* **Weekly:** Mon and Thu 20 minutes: status marks, blockers, decisions. PM updates §2 of this file.
* **Daily during Oct 28 to Nov 3:** 10-minute stand-up.

---

## 11. Top risks

| Risk | Impact | Mitigation |
|---|---|---|
| AST work (3 days) delays the checker | semantic late | Core and Expressions start type/symbol code before the tree is done; fallback day Tue Oct 20 |
| MLIR install or ODS learning curve | codegen late | install today; backend streams work on hand-written `.mlir`; Toy tutorial; source-build fallback overnight |
| Only 7 days between semantic and codegen | demo shows less than planned | backend runs in parallel from Oct 17; Tier 1/2/3 scope with explicit cuts |
| Numeric results disagree with a reference | wrong demo output | independent Python reference by Testing; tolerances in `codegen-plan.md` §7 |
| Merge conflicts in `parser.y` and `MLIRGen` | lost days | regions per owner; frequent rebase; one file per node family in MLIRGen |
| Someone cannot explain their code in the viva | marks | pair reviews, the Nov 8 live-change rehearsal |
| Parser deliverables not actually submitted | unknown | PM checks today (§2.2) |
