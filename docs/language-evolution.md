# Vyoma Language Evolution Log

The whitepaper (`Whitepaper.pdf`, submitted ~Oct 1) is the starting point. This log records every
decision that **adds to, narrows, or departs from** it, so the reference manual and the viva answers
stay consistent. Add new entries at the bottom of the relevant table; never rewrite an old entry,
supersede it with a new row.

**Status values:** `confirmed` (agreed by the team), `default` (taken by the implementer, Language Guru
should confirm), `open` (undecided, needs a decision), `superseded` (replaced by a later entry).

---

## 1. Language decisions

| # | Date | Area | Decision | Whitepaper says | Reason | Status | Source |
|---|---|---|---|---|---|---|---|
| L1 | 2026-10 | Statements | C-style subset: functions, `if/else`, `while`, `for`, `return`, `break`, `continue`; top-level script-style statements | Only `sweep` / `when` are defined; §2.1 mentions functions (`Void` return type) without syntax | Needed to write real programs | **superseded by L20** | parser-plan §9.1 |
| L2 | 2026-10 | `sweep` axes | One or more asset axes, exactly one time axis: `sweep (s in A, g in B) over (t in T)` | §2.9 shows two asset axes and one time axis | Generalises the whitepaper form; types checked in semantic phase | confirmed | parser-plan §9.2 |
| L3 | 2026-10 | Bodies | `if` / `while` / `for` / `when` / `sweep` bodies are always `{ }` blocks | All examples use braces | Removes the dangling `else` | default (only `when` / `sweep` bodies remain; see L20) | parser-plan §9.3 |
| L4 | 2026-10 | Assignment | A statement, not an expression (`if (a = b)` is a syntax error) | Not specified | Avoids a common bug; `for` init and step take an `assign` directly | default (still true; the `for` part is gone, see L20) | parser-plan §9.4 |
| L5 | 2026-10 | `when` | Parses anywhere; the semantic phase rejects it outside a `sweep` | §2.9: "placed inside sweep blocks" | Better error message than a syntax error | default | parser-plan §9.5 |
| L6 | 2026-10 | Boolean type name | `Boolean` only; `Bool` is not a keyword | §2.1 and §3.4 use `Boolean`, but §2.6, §2.8 (`Bool is_visible = …`) use `Bool` | One name. **Consequence:** the whitepaper §2.8 line-of-sight snippet does not parse as written | default, **revisit** | parser-plan §9.6 |
| L7 | 2026-10 | Functions | `Type name(Type p, …) { … }`; no overloading, no nested functions, no default parameters | Not specified | Smallest thing that works | **superseded by L20** | parser-plan §9.7 |
| L8 | 2026-10 | Arguments | Positional and named arguments may be mixed in the grammar; the semantic phase checks them | Both forms appear: `TargetTracking(gs)` (§2.8) and `TargetTracking(target: gs_1)` (§2.5) | Follow the whitepaper | default | parser-plan §9.8 |
| L9 | 2026-10 | Excluded syntax | No trailing commas, no empty `;` statement, no ternary `?:` | Not mentioned | Keep the grammar small | default | parser-plan §9.9 |
| L10 | 2026-10 | Output | No `print` keyword. `print(...)` is an ordinary call resolved as a built-in by the semantic phase | Sweep bodies contain only comments | Parser needs nothing special | default | parser-plan §9.10 |
| L11 | 2026-10 | `...` placeholder | Stays a lexical error | Used as placeholder in §2.8, §2.9, §3.1–3.3 | It is documentation text, not syntax. **Consequence:** no whitepaper program parses verbatim; tests substitute real values | default | parser-plan §9.11 |
| L12 | 2026-10 | `step` | **Resolved:** `arg_name := IDENT \| 'step'` in `parser.y`; the original note follows. Currently a keyword, so `propagate(start: t0, duration: 1.0days, step: 10.0s)` (§2.8) does not parse | §2.3 uses `step` in `a to b step c`; §2.8 uses `step:` as an argument name | Either allow `arg_name := IDENT \| 'step'` or rename the argument | confirmed (implemented 2026-10-15) | handoff item 3; parser-plan §3.4 |
| L13 | 2026-10 | Unit literals | A number immediately followed by letters is one token; unknown suffix is a lexical error; `-` is never folded into a literal (`-5s` is unary minus on `5s`) | §2.3 lists `km m deg rad s min hours days` | Lets the lexer classify units; keeps `a-5` unambiguous | confirmed | lexer-plan |
| L14 | 2026-10 | Type names | Type names are keywords, so `Array<Double> x` is distinguishable from `a < b`; built-ins and constructors (`Keplerian`, `LoadTLE`, …) and enum members (`ECI`, …) are ordinary identifiers | §2 lists the type names | Parser needs no symbol table | confirmed |
| L15 | 2026-10 | Numeric range | `1e999` (overflow to `inf`) should be a lexical error via `errno == ERANGE`; underflow (`1e-999` becoming `0`) undecided | Not specified | Silent `inf` is a bug magnet | overflow implemented (lexer rejects `inf`), underflow to `0` accepted silently | handoff items 1–2 |
| L16 | 2026-10-14 | Assignment targets | The parser accepts any postfix expression on the left of `=`, `+=`, `-=`, `*=`, `/=`, so `5 = 3;` and `f() = 3;` parse. The semantic phase must reject any target that is not an identifier followed by `.member` and `[index]` accesses | Not specified | A separate `lvalue` rule conflicts with `postfix_expr` in LALR(1), and `%expect 0` forbids conflicts | default | parser testing |
| L17 | 2026-10-14 | Argument names | `step` is allowed as a named-argument name (`arg_name := IDENT \| 'step'`), so `propagate(start: t0, duration: 1.0days, step: 10.0s)` parses. Supersedes L12 | §2.8 uses `step:` as an argument name | Follows the whitepaper | confirmed | parser.y `arg_name` |
| L18 | 2026-10-14 | Type syntax | `Array` and `SpatialVector` are types only with their arguments: `Array<T>` and `SpatialVector<Frame::X>`. A bare `Array x;` is a syntax error | §2.2 and §2.5 always write the arguments | Matches the whitepaper; the bare forms were never used | default | parser testing |
| L19 | 2026-10-14 | `Quaternion` | Not a type. The `in_frame(Frame::Body, quaternion)` overload is not supported; Body-frame conversion uses `in_frame(Frame::Body, attitude_law, epoch)` only | §2.8 mentions it without defining it | No constructor or attributes exist, so it cannot be used | default | W1 |
| L20 | 2026-10-18 (confirmed 2026-10-24) | Statements | **No `if`/`else`/`while`/`for`/`break`/`continue`/`return` and no function definitions.** The program is a list of top-level statements: declarations, assignments, expression statements (built-in calls such as `print`), blocks, `sweep` and `when`. `sweep` is the only loop and `when` the only conditional | Defines neither control flow nor function syntax (only `sweep`/`when`; §2.1 mentions a `Void` return type) | Praneeth: "we dont need if else while for anywhere"; function definitions were "tough to do and out of scope for now, lets see if we can add it later". Supersedes L1 and L7. The lexer no longer has those keywords; `Void` is still a keyword | confirmed (Praneeth in chat 2026-10-18; applied on `comp-front-end` 2026-10-24, `b4a3666`, after `653d840` had restored the constructs) | commits `56f0097`, `c190716`, `b4a3666` |
| L21 | 2026-10-18 | `sweep` forms | `sweep (s in A) { }` (one or more asset axes, linear loop), `sweep over (t in T) { }` (time only) and `sweep (s in A, g in B) over (t in T) { }`. Extends L2 | §2.9 shows only the two-asset-axes-plus-time form | Praneeth: "sweep now supports linear 1d loop as well". Note: the grammar also accepts `sweep (a in A, b in B) { }` without a time axis; the semantic phase decides whether to allow it (S-S1) | confirmed | `c190716` |
| L22 | 2026-10-18 | Compound assignment | `x += e` (also `-=`, `*=`, `/=`) is rewritten by the parser to `x = x + e` in the tree | Not specified | Keeps one assignment node; the operator is not visible later (reduction detection looks for the `x = x + e` shape) | default | `parser.y` |
| L23 | 2026-10-26 | Sweep reduction rule (D6) | Inside a `sweep`, `x += e;` / `x *= e;` on an outer scalar `Int`/`Double` is the only legal write to outer state; `print` marks the sweep ordered, and a sweep with no `print` is `parallel-safe` | Not specified | Gives sweeps a result without ordered output and makes parallel lowering legal (`semantic-plan.md` S-S4, O1h; `optimization-plan.md` O8) | confirmed (D6 sign-off recorded 2026-10-26) | `sema.hpp`, `ast.hpp` |

