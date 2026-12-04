# 4. Project Plan
Author: Praneeth Kodavati

## 4.1 Roles

| Role | Members |
|---|---|
| Language guru | Praneeth Kodavati, Maka Nehith |
| System architect | Maka Nehith, Jeshwanth Krishna |
| Project manager | Krishnan R |
| System integrator | Mahidhar, Budde Dhathvi Charan |
| Tester | Nikunj Pokharel |

## 4.2 Milestones

| Milestone | Date | Status | Deliverables |
|---|---|---|---|
| Team formation | Sep 6 | Done | |
| Whitepaper | end of September | Done | Language design (20% of the grade) |
| Lexer | Wed Oct 7 | Done | Slides, 2-minute design video, 5-minute demo video, changelog, lines of code per member |
| Parser | Thu Oct 15 | Done | Same set |
| AST construction | Oct 19 (internal) | Done | AST-building parser merged on `main`, `--dump-ast` goldens |
| Semantic analysis | Tue Oct 27 | Done | Checker, constant folding, AST optimization; changelog with known bugs |
| Code generation and optimization | originally Tue Nov 3, moved to Fri Nov 20 | Done; open bugs are listed in `docs/CHANGELOG.md` | MLIR generation, `vyoma` dialect, domain passes, lowering, runtime, native binaries |
| Viva | originally Mon Nov 9, moved to Fri Nov 20 | Scheduled | Two working and two failing example programs, live demo, possible live feature change |
| Final submission | originally Wed Nov 11, moved to Fri Nov 20 | In progress | Tutorial, reference manual, report, 15-minute video, slides |

On 3 Nov 2026 the code-generation, viva and final dates were merged into a single deadline, Fri Nov 20. Weights: language design 20%, lexer 15%, parser 10%, semantic analysis 30%, code generation and optimization 25%.

## 4.3 Stages

The compiler was built as the following stages, each with a plan document and its own tests.

| Stage | Input to output | Source | Status |
|---|---|---|---|
| Lexer | text to tokens | `src/lexer/lexer.l` | Done |
| Parser | tokens to AST, with `line:col` errors | `src/parser/parser.y`, `ast.hpp` | Done |
| Semantic analysis | AST to typed AST and diagnostics | `src/semantic/` | Done |
| AST optimization | typed AST to optimized typed AST | `src/semantic/ast_optimizer.hpp`, `constant_propagation.hpp` | Done |
| MLIR generation | AST to a `vyoma`-dialect module | `src/mlirgen/`, `src/dialect/` | Done |
| MLIR optimization | domain passes O1 to O8, step skipping, visibility pruning | `src/passes/` | Done |
| Lowering | `vyoma` dialect to the LLVM dialect | `src/lowering/` | Done |
| LLVM IR and native code | `mlir-translate`, Clang, C runtime | `src/driver/`, `runtime/` | Done |
| Tests, benchmarks, CI | all of the above | `tests/`, `bench/`, `.github/workflows/ci.yml` | Done |
| Documentation | tutorial, manual, report, slides, video | `docs/` | In progress |

Optimizations on the AST are named `O1a` to `O1j` and those on MLIR are `O1` to `O8`; the report says "AST O1b" or "MLIR O1" where the two could be confused.

## 4.4 Repository layout

```
Vyoma-DSL/
├── CMakeLists.txt  Makefile  Makefile.tests  README.md  requirements.txt
├── Whitepaper.pdf  .github/workflows/ci.yml
├── src/
│   ├── lexer/       lexer.l, token and lexer headers
│   ├── parser/      parser.y, ast.hpp, visitor.hpp
│   ├── semantic/    sema, types, symtab, diag, domain_schema, ast_optimizer, constant_propagation
│   ├── mlirgen/     mlirgen.h/.cpp
│   ├── dialect/     Vyoma.td, VyomaDialect.h/.cpp
│   ├── passes/      SweepSchedule, PerAxisTabulation, OrbitSplit, StrengthReduction,
│   │                KeplerSpecialize, Mem2RegLite, WhenHoisting, ParallelSweep,
│   │                StepSkip, VisibilityPrune, PassPipeline
│   ├── lowering/    SweepToLoops, VyomaToStd, ConvertStandardToLLVM, TypeConverter, kernels
│   ├── mlirtool/    vyoma_opt.cpp
│   └── driver/      main.cpp, lexer_adapter.cpp, llvm_emitter.cpp, ast_printer.hpp
├── runtime/         vyoma_rt.c, vyoma_rt.h
├── tests/           lexer parser vyoma_parser_tests ast semantic optimized-ast
│                    codegen passes optimizations reference runtime, run_*.sh scripts
├── bench/           gen_sweep.py, run.sh, run.py, run_kernels.sh, bench_optimizations.cpp, results.md
├── examples/        five whitepaper example programs
├── demos/           expected output for the examples and run.sh
├── scripts/         check-requirements.sh, check-clean-clone.py
└── docs/            plans, language evolution log, report
```

The front end is header-only under `src/parser` and `src/semantic`. Generated files live in the build directories and are not committed.

## 4.5 Process

* **Authorship:** each member commits their own work under their own name and email; per-member lines of code are graded, and every member must be able to explain every line and implement a small feature live in the viva.
* **Branches and reviews:** `main` holds the front end and is kept green. Backend work happened on integration branches and feature branches per person, merged by small pull requests with one reviewer. Changes to another member's file went through a pull request that member reviewed.
* **Tests first:** each rule ID and each optimization has a test that fails before the change and passes after it; `make test` and `make test-all` must pass before merging.
* **CI:** `.github/workflows/ci.yml` builds the front end, builds the MLIR backend and runs its suites, and runs an AddressSanitizer end-to-end job (section 7).
* **Builds:** MLIR builds were done on the Linux filesystem rather than a Windows-mounted path, one heavy job at a time.
* **Reviews of the finished code:** the front end, the MLIR passes and lowering, and the step-skipping and visibility-pruning passes each had a code review, and the documentation was checked against the compiler's behaviour.

## 4.6 Meeting log

The team did not hold formal weekly meetings. Coordination, task assignment and decisions took place in a WhatsApp group; decisions that affected the language are recorded in the language evolution log (section 5).

## 4.7 Remaining work

Open compiler bugs are listed in the known limitations of the reference manual (section 3, §13) and the known-bugs lists in `docs/CHANGELOG.md`.
