# Changelog

## MLIR generation (2026-11-03, branch feature/vyoma-mlir-codegen)

### Added
- `src/mlirgen/mlirgen.{h,cpp}`: typed-AST to MLIR walk, verified with `mlir::verify`; SpatialVector operators (`+ - * / == !=`) and stack slots for reassignable scalars.
- `src/dialect/`: `vyoma` dialect (TableGen `Vyoma.td`, `VyomaDialect.{h,cpp}`) for LLVM/MLIR 21, 14 generic ops, opaque types, no `Pure` traits.
- Driver mode `--emit-mlir` (needs `-DVYOMA_BUILD_BACKEND=ON`).
- GitHub Actions: frontend build and suites, backend build, ASan MLIR integration over every positive fixture (38/38 pass).

### Domain optimizations (draft, same branch)
- Dialect gains `orbit_prep`, `orbit_eval`, `frame_matrix`, `rotate`, `station_position` and `Pure` traits (32 ops).
- `mlirgen.cpp` drafts O1 sweep-invariant hoisting, O3 orbit split and O4 elevation strength reduction. Known problem at `295b49c`: the file does not compile (3 errors), so these are untested and unmeasured.

### Known gaps
- No lowering, `vyoma-opt`, C runtime or native binary; no MLIR golden tests or benchmarks.
- Dialect still differs from `docs/archive/codegen-plan.md` §3.5 (no `print_*` ops, no `memref` layouts). Submission date for everything: 2026-11-20.

## AST optimization 1 (2026-10-26)

### Added
- `src/semantic/ast_optimizer.hpp`, `src/semantic/constant_propagation.hpp`: folding, constant propagation,
  algebraic simplification, dead-code removal, Keplerian eccentricity classes, static bounds-check marking.
- Driver modes `--dump-optimized-ast`, `--dump-constant-propagated-ast`, `--dump-combined-optimized-ast`;
  `--dump-typed-ast` now shows the optimized tree (hints `[no-bounds-check]`, `[ecc-class=N]`), `--no-ast-opt` disables it.
- `tests/run_optimized_ast_tests.sh` and `tests/optimized-ast/` goldens; wired into `make test` and CMake `test`.

### Fixed
- Leak when a `when (true)` is promoted (condition node was never freed).
- `make` now rebuilds when a header changes.

## AST and initial semantic phase (2026-10-23)

### Added
- AST construction in `src/parser/ast.hpp` and `src/parser/parser.y` for the planned
  program, declaration, function, control-flow, sweep/when, expression, domain
  constructor, array, scoped-name, argument, field, axis, and type nodes.
- Source locations, expression annotation slots, explicit assignment operators,
  AST visitors, deterministic `--dump-ast` output, and `--dump-typed-ast`.
- AST golden tests (34 today), split into `tests/ast/pass/{core,parser}` with matching
  expected output directories.
- Initial semantic checking infrastructure and pass/fail semantic fixtures (14 at the time, 47 now) under
  `tests/semantic`, covering basic types, units, time arithmetic, domain values,
  sweeps, collections, names, assignments, and selected diagnostics.

### Changed
- Restored the planned dedicated lexer tokens for `if`, `else`, `while`, `for`,
  `return`, `break`, `continue`, and `Void`.
- `make test` and the CMake test target include the semantic suite in addition to
  lexer, parser, and AST regressions.
- AST fixtures are grouped by origin (`core` versus parser-derived coverage) rather
  than using an ambiguous filename prefix.

### Incomplete by design
- The AST still uses recursive raw-pointer ownership; the arena ownership described
  in `docs/archive/semantic-plan.md` remains future work.
- Semantic analysis currently provides the initial checker and annotations only.
  Full P1 declaration collection, complete P2 typing, P3 flow analysis, and P4
  purity/dependency annotation are still pending.
- Initial AST optimization passes are implemented as recorded above. Remaining AST analysis/optimization work, code generation, MLIR lowering, runtime, and benchmarks remain incomplete.

