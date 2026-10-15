# Changelog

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
- Tests: `tests/parser` (17 smoke tests) and `tests/vyoma_parser_tests` (65 requirement tests: 31 pass,
  34 fail). Runners `tests/run_parser_tests.sh` and `tests/run_vyoma_parser_tests.sh`; `make test` and the
  CMake `test` target run all three suites (102 tests).
- `docs/parser-plan.md`, `docs/language-evolution.md` (decision log, rows L1–L15, I1–I9).

### Changed (lexer)
- `{ID}` stores the identifier text in `vyoma_lval.str_val`.
- `<<EOF>>` rule sets the end-of-file position.
- Floating-point literals are range-checked (`1e999` and `1e999km` are lexical errors).
- Token list now owned by `parser.y`; `token.h` includes `vyoma.tab.h`.
- `.gitattributes` forces LF line endings.

### Decisions
- No AST: the parser validates only; semantic checks come later through grammar actions and a symbol table (I7).
- C bison skeleton, generated parser compiled as C++ (I2).
- `Boolean` only, `...` placeholders remain lexical errors (L6, L11).

### Known issues
- **K1 (fixed).** Identifier and string-literal text used to leak in `--parse` mode. The lexer now owns the latest string
  (`last_str` in `lexer.l`); `str_val` is valid only until the next IDENT / STRING token, so the semantic phase must copy it.
  ASan + LeakSanitizer are clean on all 102 inputs in both `--parse` and `--dump-tokens`.
- **K2.** Syntax error messages use bison's verbose text (`unexpected ;`) and do not always list the expected tokens.
- **K3.** An unclosed `(`, `{` or `[` is reported at end of file, not at the opener.
- **K4.** `f() = 3;` and `when` outside `sweep` parse; the semantic phase rejects them (L5, I9).
- **K5.** Whitepaper §2.8 snippets do not parse verbatim (`Bool`, `...`, `Quaternion`); tests use substituted forms.

### Lines of code per member (git, `src include tests docs`, added / removed)
Git author names are not unified, so the same person may appear twice. Merge before submitting.

| Author | Added | Removed |
|---|---|---|
| Xen00n | 2540 | 0 |
| Krishnan / Krishnan R | 1415 | 299 |
| Dhathvi | 621 | 70 |
| Rmuk655 | 320 | 1 |
| jkskymit | 262 | 38 |

## Lexer phase (2026-10-07)
Flex lexer with unit literals, token dump driver and 20 tests. See `docs/lexer-plan.md`.
