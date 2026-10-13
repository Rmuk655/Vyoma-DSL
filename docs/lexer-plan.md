# Vyoma Lexer Plan

**Deadline:** Wed, Oct 7 (working lexer + demo)
**Tool:** flex (output used by a bison parser (C skeleton, compiled as C++) in the next phase)
**Source of truth:** the whitepaper (`Whitepaper.pdf`), plus the decisions in §7 below

---

## 1. Goal

Turn a `.vy` source file into a stream of tokens. Each token carries:

| Field | Example |
|---|---|
| kind | `DISTANCE_LIT` |
| lexeme | `500.0km` |
| line, column | `3:17` |
| value | Int, Double, String, or (Double, Unit) |

The lexer reports lexical errors with `line:col` and keeps going after each one.
`--dump-tokens` prints the token stream; this is what we show in the Oct 7 demo.

---

## 2. Token categories

### 2.1 Control keywords

```
sweep  over  when  in  to  step
if  else  while  for  return  break  continue
true  false
```

`sweep`, `over`, `when`, `in`, `to` and `step` come from the whitepaper
(§2.3 TimeGrid, §2.9 sweep/when). The C-style statements are needed for the
parser even though the whitepaper doesn't spell them out (see §7).

### 2.2 Type keywords

Type names are **keywords, not identifiers**. Users can't define new types, so the
list is fixed. This lets the parser tell `Array<Double> x` (a declaration) apart from
`a < b` (a comparison) by looking at a single token.

```
Int  Double  Boolean  String  Void  Array
Distance  Angle  Duration  Epoch  TimeGrid
SpatialVector  Frame  Orbit  FOV  Sensor  AttitudeLaw
Satellite  GroundStation  Target  Constellation  GroundNetwork
```

### 2.3 Identifiers (NOT keywords)

Regex: `[A-Za-z][A-Za-z0-9_]*` (case-sensitive). Keywords are matched first.

These stay **identifiers**, and the semantic phase resolves them from a pre-filled
symbol table. Adding a new built-in then never touches the lexer or the parser.

- Constructors and factories: `Keplerian`, `CartesianState`, `LoadTLE`, `WalkerDelta`, `LoadGroundStations`
- Enum members after `::`: `ECI`, `ECEF`, `ENU`, `Body`, `Circular`, `Rectangular`, `NadirPointing`, `SunPointing`, `TargetTracking`, `None`
- Field and method names: `orbit`, `latitude`, `min_elevation`, `in_frame`, `elevation`, `dot`, ...

### 2.4 Literals

| Token | Pattern / rule | Examples |
|---|---|---|
| `INT_LIT` | `[0-9]+`; error if > `long long` max | `24`, `100` |
| `DOUBLE_LIT` | `[0-9]+\.[0-9]+([eE][+-]?[0-9]+)?` | `0.001`, `149597870700.0`, `1.5e3` |
| `STRING_LIT` | `"..."` with escapes `\" \\ \n \t`; no newline inside | `"2026-04-01T00:00:00Z"`, `"active_fleet.tle"` |
| `DISTANCE_LIT` | number + `m` / `km` | `500.0km`, `45.0m` |
| `ANGLE_LIT` | number + `deg` / `rad` | `98.2deg`, `1.57rad` |
| `DURATION_LIT` | number + `s` / `min` / `hours` / `days` | `5s`, `60s`, `2.0days` |
| `true` / `false` | keywords | |

ISO epoch strings are ordinary `STRING_LIT`s. Checking the date format is the semantic phase's job.

### 2.5 Operators and punctuation

```
+   -   *   /   %   =
==  !=  <   <=  >   >=
&&  ||  !
.   ::  :   ,   ;
(   )   {   }   [   ]
```

There is **no `>>` token** (we have no shift operators), so `Array<Array<Double>>`
lexes as two `>` tokens with no special handling.

### 2.6 Skipped input

- Whitespace and newlines (update the line and column counters)
- `// line comments`
- `/* block comments */` (not nested; an unterminated one is an error)

---

## 3. Unit literals: the one tricky rule

**Approach:** one flex rule matches a number immediately followed by letters, then
the action looks up the suffix in a table.

```
{NUMBER}[A-Za-z_][A-Za-z0-9_]*    → split into number + suffix, look up suffix
```

```
suffix table:   m, km          → Distance
                deg, rad       → Angle
                s, min, hours, days → Duration
anything else  → error "unknown unit 'kg'"
```

**Why a lookup table instead of one regex per unit:**

- `5min` can't be mis-lexed as `5m` + `in`, because the whole suffix is matched before the lookup.
- `120.0kg` and `5kmx` give a clear "unknown unit" error.
- **Adding a unit is a one-line table change**, which is useful if we're asked to add one live in the viva.

**Implementation hint:** `strtod(yytext, &end)` parses the numeric prefix, and `end` points at the suffix.
Store the token as `(value, unit)` as written (e.g. `(500.0, km)`). Conversion to SI
happens later, so error messages can still show what the user wrote.

**Edge cases (each needs a test):**

