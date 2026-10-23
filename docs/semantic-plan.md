# Vyoma Semantic Analysis Plan (AST-based)

**Deadline:** Tue Oct 27 (working semantic checker + demo). Code generation is due Tue Nov 3.
**Weight:** 30% of the grade, the largest single phase, and the main source of "USP" marks.
**Team:** 3 implementers (Core, Expressions, Domain) + 1 tester (Testing) for this phase. The other three members start the MLIR backend in parallel (`full-plan.md`).
**Revision (2026-10-17):** this plan supersedes the earlier "no AST, check inside grammar actions" design (decision I7). The parser will build an **AST**, and semantic analysis, AST optimization (optimization 1), MLIR generation and everything after it work on that tree. Reasons are in §1.
**Source of truth:** `Whitepaper.pdf` for semantics (§2.1 to §2.9), `docs/language-evolution.md` for decisions, `docs/parser-plan.md` for the grammar.

---

## 0. Current-state check (done before planning)

| Finding | Evidence | Consequence |
|---|---|---|
| The parser builds the planned AST | `parser.y` has typed AST-building actions and `--dump-ast` has 35 golden fixtures | Part 1 AST construction is complete for the current frontend; ownership and later semantic work remain |
| Lexer already exposes values | `vyoma_lval` (`int_val`, `double_val`, `str_val`, `unit_val`) and `yylloc` (`first_line`, `first_column`) are set per token | Positions and literal values are available for node constructors |
| Identifier/string text is lexer-owned | `str_val` points to `last_str`, freed on the next IDENT/STRING token (known issue K1) | Bison reads one lookahead token before an action runs, so the **lexer must hand each IDENT/STRING to the parser as its own copy** (`yylval.str = strdup(...)`), and the parser takes ownership |
| Core `--dump-ast` flag is implemented | `tests/run_ast_tests.sh` compares 35 deterministic AST goldens | `--dump-ast` is the AST golden-test mechanism; `--dump-typed-ast` exposes available semantic annotations |
| 102 tests must stay green | `make test`: 20 lexer, 17 parser smoke, 65 parser requirement | AST construction must not change any accept/reject decision. Many of these tests use undeclared names on purpose (for example `sweep (item in items)`), so **semantic analysis must not run in `--parse` mode** |
| Grammar is conflict-free | `%expect 0` | Building the AST needs no grammar changes except two small ones noted in §2.2 |

---

## 1. Why an AST (and what it changes)

The old no-AST design checked meaning inside grammar actions. With a tree:

