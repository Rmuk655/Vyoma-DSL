# Vyoma Parser Plan

**Deadline:** Thu, Oct 15 (working parser + demo)
**Update (2026-10-18):** this plan describes the validating parser delivered on Oct 15. Since then (Praneeth, `56f0097`, `ef8707c`, `c190716`) the language lost `if/else/while/for/break/continue/return` and function definitions (L20 in `language-evolution.md`), `sweep` gained a one-axis form (L21), and the parser builds an AST (I10). Sections 2 to 4 and decisions 1, 3, 7 and 13 below describe the old grammar and are kept as history. The current grammar is `src/parser/parser.y`; the status of the AST work is in `semantic-plan.md` §0.
**Status (2026-10-15):** implemented. `bison -Wall` reports no conflicts (`%expect 0`), and `make test` passes 102 / 102 on that date (20 lexer, 17 parser smoke, 65 parser requirement tests; on 2026-11-05 the parser requirement suite has 56 tests and the six suites total 196)
**Tool:** bison with its default C skeleton (`yyparse`, `%union`), compiled as C++. No AST: the parser only validates, and semantic checking is done later by actions plus a symbol table (decision 13). See decision 12
**Source of truth:** the whitepaper (`Whitepaper.pdf`), plus the decisions in §9 below
**Input:** the token stream from the flex lexer (`lexer-plan.md`)

---

## 1. Goal

Decide whether the token stream is a valid Vyoma program, or report syntax errors with `line:col` and keep going.
The parser does **not** check types, frames, units or names. That is the semantic phase
(Oct 27). The parser only decides whether the program has the right *shape*.

`vyoma --parse file.vy` exits 0 and prints nothing for a valid program, and prints `line:col`
syntax errors with exit status 1 otherwise. This is what we show in the Oct 15 demo, next to
the existing `--dump-tokens`.

---

## 2. What the whitepaper requires us to parse

| Whitepaper § | Construct | Grammar rule (§3) |
|---|---|---|
| 2.1, 2.3 | `Distance alt = 500.0km;` and the other typed declarations | `var_decl` |
| 2.2 | `[a, b, c]`, `Array<Double>(100, 0.0)`, `dcm[1][2]`, `telemetry[1] = 45.2;` | `array_lit`, `Array<T>(...)` call, `index`, `assign` |
| 2.3 | `start to end step 5s` | `range_expr` |
| 2.3, 2.7 | `a + b`, `end - start`, `-122.41deg`, `v * 2.5` | binary / unary operators |
| 2.4 | `Satellite { orbit: o, mass: 250.0 }`, `GroundStation { ... }`, `Target { ... }`, `Sensor { ... }` | `block_init` |
| 2.4 | `sat.mass = 150.0;`, `fleet2[0].mass = 150.0;` | `assign` with an lvalue chain |
| 2.4, 2.5 | `LoadTLE("f.tle")`, `WalkerDelta(sats: 24, planes: 6, ...)`, `Keplerian(a: ..., e: ...)` | `call` with named arguments |
| 2.5 | `SpatialVector<Frame::ECI>(x: 1.0, y: 0.0, z: 0.0)` as a type and as a constructor | `type`, `type '(' args ')'` |
| 2.5 | `Frame::ECI`, `FOV::Circular(half_angle: 15.0deg)`, `AttitudeLaw::TargetTracking(gs)`, `Sensor::None` | `scoped_name` |
| 2.6 | C operator precedence, `&&` `||` `!` | §3.3 table |
| 2.8 | `v.dot(w)`, `r.in_frame(Frame::ECEF, t)`, `orb.propagate(start: t0, duration: 1.0days, step: 10.0s)` | postfix `.` + `call` |
| 2.9 | `sweep (s in fleet, g in network) over (t in window) { ... }` | `sweep_stmt` |
| 2.9 | `when (el >= g.min_elevation) { ... }` (nested allowed) | `when_stmt` |
| 3.1 to 3.5 | Top-level programs: declarations, then a `sweep`, with no `main` | `program` is a list of items |