| Input | Expected tokens |
|---|---|
| `-122.41deg` | `-` then `ANGLE_LIT(122.41, deg)`. **Never fold `-` into a literal**, or `x-5` breaks |
| `5s` | `DURATION_LIT(5, s)`: an integer with a unit is allowed |
| `5min` | `DURATION_LIT(5, min)`, not `5m` + `in` |
| `1.5e3km` | `DISTANCE_LIT(1500, km)` |
| `1em` | error: unknown unit `em` |
| `500.0 km` | `DOUBLE_LIT` then `IDENT(km)`. The parser rejects it; the lexer may warn |
| `s`, `min` alone | identifiers (a unit is only recognised when attached to a number) |

---

## 4. Errors (report `line:col: message`, then continue)

| Error | Example |
|---|---|
| Unknown character | `@`, `#`, `$` |
| Unterminated string | `"abc` followed by a newline or end of file |
| Unterminated block comment | `/* ...` followed by end of file |
| Unknown unit suffix | `120.0kg` |
| Integer out of range | `99999999999999999999` |
| Bad escape in string | `"\q"` |

At the end: print `N lexical error(s)` and exit with a non-zero status if N > 0.

---

## 5. Files

| File | Contents |
|---|---|
| `src/lexer/lexer.l` | flex rules |
| `src/parser/parser.y` | **only `%token` declarations for now**. Bison generates the token enum header from these, and the lexer includes it. The full grammar comes in the parser phase, so this avoids redoing the token list next week |
| `include/vyoma/lexer/Token.h` | Token struct and `Unit` enum (if not covered by the bison semantic types) |
| `src/driver/main.cpp` | `vyoma --dump-tokens file.vy` |
| `CMakeLists.txt` | flex + bison targets (see §8) |
| `tests/lexer/pass/*.vy` + `*.expected` | valid inputs and their expected token dumps |
| `tests/lexer/fail/*.vy` + `*.expected` | invalid inputs and their expected error messages |
| `tests/run_lexer_tests.sh` | runs every test and diffs against the expected output |

### `--dump-tokens` format (fixed, so tests can diff it)

```
1:1    KW_DISTANCE    Distance
1:10   IDENT          alt
1:14   ASSIGN         =
1:16   DISTANCE_LIT   500.0km    (500.0, km)
1:23   SEMI           ;
```

---

## 6. Tests

**pass/** (one file per item):

- Every code block in the whitepaper (§2.2–§3.5). Replace each `...` placeholder with real code first, because `...` is not a token.
- One file per token category (keywords, types, literals, operators)
- All the unit edge cases from §3
- `Array<Array<Double>>`, `Frame::ECI`, `fleet2[0].mass`, `Epoch("...")`
- Strings: empty, escaped quotes, ISO dates
- Comments: line, block, a block comment spanning lines (check that line numbers stay correct afterwards)

**fail/:** one file per error in §4, plus a file with several errors to check
that the lexer recovers and reports all of them.

---

## 7. Decisions to confirm (language guru)

| # | Question | Proposed answer |
|---|---|---|
| 1 | Source file extension | `.vy` |
| 2 | `Bool` vs `Boolean` (the whitepaper uses both) | `Boolean` only |
| 3 | Include `if/else/while/for/return/break/continue` now? | Yes. Keywords are cheap, and the parser needs them |
| 4 | Compound assignment `+= -= *= /=` | Yes, useful for counters inside `sweep` |
| 5 | Leading `_` in identifiers | Not allowed (the whitepaper says identifiers start with a letter) |
| 6 | `.5` / `5.` as doubles | Not allowed |
| 7 | Nested block comments | No |
| 8 | Keep `None` as an identifier (`Sensor::None`) | Yes |

Record the final answers in the language-evolution log.

---

## 8. Build integration

CMake's built-in `FindFLEX` / `FindBISON`:
`flex_target(...)`, `bison_target(...)`, `add_flex_bison_dependency(...)`.
Generated files (`lexer.yy.cc`, `vyoma.tab.cc/.h`) go in `build/`, never in `src/`.
Add `build/` to `.gitignore`. Delete the empty `Makefile`; MLIR requires CMake.

---

## 9. Schedule

| Date | Lexer writers | Tester | Integrators |
|---|---|---|---|
| Fri Oct 2 | Confirm §7, write the `%token` list in `parser.y` | Write pass/fail test programs | CMake + flex/bison build of an empty lexer |
| Sat Oct 3 | Keywords, identifiers, operators, comments, line/col tracking | Expected outputs | Driver `--dump-tokens` |
| Sun Oct 4 | Literals and the unit-suffix rule | Run tests, report bugs | Test runner script |
| Mon Oct 5 | Error handling and recovery | Fail tests | Full build from a clean clone |
| Tue Oct 6 | Bug fixes, CHANGELOG, LOC per member | Final test run | |
| Wed Oct 7 | **Submit:** slides PDF, 2-min design video, 5-min demo video, code on GitHub | | |

**Before writing a rule:** everyone should be able to explain each rule in `lexer.l`
and say which test covers it. The viva may ask for a live change, such as a new unit,
keyword or operator.