* **No mid-rule action hacks** (scope markers, empty nonterminals, `%expect 0` risks).
* **Functions can be used before they are defined** (pass 1 collects signatures; removes decision D3).
* **Short-circuit `&&`/`||`, `while` conditions and `for` steps are emitted correctly** (the old plan had to accept eager evaluation).
* **Several independent passes** can run and be tested separately: parse, check, optimize, generate.
* **Optimization 1** (AST-level) becomes possible: constant folding, constant propagation, dead-code elimination, analysis annotations for the backend.
* **MLIR generation is a plain tree walk** (the pattern of the MLIR Toy tutorial's `MLIRGen`), which the team is already going to study.
* Semantic errors can be reported in a stable order, without cascades from half-parsed constructs, and are never mixed with syntax errors: **if the lexer or parser reported any error, no tree is checked.**

Cost: about two days of extra work before the checker can start (Part 1). The schedule in §6 accounts for it.

---

## 2. Part 1: the AST (Oct 17 to 19, before any checking)

### 2.1 Node set

C++ node classes, one file `include/vyoma/ast/ast.h` (+ `ast.cpp`). Every node has a `kind` tag and a `Loc {line, col}`.

| Group | Nodes |
|---|---|
| Program | `Program { items }` |
| Items | `FuncDef { ret: TypeRef, name, params: [Param], body: Block }`, `Param { type, name }` |
| Statements | `Block`, `VarDecl { type, name, init? }`, `Assign { target: Expr, op, value }`, `ExprStmt`, `If { cond, then, else? }` (an `else if` is an `If` inside the else), `While`, `For { init?, cond?, step?, body }`, `Return { value? }`, `Break`, `Continue`, `Sweep { assets: [Axis], time: Axis, body }`, `When { cond, body }`, `Axis { var, source: Expr }` |
| Expressions | `IntLit`, `DoubleLit`, `StringLit`, `BoolLit`, `UnitLit { value, unit }`, `Ident`, `Unary { op, e }`, `Binary { op, l, r }`, `Range { from, to, step }` (`a to b step c`), `Member { obj, name }`, `Index { obj, idx }`, `Call { callee, args: [Arg] }`, `Construct { type, args }` (`Epoch("...")`, `Array<Double>(100, 0.0)`), `BlockInit { type, fields: [Field] }`, `ArrayLit { elems }`, `Scoped { type, member }` (`Frame::ECI`), `Arg { name?, value }`, `Field { name, value }` |
| Syntactic types | `TypeRef { kind, elem?, frame? }` (the `type` nonterminal: `Array<T>`, `SpatialVector<Frame::X>`, and every keyword type) |

Both `ExprStmt` and `Assign` exist because assignment is a statement (L4). `lvalue : postfix_expr` (I9) means `Assign.target` is any expression node; legality is checked later (S-A1).

Every `Expr` also has **annotation slots** that later phases fill (so the tree is the single data structure from parser to MLIR generation):

```cpp
struct Expr : Node {
    Type*     type   = nullptr;   // set by semantic pass 2
    Symbol*   sym    = nullptr;   // resolved variable/function/builtin (Ident, Call callee)
    ConstVal* cv     = nullptr;   // folded compile-time value, base units (m, rad, s)
    uint32_t  flags  = 0;         // PURE, READONLY_PATH, ...
    uint32_t  deps   = 0;         // sweep-axis dependency bitset (set in §5)
};
```

### 2.2 Building it in bison

* `%union { Node* node; NodeList* list; TypeRef* type; char* str; long long ival; double dval; VyomaUnitValue uval; int op; }` with a typed `%type` for every nonterminal. This is the classic C skeleton the project already uses (I2).
* **Memory:** all nodes are allocated from one arena (`Arena` owned by the `Program`, freed at exit). Error recovery therefore never needs a `%destructor` per node type; discarded subtrees are freed with the arena. Only `char*` token text needs `%destructor { free($$); } <str>`.
* **Strings in nodes** are `std::string` copies; the `char*` from the lexer is freed immediately after the copy (`take_str($1)`).
* Action style: one line, `$$ = mk<Binary>(@2, OP_ADD, $1, $3);`. `mk<T>` allocates in the arena and sets `Loc` from the `@n` location.
* Two small grammar adjustments (both keep `%expect 0`; verify with `bison -Wall`):
  1. `arg_name : TOK_KW_STEP` must produce the string `"step"` (the lexer gives no text for keywords).
  2. `stmt : error TOK_SEMI` and the other recovery productions yield `nullptr`; list builders skip `nullptr`. The tree is not used when any error was reported.
* `main.cpp` keeps `--parse` (build the tree, discard it), adds `--dump-ast` (print it), and `--check` for semantic analysis (Part 2).

### 2.3 AST printer (`--dump-ast`)

A deterministic, indented S-expression, one node per line, so it works as a golden-test format and as a demo item:

```
Program
  VarDecl Distance alt 3:1
    UnitLit 500.0 km
  Sweep
    Axis s
      Ident fleet
    ...
```

Rules: node name, then the attributes that identify it, then children indented by two spaces; no addresses, no types (types appear only after `--check`, printed as `: Distance` suffix by `--dump-typed-ast`).

### 2.4 Ownership and the 3-day plan

| Owner | Grammar region | Nodes |
|---|---|---|
| **Core** | `program`, `item`, `func_def`, params, `stmt`, `var_decl`, `block`, `assign`, `if/while/for`, `return`, `break/continue` | Program, FuncDef, Param, statements except sweep/when |
| **Expressions** | `expr` and its levels, `unary_expr`, `postfix_expr` (member/index/call), `primary_expr` literals and `( expr )`, `type` rule (TypeRef) | all expression nodes except those owned by Domain |
| **Domain** | `sweep_stmt`, `axis`, `when_stmt`, `primary_expr` forms `type ( args )`, `type { fields }`, `[ ... ]`, `scoped_name`, `args`, `arg`, `field` | Sweep, When, Axis, Construct, BlockInit, ArrayLit, Scoped, Arg, Field |
| **Testing** | `--dump-ast` golden tests: one per grammar rule family, at least 35, including every whitepaper program from `tests/vyoma_parser_tests/pass`. Also checks that all 102 existing tests still pass and ASan/LSan is clean | |

Sequence: Core defines `ast.h` and `Arena` **today** (Sat Oct 17), Core/Expressions/Domain review it in a call, freeze Sun Oct 18 morning. Core lands the lexer `strdup` change and the `%union` skeleton Sunday; Expressions and Domain then fill their regions in parallel (separate sections of `parser.y` marked with comments, rebased often). **Done when:** Mon Oct 19 night, 102/102 tests pass and `--dump-ast` golden tests pass. Fallback: Tue morning, then semantic starts on whatever subtree is finished (Core and Expressions can begin the symbol table and type system on Sunday since they do not need the tree).

---

## 3. Part 2: semantic analysis (Oct 20 to 27)

### 3.1 Passes

Run in this order by `semantic_check(Program*)`, only when there were no lexical or syntax errors and `--check` (the new default for plain `vyoma file.vy`) is active:

| Pass | What it does | Owner |
|---|---|---|
| **P1 declare** | Collect all function signatures into the global scope (so uses before definitions work) and check duplicate functions, built-in shadowing (S-N4, S-N5) | Core |
| **P2 resolve and type** | Walk every function and the top-level statements with a scope stack. Resolve identifiers, compute `Expr::type`, fold constants into `Expr::cv`, check operators, calls, members, constructors, initialisers, sweeps. Most rules in §4 live here | Core (statements), B (expressions), C (domain nodes) |
| **P3 flow** | Return on all paths (S-T3), `break/continue` placement (S-T4), `when` placement (S-S5), sweep rules (S-S3, S-S4, S-S6), assignment target legality (S-A1/A2) | Core, Domain |
| **P4 annotate** (§5) | Mark `PURE`, compute `deps` per expression in sweeps, mark variables `mutated`, mark function purity | Domain |

`P2` is one recursive function `Type* check_expr(Expr*)` with a `switch (kind)` that delegates to a **family function** in the owner's own file (`check_binary` in B's file, `check_call` and `check_blockinit` in C's, `check_vardecl` in A's). This keeps three people out of each other's way without grammar-file contention.

### 3.2 Order of work and independence

* Core and Expressions can start the type system and symbol table on **Sunday Oct 18**, before the tree is finished (they only need `Type`, `Symbol`, `Scope`, `Diag`, which do not reference nodes).
* From Tuesday Oct 20 everyone checks real trees. Until their grammar region is done, anyone can build trees for their tests by hand in C++ unit tests (`tests/semantic_unit/`), or by waiting for the partner region.

