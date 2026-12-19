# Changelog

## Bug fixes (2026-12-19, main)

### Fixed
- Memory: the MLIR buffer-deallocation pipeline runs before LLVM lowering, so tabulation buffers and matrix results are freed. Max RSS of a long `inverse()` sweep drops from 218 MB (-O0) and 69 MB (-O2) to 2.1 MB.
- Earth rotation: `frame_matrix` applies IAU-1976 precession, IAU-1980 nutation and the equation of the equinoxes (`vy_frame_matrix` in the runtime). Earth-fixed positions are within 0.061 km of NASA GMAT at a 2026 epoch (was 45.7 km) and 0.18 km at J2000 (was 0.34 km).
- `Constellation.label` and `GroundNetwork.label` give the variable name; assigning to them is rejected.
- `LoadGroundStations` reads JSON as well as CSV; bad JSON is a runtime error.
- Runtime checks: Keplerian `0 <= e < 1` for runtime values, and TimeGrid start before end.
- `--dump-passes` without `--emit-opt-mlir`, `--emit-llvm` or `-o` is rejected.
- Lexer: an error token no longer causes a follow-on syntax error; a non-ASCII UTF-8 character gives one error.
- Array bounds checks use `scf.if` at every level (needed by buffer deallocation).
- `label` on a Satellite, GroundStation or Target is a read-only `String`: the initializer's label, the fifth CSV column or JSON `label` of `LoadGroundStations` (else `station-N`), the TLE title line (else the catalog number), or `sat-N` for `WalkerDelta`. Assigning it is rejected.
- `in_frame` converts between every pair of ECI, ECEF and ENU: ECEF to ECI uses the transposed frame matrix, ENU to ECEF rotates the local offset back and adds the station, and ECI to ENU and ENU to ECI compose them. Each pair round-trips to within 1e-6 m.
- Latitude, longitude and `min_elevation` known only at run time (constructor, assignment, `LoadGroundStations` row) are range-checked, with the same limits as constants (K7).
- Matrix shapes known at compile time (literals, matrix variables never reassigned, row-assigned or passed to a function, and `transpose`/`inverse`/`mult` of those) are checked at `--check`: `det()`/`inverse()` of a non-square matrix, `mult()` dimension mismatch, `mult(SpatialVector)` of a non-3x3 matrix, rows of different lengths. Other shapes keep the run-time check (K5).
- Earth orientation data: `--eop <file>` or `VYOMA_EOP_FILE` loads an IERS EOP C04 file in GMAT's format; ECI to ECEF then applies UT1-UTC and polar motion. Against GMAT the largest ECEF difference over 24 h falls from 0.18 km (J2000) and 0.061 km (2026) to 1.0 m at both epochs. Without a file the output is unchanged (K2).
- Signed Int `+`, `-`, `*`, unary `-` and `INT64_MIN / -1` overflow is a runtime error (`Int overflow at line L, col C`), and a compile-time error in a constant expression. Cost: `bash bench/run.sh` (no `Int` arithmetic in its loop) shows no change beyond run-to-run noise (driver -O2 median 258 ms with the checks, 270 ms without, same loaded machine); a loop of 2e8 iterations doing only `Int` `+`, `*` and `/` runs 1.31 s without the checks and 1.55 s with them (about 18 % slower).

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
- Dialect still differs from `docs/archive/codegen-plan.md` §3.5 (no `print_*` ops, no `memref` layouts).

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

## Parser phase (2026-10-15)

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

## Lexer phase (2026-10-07)
Flex lexer with unit literals, token dump driver and 20 tests. See `docs/archive/lexer-plan.md`.

### Known bugs (lexer, open at `0947745`)
- A lexical error drops the token, so spurious syntax errors follow (`lexer.l:159-170, 207, 243`); `integer out of range` is followed by `syntax error, unexpected ;`.
- A non-ASCII character gives one error per byte; a UTF-8 BOM is rejected.
- In `--dump-tokens` mode the `strdup` at `lexer.l:209` is never freed.