Compound assignment remains supported. Function definitions and the `if`/`else`, `while`,
`for`, `return`, `break`, and `continue` constructs are out of scope and are not part of the
current grammar.

---

## 3. Grammar

### 3.1 Program and statements

```
program     := stmt* EOF

stmt        := var_decl ';'
             | assign ';'
             | expr ';'
             | block
             | sweep_stmt
             | when_stmt

block       := '{' stmt* '}'
var_decl    := type IDENT ['=' expr]
assign      := lvalue ('=' | '+=' | '-=' | '*=' | '/=') expr
lvalue      := IDENT | lvalue '.' IDENT | lvalue '[' expr ']'



sweep_stmt  := 'sweep' '(' axis (',' axis)* ')' 'over' '(' axis ')' block
axis        := IDENT 'in' expr
when_stmt   := 'when' '(' expr ')' block
```

### 3.2 Types

```
type        := 'Int' | 'Double' | 'Boolean' | 'String' | 'Void'
             | 'Distance' | 'Angle' | 'Duration' | 'Epoch' | 'TimeGrid'
             | 'Frame' | 'Orbit' | 'FOV' | 'Sensor' | 'AttitudeLaw'
             | 'Satellite' | 'GroundStation' | 'Target'
             | 'Constellation' | 'GroundNetwork'
             | 'Array' '<' type '>'
             | 'SpatialVector' '<' 'Frame' '::' IDENT '>'
```

`Array<Array<Double>>` works because the lexer has no `>>` token (lexer plan §2.5).
Only `Frame::X` is accepted inside `SpatialVector<...>`. The whitepaper's bare
`SpatialVector<Frame>` is notation, not code.

### 3.3 Expressions (lowest to highest precedence)

| Level | Operators | Assoc. | Notes |
|---|---|---|---|
| 1 | `to` ... `step` | none | `a to b step c`; TimeGrid range, whitepaper §2.3. `step` is required |
| 2 | `\|\|` | left | |
| 3 | `&&` | left | |
| 4 | `==` `!=` | left | |
| 5 | `<` `<=` `>` `>=` | left | |
| 6 | `+` `-` | left | |
| 7 | `*` `/` `%` | left | |
| 8 | unary `-` `!` | right | `-5s` is unary minus applied to `5s`, never a negative literal |
| 9 | postfix `.name`, `[i]`, `(args)` | left | |

```
primary     := INT_LIT | DOUBLE_LIT | STRING_LIT
             | DISTANCE_LIT | ANGLE_LIT | DURATION_LIT
             | 'true' | 'false'
             | IDENT
             | scoped_name                          # Frame::ECI, FOV::Circular
             | type '(' [args] ')'                  # Epoch("..."), Array<Double>(100, 0.0), SpatialVector<Frame::ECI>(x: ...)
             | type '{' field (',' field)* '}'      # Satellite { orbit: o }   (block initialiser)
             | '[' [expr (',' expr)*] ']'           # array literal, also Constellation / GroundNetwork literals
             | '(' expr ')'
scoped_name := type '::' IDENT
args        := arg (',' arg)*
arg         := [IDENT ':'] expr                     # positional or named
field       := IDENT ':' expr
```

`call` is `postfix '(' [args] ')'`, so `Keplerian(...)`, `LoadTLE(...)` and `x.dot(y)` are all calls
on an identifier or member. Whether `Keplerian` exists is the semantic phase's problem.

### 3.4 Points that would be easy to get wrong