---

## 4. What the checker must enforce

Rule IDs (`S-…`) are the unit of work: each is owned by one person (§7), covered by at least one failing and one passing test (§8), and listed in `docs/semantic-errors.md` (written first, §9).

### 4.1 Names and scopes (owner Core)

| ID | Rule |
|---|---|
| S-N1 | Every identifier used must be declared (variable, parameter, function, sweep axis variable, built-in). |
| S-N2 | No redeclaration in the same scope. Shadowing an outer-scope variable is **allowed** (default, record in the evolution log). |
| S-N3 | Scopes: global, function (parameters + body), every `{ }` block, `for` header (init variable lives in the loop), `sweep` (axis variables live in the body only). |
| S-N4 | Functions: no overloading, no nesting (L7). **Functions may be called before their definition** (P1 collects signatures); recursion allowed. A function body can read and write **global variables declared textually above the function**; later globals are not visible to it. |
| S-N5 | Core user declaration cannot shadow a built-in function or constructor (`Keplerian`, `print`, ...). |
| S-N6 | Use of a variable before its declaration in the same scope is an error. A declaration without an initialiser is allowed (no uninitialised-use analysis required). |

### 4.2 Types (owners Core and Expressions)

Types: `Int Double Boolean String Void`, `Distance Angle Duration Epoch TimeGrid`, `Array<T>`, `SpatialVector<Frame::X>`, `Frame Orbit FOV Sensor AttitudeLaw Satellite GroundStation Target Constellation GroundNetwork`, plus internal-only `Error` (absorbs cascades) and `GroundAsset` (§10 D5). Method and function names are not values: `Call.callee` is resolved directly (an `Ident` naming a function/builtin, or a `Member` naming a method), and a method name used without being called is an error.

| ID | Rule | Owner |
|---|---|---|
| S-T1 | Declaration and assignment: `T x = e;` requires `type(e)` assignable to `T`. Only implicit conversion: `Int` to `Double` (default, §10 D4). `Array<Double>` does not accept `Array<Int>`. | Core |
| S-T2 | `if`, `while`, `for` condition, `when` condition, and operands of `&&`, `||`, `!` must be `Boolean`. No truthiness for numbers. | Core |
| S-T3 | Function calls: argument count, types, return type; `return e;` matches the declared type; `return;` only in `Void`; a non-`Void` function must return on every path (last statement is `return`, or an `if/else` whose branches both return). | Core |
| S-T4 | `break` / `continue` only inside `while` / `for` (a `sweep` body is not a loop for this purpose). | Core |
| S-T5 | `Void` values cannot be used in expressions, variables or arguments. | Core |
| S-T6 | Arithmetic table (§6.1). `%` is `Int` only. `+ - * /` on `Boolean`, `String`, assets are errors. | Expressions |
| S-T7 | Comparison: `== !=` need the same type (numbers, `Boolean`, `String`, `Epoch`, equal dimensional types); `< <= > >=` need an ordered type (`Int Double Distance Angle Duration Epoch`). | Expressions |
| S-T8 | Index `a[i]`: `a` is `Array<T>`, `Constellation` (gives `Satellite`) or `GroundNetwork` (gives `GroundAsset`); `i` is `Int`. Constant index out of range on a literal of known size: error. | Expressions |
| S-T9 | Array literal `[a, b, c]`: elements share one type (Int/Double mix promotes to `Double`). `[]` needs a target type from the declaration or argument; otherwise an error. A literal of `Satellite`s is accepted where a `Constellation` is expected; of `GroundStation`/`Target` where a `GroundNetwork` is expected. | Expressions |
| S-T10 | `Array<T>(n, fill)`: `n` is `Int`, `fill` is assignable to `T`. | Domain |

### 4.3 Physical quantities (owner Expressions)

Values carry a normalised unit: `Distance` in metres, `Angle` in radians, `Duration` in seconds (whitepaper §2.3).

| ID | Rule |
|---|---|
| S-U1 | `500.0km` is `Distance`, `10deg` is `Angle`, `5s` is `Duration`. A plain `Int`/`Double` is **not** a `Distance` (`Distance d = 5;` is an error). |
| S-U2 | `Distance ± Distance`, `Angle ± Angle`, `Duration ± Duration` give the same type. Mixing dimensions is an error. `km + m` is fine. |
| S-U3 | Scaling: `Quantity * Int/Double`, `Int/Double * Quantity`, `Quantity / Int/Double` give the quantity. `Quantity / Quantity` (same dimension) gives `Double`. `Quantity * Quantity` is an error. |
| S-U4 | Time: `Epoch - Epoch` is `Duration`; `Epoch ± Duration` is `Epoch`; **`Epoch + Epoch` is an error** (whitepaper §2.3, §2.7; mandatory failing viva test); `Duration ± Duration` is `Duration`; `Duration * Double` is `Duration`; `Duration + Epoch` is allowed. |
| S-U5 | `a to b step c`: `a`, `b` are `Epoch`, `c` is `Duration`, result `TimeGrid`. A constant `c` must be greater than 0; constant `a`, `b` need `a < b`. |
| S-U6 | Unary minus on `Int Double Distance Angle Duration`; `!` on `Boolean`. `-` on `Epoch` is an error. |
| S-U7 | Constant folding (`1500.0m + 2.5km`, `-5s`) is stored in `Expr::cv` so S-U5, S-D3, S-D5 can check constants; division by a constant zero is an error. |