## 2. Whitepaper inconsistencies (do not block the parser)

| # | Where | Issue | Handling |
|---|---|---|---|
| W1 | §2.8 | `Quaternion` appears in `v.in_frame(Frame::Body, quaternion)` but is not a type | Any expression parses as an argument; a *declaration* of type `Quaternion` will not. Decide in the semantic phase whether to add the type |
| W2 | §2.4 | `GroundNetwork net1 = [gs1, gs2, target1];` but the target is declared `tgt1` | Typo in the whitepaper; tests use `tgt1` |
| W3 | §2.4 | Attribute list says "drag coefficient", code says `drag_coefficient` | Underscore form (also `primary_sensor`, `min_elevation`, `range_limit`, `half_angle`) |
| W4 | Abstract | Mentions "decoupling the algorithm from the execution schedule" but §2 has no schedule syntax | No `Schedule` construct in the parser |
| W5 | §2.5 | `SpatialVector<Frame>` is written as a type, but code always uses `SpatialVector<Frame::X>` | Only `Frame::X` is accepted inside `SpatialVector<…>` |
| W6 | §2.6 vs §2.1 | `Bool` vs `Boolean` | See L6 |

## 3. Implementation decisions (not visible to Vyoma programs)

These do not change the language, but a viva question may ask why.