### Known bugs (semantic phase, open at `6325617`)
- Use of a variable before its declaration passes `--check` and fails in codegen (`declare_top_level`, `sema.hpp:143`, pre-declares all top-level names).
- `a[0] += 1` crashes `--check` (`clone_lvalue` in `parser.y:28-40`).
- A declaration without an initializer of a composite type (`TimeGrid grid;`, `Satellite s;`), an empty `[]` and `String == String` pass `--check` and fail in codegen (`Int z;` and `Double z;` compile and read as 0).
- Sweep axis order is not checked.
- A sweep time axis may shadow an outer name (`Int t = 1;` then `over (t in w)`); the shadow check covers only the iteration axes.
- An Int eccentricity (`Keplerian(e: 0, ...)`) passes `--check` and fails in codegen.
- Accepted with no error: `latitude: 120.0deg`, `WalkerDelta` with `planes: 0` or negative values, changing collection membership (`f[0] = sat1`).
- The AST optimizer turns some Double results into Int (`Int a = 7; print((a + 0.0) / 2);` prints 3).

## Parser phase (due 2026-10-15)

### Added
- `src/parser/parser.y`: full grammar (plan §3). Types, declarations, assignment (`= += -= *= /=`), functions,
  `if / else if / else`, `while`, `for`, `return`, `break`, `continue`, `sweep`, `when`, TimeGrid ranges
  (`a to b step c`), postfix member / index / call chains, named arguments (including `step:`), block
  initialisers, array literals, `Frame::X` scoped names, `Array<T>` and `SpatialVector<Frame::X>` types.
- Zero conflicts (`%expect 0`, `bison -Wall` silent).
- Error recovery: `error` productions on `;` and on the closing `)` / `}` of headers and blocks; at most
  50 syntax errors, then abort. Positions come from `yylloc` (`line:col`).
- `--parse` mode (also the default) in `src/driver/main.cpp`: silent and exit 0 for a valid program; syntax
  errors on stderr, then `N syntax error(s)`, exit 1; lexical errors also give exit 1.
- Tests: `tests/parser` (17 smoke tests) and `tests/vyoma_parser_tests` (65 requirement tests at the time: 31 pass, 34 fail; 56 on 2026-11-05). Runners `tests/run_parser_tests.sh` and `tests/run_vyoma_parser_tests.sh`; `make test` and the
  CMake `test` target run all three suites (102 tests at the time; 196 across six suites on 2026-11-05, 202 now).
- `docs/archive/parser-plan.md`, `docs/archive/language-evolution.md` (decision log, rows L1–L15, I1–I9).

### Changed (lexer)
- `{ID}` stores the identifier text in `vyoma_lval.str_val`.
- `<<EOF>>` rule sets the end-of-file position.
- Floating-point literals are range-checked (`1e999` and `1e999km` are lexical errors).
- Token list now owned by `parser.y`; `token.h` includes `vyoma.tab.h`.
- `.gitattributes` forces LF line endings.

### Decisions
- Unclosed `(`, `{` or `[` is reported at end of file, not at the opener (design decision; the verbose bison message is kept).
- `f() = 3;` and `when` outside `sweep` parse; the semantic phase rejects them (L5, I9).
- Historical note: the earlier no-AST design was superseded by I10 once the AST
  phase was adopted. The current parser builds an AST; the semantic checker runs
  afterward.
- C bison skeleton, generated parser compiled as C++ (I2).
- `Boolean` only, `...` placeholders remain lexical errors (L6, L11).

### Known issues
- **K1 (fixed).** Identifier and string-literal text used to leak in `--parse` mode. The lexer now owns the latest string
  (`last_str` in `lexer.l`); `str_val` is valid only until the next IDENT / STRING token, so the semantic phase must copy it.
  ASan + LeakSanitizer are clean on all 102 inputs in both `--parse` and `--dump-tokens`.
- **K2.** Syntax error messages use bison's verbose text (`unexpected ;`) and do not always list the expected tokens.
- **K3.** Whitepaper §2.8 snippets do not parse verbatim (`Bool`, `...`, `Quaternion`); tests use substituted forms.

### Lines of code per member (git, `src include tests docs`, added / removed)
Author aliases are merged through `.mailmap`. Tests, expected files and docs are included.

| Author | Added | Removed |
|---|---|---|
| Xen00n | 2540 | 0 |
| Krishnan R | 1773 | 344 |
| Dhathvi | 621 | 70 |
| jkskymit | 262 | 38 |

## Lexer phase (2026-10-07)
Flex lexer with unit literals, token dump driver and 20 tests. See `docs/archive/lexer-plan.md`.

### Known bugs (lexer, open at `0947745`)
- A lexical error drops the token, so spurious syntax errors follow (`lexer.l:159-170, 207, 243`); `integer out of range` is followed by `syntax error, unexpected ;`.
- A non-ASCII character gives one error per byte; a UTF-8 BOM is rejected.
- In `--dump-tokens` mode the `strdup` at `lexer.l:209` is never freed.