### 4.4 Frames and vectors (owners Expressions and Domain)

| ID | Rule | Owner |
|---|---|---|
| S-F1 | `Frame::X` valid only for `ECI`, `ECEF`, `ENU`, `Body`, also inside `SpatialVector<Frame::X>`. | Domain |
| S-F2 | `v1 ± v2` require identical frame tags. `v * Double/Int` and `v / Double/Int` keep the tag. `Double * v` accepted. `v * v` is an error. | Expressions |
| S-F3 | `SpatialVector<F>(x:, y:, z:)`: all three named, all `Double` (Int promotes), no other or duplicate names. Components `.x .y .z` and `.frame` are read-only. | Domain |
| S-F4 | `.dot(w)`, `.cross(w)`: `w` has the same frame; results `Double` / `SpatialVector<F>`. `.magnitude()` is `Double`, `.unit()` is `SpatialVector<F>`. `.distance(w)` same frame, result `Distance`. | Domain |
| S-F5 | `.in_frame(...)` overloads (§6.2). The result is `SpatialVector<target>`. Converting to the same frame is allowed. The one-argument `Quaternion` form is not supported (L19). | Domain |
| S-F6 | `.elevation(station, epoch)` / `.has_line_of_sight(station, epoch)`: receiver is `SpatialVector<Frame::ECEF>`, station is `GroundStation` or `GroundAsset`, epoch is `Epoch`. Results `Angle` / `Boolean`. | Domain |
| S-F7 | `CartesianState(pos:, vel:)` requires **both** `SpatialVector<Frame::ECI>`. | Domain |
| S-F8 | New built-ins needed to write real programs without the whitepaper's `...` placeholders: `Satellite.position(Epoch) -> SpatialVector<Frame::ECI>`, `GroundStation.position()` and `Target.position() -> SpatialVector<Frame::ECEF>` (open gap 3). **Added by Domain by Sun Oct 18** because the backend plans depend on them. | Domain |

### 4.5 Domain constructs (owner Domain)

| ID | Rule |
|---|---|
| S-D1 | Block initialisers `Satellite { }`, `GroundStation { }`, `Target { }`, `Sensor { }`: unknown field is an error; duplicate field is an error; each field type matches the table (§6.3); all mandatory fields present (`orbit`; `latitude`+`longitude`; `latitude`+`longitude`; `fov`). `{` after any other type is an error. |
| S-D2 | Defaults recorded in the type table: `Satellite.mass` 100.0, `drag_coefficient` 2.2, `attitude` NadirPointing, `primary_sensor` `Sensor::None`; `GroundStation.min_elevation` 10.0deg; `altitude` 0.0m; Sensor `boresight`, `range_limit` 10000.0km; `label` defaults to the variable name. |
| S-D3 | `Keplerian(a:, e:, i:, raan:, argp:, nu:)` with all six present and named exactly; `CartesianState(pos:, vel:)`. A constant `e` must satisfy `0 <= e < 1`; a constant `a` must be greater than 0. |
| S-D4 | `FOV::Circular(half_angle:)`, `FOV::Rectangular(azimuth:, elevation:)`; `AttitudeLaw::NadirPointing`, `AttitudeLaw::SunPointing` (no call); `AttitudeLaw::TargetTracking(target)` with one argument (positional or `target:`) of type `GroundStation` or `Target`. `Sensor::None` is a `Sensor`. Any other scoped name is an error. |
| S-D5 | `LoadTLE(String)` gives `Constellation`; `LoadGroundStations(String)` gives `GroundNetwork`; `WalkerDelta(sats:, planes:, inc:, alt:)` gives `Constellation` (all four required; `sats` a multiple of `planes` when both are constants). `Epoch(String)`: a string literal must match `YYYY-MM-DDTHH:MM:SSZ` and is parsed at compile time. |
| S-D6 | Attribute access against the table (§6.3). Unknown attribute is an error. Writing a read-only attribute is an error: everything on `Orbit`, `FOV`, `SpatialVector`, `Constellation.size`, `GroundNetwork.size`. `Satellite`, `GroundStation`, `Target` attributes are writable. `fleet[0].mass = 150.0;` is legal; `fleet.size = 3;` and `orb.a = 1.0km;` are not. Collection membership is immutable. |
| S-D7 | `Orbit.propagate(start:, duration:, step:)` gives `Array<Orbit>`; all three required. |
| S-D8 | Matrix methods on `Array<Array<Double>>`: `transpose()`, `mult(matrix)`, `mult(SpatialVector<F>)`, `det()`, `inverse()`; for literal-initialised matrices check dimensions. |
| S-D9 | `print(...)` is a built-in `Void` function taking printable values (`Int Double Boolean String Distance Angle Duration Epoch`). |

### 4.6 `sweep` and `when` (owner Domain)

| ID | Rule |
|---|---|
| S-S1 | Every asset axis source is a `Constellation` or `GroundNetwork` (an `Array<Satellite>` etc. also accepted). The time axis source is a `TimeGrid`. |
| S-S2 | The axis variable gets the element type: `Constellation` gives `Satellite`; `GroundNetwork` gives `GroundAsset`; `TimeGrid` gives `Epoch`. Axis variables are scoped to the body, **read-only**, and unique (also against the enclosing scope). |
| S-S3 | **Assets are read-only inside a `sweep`**: no assignment to an axis variable or to any attribute reached through one. |
| S-S4 | Writes to variables declared **outside** the sweep are errors, so iterations are independent, **except the reduction rule** (§10 D6): `x += e;` / `x *= e;` on an outer scalar `Int`/`Double` variable. Locals declared inside are free. User functions called inside a sweep must not assign globals (P4 marks each function pure/impure). |
| S-S5 | `when (cond)`: `cond` is `Boolean`; allowed only **lexically inside a `sweep`** (L5); nesting allowed. |
| S-S6 | No `return`, `break` or `continue` leaving the sweep from inside it. |

