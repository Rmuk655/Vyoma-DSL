# Vyoma-DSL parser test cases (plan-aligned)

This suite is generated from `parser-plan.md` §§3, 6, 8, and 9 and checked against the available `lexer.l` token/rule definitions. It intentionally tests language grammar rather than satellite/flight workflows wherever possible; the `Satellite`, `Target`, and `GroundStation` block initialisers remain because the parser plan explicitly requires block-initialiser coverage using keyword types.

## Layout

- `pass/vy/` — 20 candidate-valid `.vy` files.
- `fail/vy/` — 22 candidate-invalid `.vy` files, including the explicit plan failures and additional lexer/grammar candidates.

## Plan requirements covered

- Declarations for every simple type keyword listed in §3.2.
- Numeric, string, boolean, and unit literals; valid lexer escapes are `\"`, `\\`, `\n`, and `\t`.
- Array literals, `Array<T>(...)`, nested arrays/generics, and `SpatialVector<Frame::X>` in variable/parameter/return positions.
- Block initialisers; positional, named, and mixed call arguments; scoped names.
- The exact precedence expressions from §8, plus lvalue member/index chains and compound assignments.
- Functions, all return forms, `if/else if/else`, `while`, `for` optional clauses, `break`, `continue`, and top-level script statements.
- `sweep` with one, two, and three asset axes, one time axis, and nested `when`.
- Explicit failures from §§6 and 9, plus a multiple-error recovery case.

## Verification status — read before running

**These are source-level test inputs, not confirmed parser results.** The provided files included the parser plan and lexer implementation, but not the actual `src/parser/parser.y` or a built `vyoma` executable. Therefore no file here is claimed to have passed the parser.

- **Lexer-grounded:** keyword/type spellings, operators and punctuation, unit suffixes (`m`, `km`, `deg`, `rad`, `s`, `min`, `hours`, `days`), and the four string escapes above were checked against the supplied `lexer.l`.
- **Grammar-plan-grounded:** the intended pass/fail classification follows the productions and explicit test checklist in `parser-plan.md`.
- **Needs execution against the implementation:** every file, including those grounded in the plan, must be run through the actual parser to confirm behavior and generate `.expected` AST/stderr fixtures.
- **Lexer-dependent candidates:** `fail/vy/19_unknown_unit_suffix.vy`, `20_unsupported_escape.vy`, `21_unterminated_string.vy`, and `22_integer_scientific_notation.vy` are expected to trigger lexer diagnostics under the supplied lexer rules. They test the driver’s non-zero exit behavior as well as parsing. In particular, the current lexer’s `DOUBLE` rule requires digits before and after a decimal point, so `1e3` is not the supported scientific-notation form; use `1.0e3` for a valid candidate.
- **Semantic validity is not asserted:** the parser plan says name/type/frame/unit checks belong to the semantic phase. Unresolved identifiers or mixed argument styles can still be syntactically valid.

## Running and expected fixtures

Place these directories under `tests/parser/` or copy their contents to `tests/parser/pass/vy/` and `tests/parser/fail/vy/`. The plan calls for companion `expected/*.expected` files and `tests/run_parser_tests.sh`; those fixtures are not fabricated here because the actual AST dump and diagnostic formatting must be captured from the built parser.

For each `pass` file, confirm successful parsing and stable `--dump-ast` output across two runs. For each `fail` file, confirm non-zero status and the intended syntax/lexical diagnostic. Run the multiple-error case to verify recovery at `;` and `}` and the 20-error limit. Run failing cases under ASan or Valgrind to check `%destructor` behavior once the parser is implemented.