| Situation | How the grammar resolves it |
|---|---|
| `Epoch start = ...` (declaration) vs `Epoch("...")` (constructor) at the start of a statement | Both begin with `type`. The next token decides: `IDENT` means declaration, `(` or `{` means expression |
| `Foo<Bar>(...)` vs `a < b` | Only type keywords can be followed by `<` as a generic, and type names are keywords. No conflict |
| `x - 5` vs `-5` | Unary minus is an operator; the lexer never folds `-` into a literal |
| `type IDENT '('` is a function definition and `type IDENT '=' / ';'` is a variable | Same prefix, decided by the next token. LALR(1) is enough |
| Dangling `else` | Avoided: all bodies are mandatory blocks (decision 3) |
| `{` as a block vs `{` as a block initialiser | A block initialiser always follows a `type` token; a block follows `)`, `else`, or a statement boundary |
| Assignment as an expression (`if (a = b)`) | Not allowed: assignment is a statement only (decision 4) |
| `to` / `step` vs identifiers named `step` | Both are keywords (lexer plan §2.1), so they cannot be identifiers |

The target is **zero shift/reduce conflicts** (`%expect 0`). If a conflict appears, fix the grammar
rather than adding `%expect N`.

---

## 4. No AST (decision 13)

The parser builds no tree. Its output is accept or reject, plus errors. Type, frame, unit and
name checking is done in the semantic phase by syntax-directed actions and a scoped symbol table,
the same approach as the Tcl-to-C++ transpiler. That phase will add the `%union` for semantic
values and the `%destructor`s. Until then the grammar rules have empty actions.

---

## 5. Required lexer changes

Rows 2 and 4 are needed now. Rows 1 and 3 only matter once the parser reads token values, so they are deferred to the semantic phase (decision 13).

| # | Change | Why |
|---|---|---|
| 1 | `{ID}` must set `vyoma_lval.str_val = strdup(yytext)`. Today it only does `return TOK_IDENT;` | The parser has no other way to get an identifier's name |
| 2 | `parser.y` owns the `%token` list; `lexer.l` includes `vyoma.tab.h` (via `token.h`) instead of the hand-written enum in `token.h`. Keep `VyomaUnit`, `VyomaUnitValue`, `VyomaLVal` and the `vyoma_*` globals in `token.h` | `lexer-plan.md` §5 says bison owns the token list. Token names stay `TOK_*`, so no lexer rule changes |
| 3 | `yylex()` wrapper in `parser.y`: calls the flex lexer, then copies `vyoma_lval` into `yylval` according to the token kind. The flex entry point is renamed with `#define YY_DECL int vyoma_lex()` so the two do not clash; `lexer_adapter.cpp` calls `vyoma_lex()` too | The lexer communicates through `vyoma_lval` and keeps `yytext`/`yyin` |
| 4 | `lexer_adapter.cpp` (`--dump-tokens`) must keep working from the new token header | The lexer tests must still pass; they are our regression suite |

---

## 6. Errors (report `line:col: message`, then recover)