### 4.7 Assignment targets (Core with Expressions)

| ID | Rule |
|---|---|
| S-A1 | Target must be an identifier followed by `.member` / `[index]` accesses (L16, I9). `5 = 3;`, `f() = 3;`, `(a+b) = 1;`, `a.b() = 1;` are errors. (Now a simple walk of the target subtree.) |
| S-A2 | The root must be an assignable variable: not a sweep axis variable, function or built-in. Function parameters are assignable (value semantics). |
| S-A3 | Compound assignment applies the binary-operator rules to `target op value` and the result must be assignable to the target. |

---

## 5. Part 3: AST analysis and optimization 1

The tree is annotated and cleaned **before** MLIR generation. Passes run after a successful check, in this order. Sub-items marked **v0** are needed inside P2 already (constant folding for the checks) and ship Oct 27; the rest ships with code generation on Nov 3.

| ID | Pass | What it does | Why / who uses it | Owner | When |
|---|---|---|---|---|---|
| **O1a** | Constant folding (v0 inside P2) | Fold literals, unit conversions (`km` to metres, `deg` to radians), arithmetic, comparisons, `Epoch(literal)` to seconds-since-J2000, vector constant constructors | Checks S-U5/S-D3, fewer MLIR ops | Expressions | v0 Oct 27 |
| **O1b** | Constant propagation | Propagate values of variables that are initialised from a constant and **never mutated** (`Distance threshold = 5.0km;`); fold uses | Smaller IR; exposes constants for Kepler specialisation | Expressions | Nov 1 |
| **O1c** | Algebraic simplification | `x*1`, `x+0`, `!!b`, `-(-x)`, `if (true)` / `if (false)` selects the branch, `while (false)` removed | Cleaner IR | Expressions | Nov 1 |
| **O1d** | Dead-code elimination | Remove unreachable statements after `return`/`break`/`continue`; remove unused declarations whose initialiser is pure; remove functions never called | Smaller IR | Core | Nov 1 |
| **O1e** | Mutation analysis | Per variable: `mutated` flag. MLIR generation emits **SSA values** for never-mutated variables and stack slots only for mutated ones, which removes the need for a mem2reg pass in the common case (sweep bodies) | Direct benefit to optimization 2 | Core | Oct 27 |
| **O1f** | Purity analysis | Per expression and function: `PURE` if no side effects (no `print`, no assignment to outer state, no impure call) | Backend hoisting; S-S4 | Domain | Oct 27 |
| **O1g** | Sweep dependency analysis | For each expression in a sweep body: `deps` = bitset of axes it depends on (axis variable use, attribute loads through an axis variable, union over children). `loop_invariant_over` of the earlier design | Direct input to MLIR sweep scheduling and tabulation (`optimization-plan.md` O1, O2) | Domain | Nov 1 |
| **O1h** | Reduction detection | Mark sweeps whose only outer writes are legal reductions and that contain no `print` as `PARALLEL_SAFE` | OpenMP lowering (`optimization-plan.md` O8) | Domain | Nov 1, only if D6 reduction accepted |
| **O1i** | Constant orbit hints | If a `Keplerian(...)` call has constant arguments (after O1a/O1b), attach `e` class (`0`, `<0.1`, ...) to the node | Kepler specialisation (`optimization-plan.md` O5) | Expressions | Nov 3 |
| **O1j** | Static bounds-check elimination | Constant indices into arrays/constellations of known size: mark `NO_BOUNDS_CHECK` | Fewer branches | Expressions | Tier 2 |

The tree after these passes is the **optimized AST**; `--dump-typed-ast` prints it with types, constants and flags, so each optimization can be demonstrated before and after (`--no-ast-opt` disables O1b to O1j for benchmarking).

Legality is straightforward because each pass is local and checked by differential tests (output with and without AST optimization must be identical).

---

## 6. Shared design

### 6.1 Binary operator table (Expressions owns; data, not an `if` ladder)

| Left | Op | Right | Result |
|---|---|---|---|
| Int | `+ - * / %` | Int | Int |
| Int/Double | `+ - * /` | Int/Double (one Double) | Double |
| Q | `+ -` | Q (same quantity: Distance, Angle, Duration) | Q |
| Q | `*` | Int/Double | Q |
| Int/Double | `*` | Q | Q |
| Q | `/` | Int/Double | Q |
| Q | `/` | Q (same) | Double |
| Epoch | `-` | Epoch | Duration |
| Epoch | `+ -` | Duration | Epoch |
| Duration | `+` | Epoch | Epoch |
| Epoch | `+` | Epoch | **error: cannot add two Epochs** |
| SpatialVector<F> | `+ -` | SpatialVector<F> | SpatialVector<F> |
| SpatialVector<F> | `+ -` | SpatialVector<G>, G != F | **error: frame mismatch F vs G** |
| SpatialVector<F> | `* /` | Int/Double | SpatialVector<F> |
| Int/Double | `*` | SpatialVector<F> | SpatialVector<F> |
| comparison | `== !=` | same type | Boolean |
| ordered | `< <= > >=` | same type | Boolean |
| Boolean | `&& \|\|` | Boolean | Boolean |