| # | Date | Decision | Alternatives rejected | Reason | Source |
|---|---|---|---|---|---|
| I1 | 2026-10 | Front end is flex + bison, building an AST (**superseded by I7**) | ANTLR | Team knows flex/bison; MLIR is the new thing to learn |
| I2 | 2026-10-12 | **Bison C skeleton** (`yyparse`, classic `%union`, `%locations`, `yyerror(const char*)`), with the generated parser compiled as C++. (The AST part is superseded by I7.) Supersedes the earlier "C++ mode (`%language "c++"`)" wording | `%language "c++"` with `variant` or classic `%union` | The lexer already works with the C skeleton (global `yylloc`, global `vyoma_lval`). The C++ skeleton changes the `yylex` signature and the location type, forcing a lexer rewrite for no benefit in this grammar | parser-plan §9.12 |
| I3 | 2026-10-12 | Flex entry point renamed with `#define YY_DECL int vyoma_lex()`; `yylex()` in `parser.y` is a wrapper that calls it and fills `yylval` from `vyoma_lval` | `%option prefix` (would also rename `yytext` / `yyin`) | Smallest change; `--dump-tokens` keeps working | parser-plan §5.3 |
| I4 | 2026-10 | Token list owned by `parser.y` (`TOK_*`); `token.h` includes the generated `vyoma.tab.h` and keeps `VyomaUnit`, `VyomaLVal` and the `vyoma_*` globals | Hand-written enum in `token.h` | One source of truth | parser-plan §5.2 |
| I5 | 2026-10 | Backend is MLIR with a small custom `vyoma` dialect, lowering through the standard dialects to LLVM IR and a small C runtime | C++ transpiler | Domain passes (hoisting, loop order, strength reduction) are natural at the dialect level |
| I6 | 2026-10 | Propagation is Kepler + J2; SGP4/TLE, drag, attitude/Body frame, rectangular FOV, GPU are future work (**superseded by I12**) | Full SGP4 | Scope for the semester |
| I7 | 2026-10-12 | **No AST (superseded by I10).** The parser only validates; `yylex` is flex's own entry point (no `vyoma_lex` wrapper, no `%union` yet). The semantic phase adds `%union`, `%destructor` and a scoped symbol table, driven by grammar actions | Building an AST (I1) | Same approach as the Tcl-to-C++ transpiler; not needed for the Oct 15 deliverable | parser-plan §9.13 |
| I8 | 2026-10-15 | Error recovery: `error` productions on `;` and on the closing `)` / `}` of `if`, `while`, `when`, `sweep`, function headers and blocks; at most 50 syntax errors, then `YYABORT`. Final line `N syntax error(s)` printed by the driver | Stopping at the first error | Reports several independent mistakes per run | parser-plan §6 |
| I9 | 2026-10-15 | Assignment target is any `postfix_expr` (`lvalue : postfix_expr`); the semantic phase rejects `f() = 3` | A separate `lvalue` grammar, which gives a reduce/reduce conflict with `expr` on `.` and `[` | Zero conflicts (`%expect 0`) | parser.y |
| I7b | 2026-10-14 | (the `if`, `while` and function-header parts were removed with L20) Error recovery: `error` productions on the `( ... )` header of `if`, `while`, `sweep`, `when` and function definitions, besides the statement-level `error ;` and block-level `error }`. The parser stops after `MAX_ERRORS` syntax errors; lexical errors are not counted | Statement-level recovery only | With only `error ;`, a broken header skipped the `{`, so the body's `}` closed the enclosing block and caused a spurious error that hid the next real one | parser testing |
| I10 | 2026-10-17 | **AST again:** the parser builds an AST (`src/parser/ast.hpp`, raw-pointer node classes), semantic analysis and optimization 1 work on it, MLIR generation walks it. Supersedes I7 | No AST (I7) | Several independent passes, short-circuit and annotations, MLIR generation as a tree walk; plan in `semantic-plan.md` Part 1 | first parser commit `c190716` (does not build yet; see `semantic-plan.md` §0) |
| I12 | 2026-11-03 | Propagation is two-body Kepler, as in the whitepaper's example (supersedes I6); the `orbit_prep` op summary in `Vyoma.td` also names J2 secular rates, but no J2 kernel is implemented or planned | I6 (Kepler + J2) | Matches the whitepaper's example; code and docs kept in line |
| I11 | 2026-10-18 | The nullptr-for-error convention: recovery productions yield `nullptr` statements; the tree must not be used when any syntax error was reported | Freeing/cleaning the partial tree | Cheap; the driver exits before semantic analysis | `parser.y` |

## 4. How to add an entry

1. Pick the next number in the right table (`L`, `W`, `I`).
2. Fill every column. Quote the whitepaper section when you depart from it.
3. If it supersedes an earlier row, set that row's status to `superseded by <id>`.
4. Update the reference manual section the decision affects (`docs/`, due with the final submission).