| Error | Example | Message |
|---|---|---|
| Unexpected token | `Distance = 5km;` | `1:10: syntax error, unexpected =` (bison's verbose text; `expecting ...` appears only when at most four tokens are valid) |
| Missing `;` | `Int x = 5` followed by a new statement | `syntax error, unexpected Int` |
| Unclosed `{` / `(` / `[` | | reported at end of file with the position of the opener |
| `5 km` (number then identifier) | `Distance d = 500.0 km;` | caught as a missing `;` / unexpected identifier. The lexer already warns |
| Bad `sweep` header | `sweep (s fleet) over ...` | `syntax error, unexpected identifier` |
| `a to b` without `step` | | `syntax error, unexpected ;` |

**Recovery:** `error` productions at statement level resynchronise on `;` and `}`.
Use `%define parse.error verbose` for the "expecting ..." text. Stop after 50 errors (`MAX_ERRORS` in `parser.y`; checked by `tests/vyoma_parser_tests/fail/vy/34_error_cap_50.vy`).
A lexical error counts too: if the lexer reported any, the driver exits non-zero even when the
parse itself succeeded, and the semantic phase must not run.

At the end print `N syntax error(s)` and exit with status 1 if N > 0.

---

## 7. Files

| File | Contents |
|---|---|
| `src/parser/parser.y` | `%token` list, precedence, grammar, `error` productions, `yyerror` |
| `src/driver/main.cpp` | `--parse` runs `yyparse()`, keep `--dump-tokens` |
| `CMakeLists.txt` / `Makefile` | the bison target already exists and is picked up once `parser.y` exists; `test` runs both suites |
| `tests/parser/pass/vy/*.vy` + `expected/*.expected` | valid programs; the expected stdout is empty |
| `tests/parser/fail/vy/*.vy` + `expected/*.expected` | invalid programs and their expected stderr |
| `tests/run_parser_tests.sh` | same layout and options as `run_lexer_tests.sh`; runs `tests/parser` (17 smoke tests) |
| `tests/vyoma_parser_tests/{pass,fail}/` + `tests/run_vyoma_parser_tests.sh` | the 65 requirement tests (31 pass, 34 fail), one per grammar area and per §6 row |
| `Makefile.tests` | optional `make -f Makefile.tests test-parser`; writes `test_results.txt` (git-ignored) |

---

## 8. Tests

**pass/**, one file per item:

- Every whitepaper code block in §2.1 to §3.5. Replace each `...` placeholder first, because `...` is not a token
  (e.g. `SpatialVector<Frame::ECI>(x: 0.0, y: 0.0, z: 0.0)`). Use `Boolean`, not `Bool` (decision 6).
- One file per grammar area: declarations of every type, arrays and nested arrays, block initialisers, named and positional arguments,
  `Frame::X` / `FOV::X` / `AttitudeLaw::X`, TimeGrid ranges, member and index chains as lvalues, `sweep` with 1, 2 and 3 asset axes, nested `when`.
- Precedence: `a + b * c`, `-x.y`, `!a && b || c`, `a < b == c < d`, `x to y step z`, `1500.0m + 2.5km`.
- Statements: functions (including `Void`, array and `SpatialVector` parameters), `if / else if / else`, `while`, `for` with each part omitted, `break`, `continue`, `return` with and without a value.
- Generics: `Array<Array<Double>>`, `SpatialVector<Frame::ECEF>` as parameter, return and variable types.

**fail/:** one file per row of §6, plus one with several errors to check that recovery reports all of them and then stops
cleanly. Also: a missing `{` after `sweep (...) over (...)`; `if (x) y = 1;` (mandatory braces); `Satellite {}` with a trailing comma;
`x = (y = 3);` (assignment is not an expression).

**Memory:** run the fail tests under `valgrind` or `-fsanitize=address` once. This checks the parser does not leak or crash while recovering from errors.
Result (2026-10-15, ASan + UBSan + LeakSanitizer, all 102 inputs, `--parse` and `--dump-tokens`): no memory errors and no leaks. The lexer owns the latest identifier / string text (`last_str`), valid until the next such token; the semantic phase must copy it.

---

## 9. Decisions

### Confirmed

| # | Question | Answer |
|---|---|---|
| 1 | Statement syntax (the whitepaper defines only `sweep` / `when`) | **C-style subset:** functions, `if/else`, `while`, `for`, `return`, `break`, `continue`, with top-level script-style statements as in whitepaper §3 |
| 2 | `sweep` axes | **One or more asset axes, exactly one time axis.** Types of the axes are checked in the semantic phase |

### Defaults taken (the language guru should confirm; record in the language-evolution log)

| # | Question | Default | Reason |
|---|---|---|---|
| 3 | Bodies of `if` / `while` / `for` / `when` / `sweep` | Always a `{ }` block | Every whitepaper example uses braces; removes the dangling `else` |
| 4 | Is assignment an expression? | No, a statement only | Avoids `if (a = b)`; `for` init and step take an `assign` directly |
| 5 | `when` outside a `sweep` | Parses anywhere; the semantic phase rejects it (whitepaper: "placed inside sweep blocks") | Gives a better error message than a syntax error |
| 6 | `Bool` (whitepaper §2.6, §2.8) vs `Boolean` (§2.1) | `Boolean` only (the lexer already decided this) | One name |
| 7 | Function definitions | `Type name(Type p, ...) { ... }`; no overloading, no nested functions, no default parameters | Smallest thing that works |
| 8 | Argument lists | Positional and named arguments may be mixed in the grammar; the semantic phase checks them | The whitepaper uses both: `TargetTracking(gs)` in §2.8 and `TargetTracking(target: gs_1)` in §2.5 |
| 9 | Trailing commas, empty `;` statement, ternary `?:` | Not allowed | Not in the whitepaper |
| 10 | Output from a sweep (`print`) | No keyword. `print(...)` is an ordinary call resolved as a built-in by the semantic phase | The whitepaper only has comments in the bodies; the parser needs nothing special |
| 11 | `...` in whitepaper snippets | Stays a lexical error | It is placeholder text, not language syntax |
| 12 | Bison skeleton (deviates from the original plan, decided 2026-10-12) | **C skeleton** (`yyparse`, `%union`, `%locations`, `yyerror(const char*)`), with the generated parser compiled as C++ | The lexer already works with the C skeleton (`yylloc`, global `vyoma_lval`). `%language "c++"` would change the `yylex` signature and the location type and force a lexer rewrite, with no gain for this grammar. The earlier "C++ mode" wording came from the whitepaper-phase plan |
| 13 | AST (dropped from the original plan) | **No AST.** The parser validates only; the semantic phase uses grammar actions plus a scoped symbol table, as in the Tcl-to-C++ transpiler | Not needed for the parser deliverable. Kept simple and consistent with what the team has already built. Functions used before definition and semantic errors after a syntax error must be handled in the semantic phase |

### Whitepaper inconsistencies that do not block the parser (for the semantic phase / manual)

- §2.8 uses `Quaternion` (in `v.in_frame(Frame::Body, quaternion)`), which is not in the type list and not a keyword. Calls with any expression argument parse fine. A *declaration* of that type will not.
- §2.4 builds `GroundNetwork net1 = [gs1, gs2, target1];`, but `target1` is declared as `tgt1` in the same section.
- Satellite `drag_coefficient` is written "drag coefficient" in the attribute list and `drag_coefficient` in the code. We use the underscore form.
- The abstract mentions "decoupling the algorithm from the execution schedule", but §2 has no schedule syntax, so the parser has no `Schedule` construct.

---

## 10. Build integration

`CMakeLists.txt` already calls `BISON_TARGET` when `src/parser/parser.y` exists. The CMake `test-frontend` target and `make test` run `run_lexer_tests.sh`, `run_parser_tests.sh` and `run_vyoma_parser_tests.sh`.
`vyoma.tab.cc` / `vyoma.tab.h` go in `build/` (already in `.gitignore`). CMake names them `vyoma.tab.cpp` / `.h`.
The `Makefile` fallback has the same parser rule. Keep both working, because teammates use both.

---

## 11. Schedule

| Date | Language guru | Architect | Tester | Integrators |
|---|---|---|---|---|
| Sat Oct 10 | Confirm §9, write the grammar on paper (§3) | Symbol-table design (semantic phase) | Write pass tests from whitepaper blocks | Lexer PR for §5 (IDENT text, token header) |
| Sun Oct 11 | `parser.y`: types, declarations, expressions | Symbol-table design | Pass and fail tests per grammar area | `--parse` in the driver |
| Mon Oct 12 | `parser.y`: statements, `sweep`, `when`, functions | Symbol-table design | Run tests, report conflicts and bugs | `run_parser_tests.sh`, CMake and Makefile |
| Tue Oct 13 | Error productions and recovery | Leak check (ASan) | Fail tests | Full build from a clean clone |
| Wed Oct 14 | Bug fixes, CHANGELOG, LOC per member | | Final test run | |
| Thu Oct 15 | **Submit:** slides PDF, 2-min design video, 5-min demo video, code on GitHub | | | |

**Before writing a rule:** everyone should be able to explain each grammar rule in `parser.y`
and say which test covers it. The viva may ask for a live change, such as a new statement,
operator or constructor form.