Everything not in the table: "operator `+` cannot be applied to `Distance` and `Duration`". Messages print both type names with units/frames.

### 6.2 `in_frame` overloads (Domain owns)

| Receiver | Arguments | Result |
|---|---|---|
| `SpatialVector<ECI or ECEF>` | `(Frame::ECEF, Epoch)` or `(Frame::ECI, Epoch)` | `SpatialVector<ECEF or ECI>` |
| `SpatialVector<F>` | `(Frame::ENU, GroundStation or Target or GroundAsset)` | `SpatialVector<ENU>` |
| `SpatialVector<F>` | `(Frame::Body, AttitudeLaw, Epoch)` | `SpatialVector<Body>` |
| any | wrong arity or kinds | error naming the expected form |

### 6.3 Domain attribute tables (Domain owns; single source for S-D1, S-D2, S-D6)

| Type | Attribute | Type | Required | Default | Writable |
|---|---|---|---|---|---|
| Satellite | orbit | Orbit | yes | | yes |
| | label | String | no | variable name | yes |
| | mass | Double | no | 100.0 | yes |
| | drag_coefficient | Double | no | 2.2 | yes |
| | primary_sensor | Sensor | no | `Sensor::None` | yes |
| | attitude | AttitudeLaw | no | NadirPointing | yes |
| GroundStation | latitude, longitude | Angle | yes | | yes |
| | label | String | no | variable name | yes |
| | altitude | Distance | no | 0.0m | yes |
| | min_elevation | Angle | no | 10.0deg | yes |
| Target | latitude, longitude | Angle | yes | | yes |
| | label, altitude | String, Distance | no | name, 0.0m | yes |
| Sensor | fov | FOV | yes | | yes |
| | boresight | SpatialVector<Body> | no | (0,0,1) | yes |
| | range_limit | Distance | no | 10000.0km | yes |
| Constellation, GroundNetwork | size | Int | n/a | | **no** |
| | label | String | | name | yes |
| Orbit | a, e, i, raan, argp, nu (Keplerian) or pos, vel (Cartesian) | per constructor | n/a | | **no** |
| FOV | half_angle (Circular), azimuth, elevation (Rectangular) | Angle | n/a | | **no** |
| SpatialVector<F> | x, y, z | Double | n/a | | **no** |
| | frame | Frame | n/a | | **no** |

`Orbit` has two variants with different attributes. The checker records the variant when it is known (constructor call visible in the declaration); if unknown (parameter, array element) it accepts either attribute (no false errors).

### 6.4 Diagnostics (Core owns, Testing specifies)

* Format: `line:col: error: message` on stderr. Final line `N semantic error(s)`, exit 1.
* Position: the start of the offending sub-expression (`Loc` of the node; for a binary operator, the operator).
* Max 50 errors, then stop.
* **No cascades:** an expression of type `Error` silences every message involving it. A variable whose initialiser failed is still declared with its declared type.
* **Ordering:** collected and printed sorted by `(line, col)`.
* Warnings (optional, last): unused variable, unreachable code. `warning:` prefix, no effect on the exit status.

### 6.5 Core data structures (Core defines Sunday, frozen Monday)

```cpp
struct Type { Kind kind; Type* elem; Frame frame; ... };   // interned; Type* equality is type equality
struct Symbol { string name; SymKind kind; Type* type; Loc decl; bool mutated, readonly; ... };
struct Scope  { Scope* parent; unordered_map<string, Symbol*> table; };
struct Diag   { void error(Loc, string msg); int count; };
```

`Type` provides `to_string`, `assignable(from, to)`, `common_numeric(a, b)`. The operator, method and built-in tables are data (arrays of structs), which is what makes live changes in the viva trivial (one row).

---

## 7. Work split: 3 implementers + 1 tester

### Core: AST foundation, statements, driver

| Task | Files |
|---|---|
| `ast.h`, `Arena`, node constructors, `--dump-ast` printer, lexer `strdup` change, `%union` skeleton (Part 1) | `include/vyoma/ast/`, `src/ast/`, `parser.y`, `lexer.l` |
| `Type`, interning, `to_string`, `assignable`; `Symbol`, `Scope`, `Diag` | `src/semantic/type.cpp`, `symtab.cpp`, `diag.cpp` |
| P1 declare; P2 for declarations, assignment, `if/while/for`, `return`, functions; P3 return paths, `break/continue`, assignment targets | `src/semantic/stmt.cpp`, `flow.cpp` |
| O1d dead-code elimination, O1e mutation analysis | `src/opt/dce.cpp`, `mutation.cpp` |
| Driver: `--check`, `--dump-typed-ast`, `--no-ast-opt`, exit codes; CMake/Makefile for the new directories | `src/driver/main.cpp`, build files |

### Expressions: operators, units, constants

| Task | Files |
|---|---|
| Parser region for expressions and types (Part 1) | `parser.y`, `src/ast/` |
| P2 for literals, unary/binary operators (§6.1 as data), `Range`, `Index`, `ArrayLit` with context typing, comparison, logical | `src/semantic/expr.cpp`, `ops.cpp`, `ops_table.h` |
| Constant folding with unit normalisation (`ConstVal`) | `src/semantic/constfold.cpp` |
| lvalue helpers: `root_symbol`, `is_readonly_path` | `src/semantic/lvalue.cpp` |
| O1a to O1c, O1i, O1j | `src/opt/constprop.cpp`, `simplify.cpp` |

### Domain: domain constructs, built-ins, sweep

| Task | Files |
|---|---|
| Parser region for `sweep`, `when`, constructors, initialisers, scoped names, arguments (Part 1) | `parser.y`, `src/ast/` |
| Attribute/member table (§6.3), block initialisers (S-D1, S-D2), attribute access (S-D6) | `src/semantic/domain_types.cpp`, `construct.cpp` |
| Built-in registry (constructors, factories, `print`, `position()` methods) and one **argument matcher** (positional, named, mixed; missing/unknown/duplicate/too many/wrong type) | `builtins.cpp`, `callmatch.cpp` |
| Methods (`dot`, `cross`, `magnitude`, `unit`, `distance`, `in_frame`, `elevation`, `has_line_of_sight`, `propagate`, matrix methods) and frame checks | `methods.cpp`, `frames.cpp` |
| `sweep` and `when` rules (S-S*), purity (O1f), dependency analysis (O1g), reduction detection (O1h) | `sweep.cpp`, `src/opt/purity.cpp`, `deps.cpp` |

### Testing

| Task | When |
|---|---|
| `docs/semantic-errors.md`: exact message text for every rule ID (the contract). Reviewed by Core, Expressions, Domain before Oct 20 | Oct 17 to 19 |
| `--dump-ast` golden tests (at least 35), runner updated for stdout comparison | Oct 17 to 19 |
| `tests/semantic/pass|fail/vy/*.vy` with `expected/*.expected`, `tests/run_semantic_tests.sh` cloned from the parser runner, wired into `Makefile`, `CMakeLists.txt`, `Makefile.tests` | Oct 18 to 24 |
| Every whitepaper program converted to a semantically valid test (reuse `tests/vyoma_parser_tests/pass`, replace `...` using the new `position()` built-ins) | Oct 18 to 21 |
| Regression: all existing 102 tests green on every merge | continuous |
| Differential test for optimization 1: outputs of `--dump-typed-ast` constants and, later, program output identical with and without `--no-ast-opt` | Oct 27 on |
| Fuzz: one-line mutations of passing programs (wrong unit, swapped frame, deleted mandatory field) must give errors, never a crash | Oct 22 to 24 |
| ASan + UBSan + LSan on every test in all modes | Oct 21, 24, 26 |
| Cascade review: each failing test reports exactly the intended errors | continuous |
| Viva package: 2 working + 2 failing programs (one is `Epoch + Epoch`, one a frame mismatch) | Oct 24 on |
| Demo script, LOC per member, CHANGELOG entry | Oct 25 to 27 |

---

## 8. Tests

* **Layout:** `tests/semantic/pass/vy/NN_name.vy` + empty expected; `tests/semantic/fail/vy/...` + expected stderr. Name failing tests after the rule: `fail/vy/S-U4_epoch_plus_epoch.vy`. AST goldens in `tests/ast/`.
* **One error per failing file** wherever possible; a few multi-error files for recovery and the 50 cap.
* **Must-have failing tests (viva material):**
  1. `Epoch + Epoch` (S-U4)
  2. `v_eci + v_ecef` (S-F2) and `r1.cross(v_ecef)` (S-F4)
  3. `Distance d = 5;` (S-U1) and `Distance + Duration` (S-U2)
  4. `Satellite s = Satellite { mass: 1.0 };` missing `orbit` (S-D1)
  5. `orb.a = 1.0km;` and `fleet.size = 3;` (S-D6)
  6. `when` outside a `sweep` (S-S5)
  7. write to a satellite or an outer variable inside a `sweep` (S-S3, S-S4)
  8. `CartesianState(pos: ecef_vec, vel: ...)` (S-F7)
  9. `Keplerian(..., e: 1.5, ...)` (S-D3)
  10. undeclared variable, redeclaration, wrong argument count, wrong return type
  11. `5 = 3;`, `f() = 3;` (S-A1)
* **Must-have passing tests:** all whitepaper programs with placeholders filled; `1500.0m + 2.5km`; `45.0deg + 0.5rad`; `Duration elapsed = end - start;`; Satellite literal to `Constellation`; nested `when`; a recursive function; a function called before its definition; matrices with `mult/transpose/det/inverse`; `sat.orbit.vel + delta_v` (§3.5 of the whitepaper).
* **Regression:** `make test` runs the 102 existing tests in `--parse` mode, the AST goldens, and the semantic suite in `--check` mode. All green on every merge to `semantic`.
* **Coverage table:** Testing keeps a table (rule ID to test files) at the end of `docs/semantic-errors.md`; an empty cell is a bug.

---

## 9. Schedule (today is Sat Oct 17; due Tue Oct 27)

| Date | Core | Expressions | Domain | Testing |
|---|---|---|---|---|
| **Sat Oct 17** | Draft `ast.h`, `Arena`, `mk<T>`; lexer `strdup` | Draft operator table (§6.1) as data; read parser regions | Draft attribute and built-in tables; **add `position()` built-ins (S-F8)** | Start error catalog; list programs to turn into tests |
| **Sun Oct 18** | **Freeze `ast.h`** (morning, after review). `%union` skeleton, printer, `--dump-ast`. Start `Type`/`Symbol`/`Scope`/`Diag` | Expression grammar actions; `ConstVal` | Domain grammar actions | Runner + first 15 AST goldens |
| **Mon Oct 19** | Statement grammar actions. **Evening: 102/102 green with a full tree; `--dump-ast` goldens pass.** | Finish expressions/types | Finish sweep/when/construct | 35 AST goldens; error catalog reviewed |
| Tue Oct 20 | P1 declare, symbol table, scopes, declarations | Literals, unary/binary arithmetic, units | Attribute tables, block initialisers | 20+ fail tests (N, T, U rules) |
| Wed Oct 21 | Assignment, `if/while/for`, `return`, functions | Quantities, temporal, comparison, logical | Built-in registry and argument matcher; methods | Fail tests D, F rules; first ASan run |
| Thu Oct 22 | P3 flow checks; assignment targets | `Range`, `Index`, `ArrayLit` context typing, lvalue helpers | Frames; `sweep` and `when` rules | Whitepaper §3.1 to 3.5 as passing tests |
| Fri Oct 23 | Cascade review; O1e mutation analysis | Constant folding v0 complete | Purity analysis O1f | Fuzz mutations; viva programs |
| **Sat Oct 24** | **Integration day**: all merged into `semantic`; `bison -Wall` clean | | | Full run; triage list |
| Sun Oct 25 | Fixes; evolution-log rows; manual section | Fixes; slides: type rules, units/frames | Fixes; slides: sweep, domain | Demo script; LOC per member |
| **Mon Oct 26** | **Code freeze at noon.** Only fixes with a failing test | | | Final ASan + clean-clone `make test`; record videos |
| **Tue Oct 27** | **Submit:** slides PDF, 2-min design video, 5-min demo video, changelog, LOC per member | | | |
| Oct 28 to Nov 1 | O1d; MLIR generation for statements/functions | O1b, O1c, O1i; MLIR generation for expressions | O1g, O1h; MLIR generation for domain + sweep | Differential tests |

If the tree takes longer than planned, cut in this order: warnings, O1j, S-D8 dimension checks, `Orbit` variant tracking (accept both), purity of user functions (forbid all user-function calls inside a `sweep`), return-path analysis.

**Branching:** `semantic-core`, `semantic-expr`, `semantic-domain`, `semantic-tests`, PR into `semantic` (not `main`). Small PRs, reviewed by one other member, because every member must explain every line in the viva. Commit as yourself (per-member authorship and LOC are graded; `.mailmap` merges aliases).

---

## 10. Decisions to make by **Mon Oct 19**

| # | Question | Recommended default |
|---|---|---|
| D1 | AST or no AST? | **Settled (this revision): AST.** Supersedes I7. Record as I10 in the evolution log |
| D2 | Continue after the first semantic error? | Yes, with the `Error` type to suppress cascades, max 50 |
| D3 | Function used before its definition? | Allowed (P1 collects signatures) |
| D4 | Implicit `Int` to `Double`? | Yes, one direction only; none between quantities and numbers |
| D5 | Element type of `GroundNetwork` (the whitepaper mixes `GroundStation` and `Target` and reads `g.min_elevation` on the element) | Internal `GroundAsset`: attributes are the union of `GroundStation` and `Target` (`Target.min_elevation` reads as the default 10deg), implicitly assignable to either (runtime-checked later). `elevation`, `has_line_of_sight`, `in_frame(ENU, ...)` accept it |
| D6 | How do results leave a `sweep`? | `print(...)` **and the reduction rule**: `x += e;` / `x *= e;` on an outer scalar. Reductions keep iterations independent and enable parallel execution; `print` makes a sweep ordered. Needs Language Guru sign-off |
| D7 | `Quaternion` (W1) | Not a type (L19 stands) |
| D8 | `Bool` vs `Boolean` | `Boolean` (L6 stands) |
| D9 | Shadowing in nested scopes | Yes, except sweep axis variables (S-S2) |
| D10 | Exact `Orbit` attribute handling per variant | Track the variant when known; otherwise accept |
| D11 | Value semantics of `Satellite sat = fleet[0];` | Copy (backend design depends on it; see `codegen-plan.md` §3.2) |

Whitepaper inconsistencies that matter: W1 (Quaternion), W2 (`tgt1` vs `target1`; tests use `tgt1`), `Bool` in §2.6 and §2.8.

---

## 11. Deliverables

1. `include/vyoma/ast/*`, `src/ast/*`, `src/semantic/*`, `src/opt/*`, changes to `parser.y`, `lexer.l`, `main.cpp`, build files.
2. `docs/semantic-errors.md` (message catalog + rule-to-test table), written first.
3. `docs/language-evolution.md`: rows for D1 to D11 (L20 onward, I10 onward). **Fix the duplicate id `I7` in section 3** (two rows have it).
4. `CHANGELOG.md` entry: AST, semantic phase, LOC per member.
5. Slides PDF, 2-min design video, 5-min demo video (ideas: `--dump-ast` of the §3.1 program, the `Epoch + Epoch` rejection, frame mismatch, missing mandatory field, write inside `sweep`, a clean run with `--dump-typed-ast`).

## 12. Notes that pay off later

* **Optimizations need facts from the checker.** `deps`, `PURE`, `mutated`, `PARALLEL_SAFE` (O1e to O1h) are computed once here and consumed by MLIR generation and the sweep scheduling pass (`optimization-plan.md`). This is the "semantic awareness" argument for the final report.
* **Viva live-change rehearsal.** The instructor may ask for a new feature live. Each implementer must add in under 10 minutes: a new unit (lexer + one table row), an operator rule (one row of §6.1), an attribute (one row of §6.3), a built-in (one registry row), a `Frame::X` constant. This is why the tables are data. T runs a rehearsal on Nov 6.
* **Reference manual.** Each rule ID becomes a sentence in the semantic-rules appendix; the error catalog doubles as its "diagnostics" section.
