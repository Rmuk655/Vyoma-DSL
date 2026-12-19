# 3. Language Reference Manual
Author: Praneeth Kodavati

## 1. Introduction

Vyoma is a small, statically typed language for satellite and space-system analysis. A Vyoma program is a sequence of statements at file scope: it declares orbits, satellites, ground stations, targets and time grids, then evaluates them in `sweep` loops over assets and time, with `when` filters and `print` output. Physical quantities (`Distance`, `Angle`, `Duration`, `Epoch`) and reference frames (`SpatialVector<Frame::ECI>` and so on) are part of the type system, so unit and frame errors are compile-time errors. There are no user-defined functions or types and no C-style control statements (decision L20). The compiler checks the program, lowers it through the `vyoma` MLIR dialect to LLVM IR, and links it with a small C runtime.

## 2. Lexical conventions

### 2.1 Control keywords

```
sweep  over  when  in  to  step
true  false
```

`sweep`, `over`, `when`, `in`, `to` and `step` come from the whitepaper (§2.3 TimeGrid, §2.9 sweep/when). Statements are declarations, assignments, built-in calls, blocks, `sweep` and `when`.

### 2.2 Type keywords

Type names are keywords, not identifiers. Users cannot define new types, so the list is fixed. This lets the parser tell `Array<Double> x` (a declaration) from `a < b` (a comparison) by one token.

```
Int  Double  Boolean  String  Void  Array
Distance  Angle  Duration  Epoch  TimeGrid
SpatialVector  Frame  Orbit  FOV  Sensor  AttitudeLaw
Satellite  GroundStation  Target  Constellation  GroundNetwork
```

### 2.3 Identifiers

An identifier matches `[A-Za-z][A-Za-z0-9_]*` and is case-sensitive. Keywords are matched first. The following names are identifiers, resolved by the semantic phase from a pre-filled symbol table, so adding a built-in never changes the lexer or the parser:

- constructors and factories: `Keplerian`, `CartesianState`, `LoadTLE`, `WalkerDelta`, `LoadGroundStations`;
- enum members after `::`: `ECI`, `ECEF`, `ENU`, `Body`, `Circular`, `Rectangular`, `NadirPointing`, `SunPointing`, `TargetTracking`, `None`;
- field and method names: `orbit`, `latitude`, `min_elevation`, `in_frame`, `elevation`, `dot`, and the others in §4.5 and §9.

### 2.4 Literals

| Token | Pattern / rule | Examples |
|---|---|---|
| `INT_LIT` | `[0-9]+`; an error if above `long long` max | `24`, `100` |
| `DOUBLE_LIT` | `[0-9]+\.[0-9]+([eE][+-]?[0-9]+)?` or `[0-9]+[eE][+-]?[0-9]+` | `0.001`, `149597870700.0`, `1.5e3`, `1e5` |
| `STRING_LIT` | `"..."` with escapes `\" \\ \n \t`; no newline inside | `"2026-04-01T00:00:00Z"`, `"active_fleet.tle"` |
| `DISTANCE_LIT` | number + `m` / `km` | `500.0km`, `45.0m` |
| `ANGLE_LIT` | number + `deg` / `rad` | `98.2deg`, `1.57rad` |
| `DURATION_LIT` | number + `s` / `min` / `hours` / `days` | `5s`, `60s`, `2.0days` |
| `true` / `false` | keywords | |

ISO epoch strings are ordinary `STRING_LIT`s; the semantic phase checks the date format.

### 2.5 Unit literals

A number immediately followed by letters is one token. The lexer matches `{NUMBER}[A-Za-z_][A-Za-z0-9_]*`, splits it into the number and the suffix, and looks the suffix up in a table:

```
m, km                → Distance
deg, rad             → Angle
s, min, hours, days  → Duration
anything else        → error "unknown unit 'kg'"
```

Because the whole suffix is matched before the lookup, `5min` is never read as `5m` followed by `in`, and `120.0kg` or `5kmx` give an "unknown unit" error. The token keeps the value and unit as written (`(500.0, km)`); conversion to SI units happens later, so messages show what the user wrote.

| Input | Tokens |
|---|---|
| `-122.41deg` | `-` then `ANGLE_LIT(122.41, deg)`. A `-` is never part of a literal, so `x-5` is a subtraction |
| `5s` | `DURATION_LIT(5, s)`: an integer with a unit is allowed |
| `5min` | `DURATION_LIT(5, min)` |
| `1.5e3km` | `DISTANCE_LIT(1500, km)` |
| `1em` | error: unknown unit `em` |
| `500.0 km` | `DOUBLE_LIT` then `IDENT(km)`; the parser rejects it |
| `s`, `min` alone | identifiers (a unit is recognised only when attached to a number) |

### 2.6 Operators and punctuation

```
+   -   *   /   %   =
+=  -=  *=  /=          (compound assignment)
==  !=  <   <=  >   >=
&&  ||  !
.   ::  :   ,   ;
(   )   {   }   [   ]
```

There is no `>>` token (Vyoma has no shift operators), so `Array<Array<Double>>` lexes as two `>` tokens.

### 2.7 Skipped input

Whitespace and newlines (which advance the line and column counters), `// line comments`, and `/* block comments */`. Block comments do not nest; an unterminated one is an error.

## 3. Syntax notation

Grammar rules are written as `name := alternatives`. Alternatives are separated by `|`. Quoted text (`'sweep'`, `';'`) is a literal token, and upper-case names (`IDENT`, `INT_LIT`) are token classes from §2. `[x]` means `x` is optional, `x*` means zero or more, and parentheses group. Text after `#` is a comment. The full grammar is in §11.

## 4. Identifiers and types

### 4.1 Names and scopes

| ID | Rule |
|---|---|
| S-N1 | Every identifier used must be declared (variable, sweep axis variable or built-in). |
| S-N2 | No redeclaration in the same scope. Shadowing a variable of an enclosing scope is allowed. |
| S-N3 | Scopes are the global scope, every `{ }` block, and each `sweep` (axis variables live in the body only). |
| S-N5 | A user declaration cannot shadow a built-in function or constructor (`Keplerian`, `print`, ...). |
| S-N6 | Inside a `{ }` block or sweep body, using a variable before its declaration is an error (`use of undeclared identifier`). At the top level it is the error `use of variable 'w' before its declaration` (`Int z = w; Int w = 1;`). A declaration without an initialiser is allowed; use before initialisation is not analysed. |

### 4.2 Types

The types are `Int Double Boolean String Void` (`Void` is only the result type of `print`), `Distance Angle Duration Epoch TimeGrid`, `Array<T>`, `SpatialVector<Frame::X>`, and the domain types `Frame Orbit FOV Sensor AttitudeLaw Satellite GroundStation Target Constellation GroundNetwork`. Two types are internal only: `Error`, which absorbs cascades of errors, and `GroundAsset`, the element type of a `GroundNetwork` (a `GroundStation` or a `Target`). Function and method names are not values: a method name used without a call is an error.

| ID | Rule |
|---|---|
| S-T1 | Declaration and assignment: `T x = e;` requires `type(e)` assignable to `T`. The only implicit conversion is `Int` to `Double`. `Array<Double>` does not accept `Array<Int>`. |
| S-T2 | The `when` condition and the operands of `&&`, `\|\|`, `!` are `Boolean`. Numbers have no truth value. |
| S-T3 | Built-in calls are checked for argument count, names and types, and get their result type from the built-in's signature. |
| S-T5 | A `Void` value (`print(...)`) cannot be used in an expression, variable or argument. |
| S-T6 | Arithmetic follows the table in §5. `%` is `Int` only. `+ - * /` on `Boolean`, `String` or assets is an error. |
| S-T7 | `== !=` need the same type (numbers, `Boolean`, `String`, `Epoch`, equal dimensional types); `< <= > >=` need an ordered type (`Int Double Distance Angle Duration Epoch`). |
| S-T8 | Index `a[i]`: `a` is `Array<T>`, `Constellation` (gives `Satellite`) or `GroundNetwork` (gives `GroundAsset`); `i` is `Int`. A constant index out of range of a literal of known size is an error. `Array<T>` has no `.size` attribute; only `Constellation` and `GroundNetwork` have `.size` (an `Int`). |
| S-T9 | Array literal `[a, b, c]`: the elements share one type (an `Int`/`Double` mix promotes to `Double`). A literal of `Satellite`s is accepted where a `Constellation` is expected, and a literal of `GroundStation`/`Target` values where a `GroundNetwork` is expected. `[]` without a target type is accepted by the checker (`Int x = [].size;` passes `--check`) and fails in code generation. |
| S-T10 | `Array<T>(n, fill)`: `n` is `Int`, `fill` is assignable to `T`. |

### 4.3 Physical quantities

Values carry a normalised unit: `Distance` in metres, `Angle` in radians, `Duration` in seconds (whitepaper §2.3).

| ID | Rule |
|---|---|
| S-U1 | `500.0km` is a `Distance`, `10deg` an `Angle`, `5s` a `Duration`. A plain `Int`/`Double` is not a `Distance` (`Distance d = 5;` is an error). |
| S-U2 | `Distance ± Distance`, `Angle ± Angle` and `Duration ± Duration` keep the type. Mixing dimensions is an error; `km + m` is fine. |
| S-U3 | `Quantity * Int/Double`, `Int/Double * Quantity` and `Quantity / Int/Double` give the quantity. `Quantity / Quantity` (same dimension) gives `Double`. `Quantity * Quantity` is an error. |
| S-U4 | `Epoch - Epoch` is a `Duration`; `Epoch ± Duration` and `Duration + Epoch` are `Epoch`; `Epoch + Epoch` is an error (whitepaper §2.3, §2.7); `Duration * Double` is a `Duration`. |
| S-U5 | `a to b step c`: `a` and `b` are `Epoch`, `c` is `Duration`, the result is a `TimeGrid`. A constant `c` must be greater than 0; constant `a` and `b` need `a < b`. |
| S-U6 | Unary minus applies to `Int Double Distance Angle Duration`; `!` to `Boolean`. `-` on `Epoch` is an error. |
| S-U7 | Constant expressions (`1500.0m + 2.5km`, `-5s`) are folded so that S-U5, S-D3 and S-D5 can check them. Division or modulo by a constant zero is an error. |

### 4.4 Frames and vectors

| ID | Rule |
|---|---|
| S-F1 | `Frame::X` is valid only for `ECI`, `ECEF`, `ENU` and `Body`, also inside `SpatialVector<Frame::X>`. |
| S-F2 | `v1 ± v2` need identical frame tags. `v * Double/Int`, `Double * v` and `v / Double/Int` keep the tag. `v * v` is an error. |
| S-F3 | `SpatialVector<F>(x:, y:, z:)`: all three named, all `Double` (`Int` promotes), no other or duplicate names. The components `.x .y .z` and `.frame` are read-only. |
| S-F4 | `.dot(w)` and `.cross(w)` need `w` in the same frame and give `Double` / `SpatialVector<F>`. `.magnitude()` is `Double`, `.unit()` is `SpatialVector<F>`, and `.distance(w)` (same frame) is a `Distance`. |
| S-F5 | `.in_frame(...)` converts between frames (§9.2). The result is `SpatialVector<target>`. Converting to the same frame is allowed. The one-argument `Quaternion` form does not exist (L19). |
| S-F6 | `.elevation(station, epoch)` and `.has_line_of_sight(station, epoch)`: the receiver is `SpatialVector<Frame::ECEF>`, the station a `GroundStation` or `GroundAsset`, the epoch an `Epoch`. The results are `Angle` and `Boolean`. |
| S-F7 | `CartesianState(pos:, vel:)` requires both vectors in `SpatialVector<Frame::ECI>`. Constant components are checked by the checker, others at run time. The state must be finite and describe a bound, non-radial ellipse: nonzero position, nonzero angular momentum, negative specific orbital energy and eccentricity below 1. An invalid state fails before the Cartesian-to-Keplerian conversion. |
| S-F8 | `Satellite.position(Epoch)` gives `SpatialVector<Frame::ECI>`; `GroundStation.position()` and `Target.position()` give `SpatialVector<Frame::ECEF>`. These replace the whitepaper's `...` placeholders. |

### 4.5 Domain types

| ID | Rule |
|---|---|
| S-D1 | Block initialisers `Satellite { }`, `GroundStation { }`, `Target { }`, `Sensor { }`: an unknown or duplicate field is an error; each field has the type in the table below; the mandatory fields must be present (`orbit`; `latitude` and `longitude`; `latitude` and `longitude`; `fov`). `{` after any other type is an error. |
| S-D2 | Defaults: `Satellite.mass` 100.0, `drag_coefficient` 2.2, `attitude` NadirPointing, `primary_sensor` `Sensor::None`; `GroundStation.min_elevation` 10.0deg and `altitude` 0.0m; Sensor `boresight` (0,0,1) and `range_limit` 10000.0km; `label` is a read-only `String`: `s.label` gives the initializer's label (a string literal), and assigning it is the error `cannot assign to read-only attribute 'label' of <type>`. Without a label, assets from `LoadGroundStations` are named by the optional fifth CSV column or JSON `label` key, else `station-N`; `LoadTLE` satellites by the TLE title line, else the catalog number; `WalkerDelta` satellites `sat-N`; a constructed asset without one reads as `""`. `Constellation.label` and `GroundNetwork.label` are the collection's variable name as a `String` (`fleet.label` is `"fleet"`); on an expression that is not a variable (`f().label`) it is the error `'label' of a collection needs a named variable`. |
| S-D6 | Attribute access is checked against the table below; an unknown attribute is an error. Everything on `Orbit`, `FOV` and `SpatialVector` is read-only, as are `size` and `label` on `Constellation` and `GroundNetwork`. `Satellite`, `GroundStation` and `Target` attributes are writable: `fleet[0].mass = 150.0;` is legal, `fleet.size = 3;` and `orb.a = 1.0km;` are not. Assigning to a collection element, `fleet[0] = sat1;`, is accepted although the whitepaper calls membership immutable. |

| Type | Attribute | Type | Required | Default | Writable |
|---|---|---|---|---|---|
| Satellite | orbit | Orbit | yes | | yes |
| | label | String | no | variable name | no (readable) |
| | mass | Double | no | 100.0 | yes |
| | drag_coefficient | Double | no | 2.2 | yes |
| | primary_sensor | Sensor | no | `Sensor::None` | yes |
| | attitude | AttitudeLaw | no | NadirPointing | yes |
| GroundStation | latitude, longitude | Angle | yes | | yes |
| | label | String | no | variable name | no (readable) |
| | altitude | Distance | no | 0.0m | yes |
| | min_elevation | Angle | no | 10.0deg | yes |
| Target | latitude, longitude | Angle | yes | | yes |
| | label | String | no | name | no (readable) |
| | altitude | Distance | no | 0.0m | yes |
| Sensor | fov | FOV | yes | | yes |
| | boresight | SpatialVector<Body> | no | (0,0,1) | yes |
| | range_limit | Distance | no | 10000.0km | yes |
| Constellation, GroundNetwork | size | Int | n/a | | no |
| | label | String | n/a | variable name | no |
| Orbit | a, e, i, raan, argp, nu (Keplerian) or pos, vel (Cartesian) | per constructor | n/a | | no |
| FOV | half_angle (Circular), azimuth, elevation (Rectangular) | Angle | n/a | | no |
| SpatialVector<F> | x, y, z | Double | n/a | | no |
| | frame | Frame | n/a | | no |

`Orbit` has two variants with different attributes. The checker accepts the attributes of either variant on any `Orbit` value, so `o.a` on a `CartesianState` orbit and `o.pos` on a `Keplerian` orbit both pass `--check`. Arrays have no attributes: `xs.size` on an `Array<Double>` is the error `type 'Array<Double>' has no attribute 'size'`.

**Copy rules.** A collection literal copies its members: after `Constellation fleet = [s1]; s1.mass = 42.0;`, `fleet[0].mass` is still 100. Assigning an asset to an asset variable shares the object: after `Satellite z = s1;`, a change to `s1.mass` is seen through `z.mass`.

## 5. Conversions and operators

The only implicit conversion is `Int` to `Double`. Units are never converted implicitly between dimensions; within a dimension every value is stored in its SI base unit, so `1.0km + 500.0m` is `1500.0` metres. The binary operators are defined by this table:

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
| Epoch | `+` | Epoch | error: cannot add two Epochs |
| SpatialVector<F> | `+ -` | SpatialVector<F> | SpatialVector<F> |
| SpatialVector<F> | `+ -` | SpatialVector<G>, G != F | error: frame mismatch |
| SpatialVector<F> | `* /` | Int/Double | SpatialVector<F> |
| Int/Double | `*` | SpatialVector<F> | SpatialVector<F> |
| comparison | `== !=` | same type | Boolean |
| ordered | `< <= > >=` | same type | Boolean |
| Boolean | `&& \|\|` | Boolean | Boolean |

Every other combination is an error, for example `cannot apply operator to mismatched units 'Distance' and 'Duration'`, `invalid binary operation between 'X' and 'Y'` or `frame mismatch in vector operation: ECI vs ECEF`.

## 6. Expressions

Precedence, lowest to highest:

| Level | Operators | Assoc. | Notes |
|---|---|---|---|
| 1 | `to` ... `step` | none | `a to b step c` builds a `TimeGrid` (whitepaper §2.3); `step` is required |
| 2 | `\|\|` | left | |
| 3 | `&&` | left | |
| 4 | `==` `!=` | left | |
| 5 | `<` `<=` `>` `>=` | left | |
| 6 | `+` `-` | left | |
| 7 | `*` `/` `%` | left | |
| 8 | unary `-` `!` | right | `-5s` is unary minus applied to `5s` |
| 9 | postfix `.name`, `[i]`, `(args)` | left | |

Primary expressions are literals, identifiers, scoped names (`Frame::ECI`, `FOV::Circular`), type constructors (`Epoch("...")`, `Array<Double>(100, 0.0)`, `SpatialVector<Frame::ECI>(x: ...)`), block initialisers (`Satellite { orbit: o }`), array and collection literals (`[a, b]`) and parenthesised expressions (§11). Arguments are positional or named (`name: expr`) and may be mixed.

A call has one of four forms: `IDENT(args)` (`Keplerian(...)`), `expr.IDENT(args)` (`x.dot(y)`), `Type::IDENT(args)` (`FOV::Circular(...)`) and `Type(args)` (`Epoch("...")`). A call on any other expression is a syntax error. Operands and arguments are evaluated left to right.

## 7. Declarations and assignment

A declaration is `Type name [= expr];` (S-T1). An assignment is `target op expr;` with `op` one of `= += -= *= /=`. Assignment is a statement, not an expression.

| ID | Rule |
|---|---|
| S-A1 | The target is an identifier followed by `.member` and `[index]` accesses (L16, I9). `5 = 3;`, `f() = 3;`, `(a+b) = 1;` and `a.b() = 1;` are errors. |
| S-A2 | The root of the target is an assignable variable, not a sweep axis variable or a built-in. |
| S-A3 | `x op= e` means `x = x op e`: the binary-operator rules apply to the right side, and the result must be assignable to the target. |

## 8. Statements

A program is a sequence of statements: declarations, assignments, expression statements (built-in calls such as `print(x);`), blocks `{ ... }`, `sweep` and `when`. There is no `if`, `while`, `for`, `break`, `continue`, `return` or function definition (L20).

### 8.1 `sweep`

A sweep has one of three forms: `sweep (s in A) { }` (one or more asset axes, a plain loop), `sweep over (t in T) { }` (time axis only), and `sweep (s in A, g in B) over (t in T) { }`.

| ID | Rule |
|---|---|
| S-S1 | Each asset axis source is a `Constellation`, `GroundNetwork` or `Array`; the time axis source is a `TimeGrid`. There is at most one `over` axis and at least one axis. In the forms without `over`, `t` is not in scope, so `s.position(t)` needs an `Epoch` declared outside. |
| S-S2 | The axis variable has the element type: `Satellite` for a `Constellation`, `GroundAsset` for a `GroundNetwork`, `Epoch` for a `TimeGrid`. Axis variables are scoped to the body, read-only, and unique (also against the enclosing scope). |
| S-S3 | Assets are read-only inside a sweep: no assignment to an axis variable or to any attribute reached through one. |
| S-S4 | Writes to variables declared outside the sweep are errors, so iterations are independent. The exception is the reduction rule (L23): `x += e;` and `x *= e;` on an outer scalar `Int`/`Double`. Plain assignment, `-=` and `/=` to an outer variable are errors (`cannot assign to outer variable 'c' inside a sweep`). Locals declared inside the body are free. A sweep containing `print` is ordered; a sweep without `print` is parallel-safe. |
| S-S7 | The order of the asset axes is not checked: `sweep (g in network, s in fleet) over (t in window)` is accepted, and the axes nest in the written order. No relation between the axes is checked beyond the source types of S-S1. |
| S-S9 | A nested sweep may write a local declared in the enclosing sweep's body: `sweep (s in f) { Double r = 0.0; sweep over (t in w) { r = r + 1.0; } print(r); }` is accepted and prints `4.000000` for 4 time steps. A write to a top-level variable from a nested sweep is still an error. |

### 8.2 `when`

| ID | Rule |
|---|---|
| S-S5 | `when (cond) { ... }`: `cond` is `Boolean`. `when` is allowed only lexically inside a `sweep` (L5) and may be nested. |

## 9. Built-in functions and methods

### 9.1 Constructors and functions

| ID | Rule |
|---|---|
| S-D3 | `Keplerian(a:, e:, i:, raan:, argp:, nu:)` with all six named; `CartesianState(pos:, vel:)` (S-F7). A constant `e` must satisfy `0 <= e < 1`; a constant `a` must be greater than 0. |
| S-D4 | `FOV::Circular(half_angle:)` and `FOV::Rectangular(azimuth:, elevation:)`; `AttitudeLaw::NadirPointing` and `AttitudeLaw::SunPointing` (no call); `AttitudeLaw::TargetTracking(target)` with one argument (positional or `target:`) of type `GroundStation` or `Target`. `Sensor::None` is a `Sensor`. Only `Frame::` and `FOV::` members are checked: an unknown `AttitudeLaw::Foo` passes `--check`. |
| S-D5 | `LoadTLE(String)` gives a `Constellation`; `LoadGroundStations(String)` gives a `GroundNetwork` (file format in §10); `WalkerDelta(sats:, planes:, inc:, alt:)` gives a `Constellation` (all four required; `sats` a multiple of `planes` when both are constants). `Epoch(String)`: a string literal must match `YYYY-MM-DDTHH:MM:SSZ` and is parsed at compile time. |
| S-D7 | `Orbit.propagate(start:, duration:, step:)` gives `Array<Orbit>`; all three are required. |
| S-D8 | Matrix methods on `Array<Array<Double>>`: `transpose()`, `mult(matrix)`, `mult(SpatialVector<F>)`, `det()`, `inverse()`. When the shapes are known at compile time (a literal, a matrix variable that is never reassigned, row-assigned or passed to a function, and `transpose`/`inverse`/`mult` of those), the checker reports `det() requires a square matrix`, `inverse() requires a square matrix`, `matrix dimensions are incompatible for mult()`, `mult() with a SpatialVector requires a 3x3 matrix` and rows of different lengths. Other shapes are checked at run time (`Runtime error: matrix multiplication dimensions do not match`). |
| S-D9 | `print(...)` is a `Void` function taking printable values (`Int Double Boolean String Distance Angle Duration Epoch`). |

Vector methods (`dot`, `cross`, `magnitude`, `unit`, `distance`, `elevation`, `has_line_of_sight`) and the `position` methods are listed in §4.4.

### 9.2 `in_frame`

| Receiver | Arguments | Result |
|---|---|---|
| `SpatialVector<F>` | `(Frame::F)` with any further arguments | the same vector (no conversion) |
| `SpatialVector<ECI>` | `(Frame::ECEF, Epoch)` | `SpatialVector<ECEF>` |
| `SpatialVector<ECEF>` | `(Frame::ENU, GroundStation or Target)` | `SpatialVector<ENU>`, the offset from the asset in its local axes |
| `SpatialVector<ECI>` | `(Frame::ENU, GroundStation or Target, Epoch)` | `SpatialVector<ENU>` (ECI to ECEF, then ECEF to ENU) |
| `SpatialVector<ECEF>` | `(Frame::ECI, Epoch)` | `SpatialVector<ECI>`, the inverse (transposed) rotation |
| `SpatialVector<ENU>` | `(Frame::ECEF, GroundStation or Target)` | `SpatialVector<ECEF>`: the local offset rotated back and added to the asset position |
| `SpatialVector<ENU>` | `(Frame::ECI, GroundStation or Target, Epoch)` | `SpatialVector<ECI>` (ENU to ECEF, then ECEF to ECI) |
| any | `(Frame::Body, ...)` | error: `in_frame(Frame::Body, ...) is not supported: the Body frame is out of scope` |
| any | wrong arity or kinds | error naming the expected form |

A conversion that enters or leaves ECI needs an `Epoch`, and one that enters or leaves ENU needs a `GroundStation` or `Target` before it: `in_frame(Frame::ECEF)` on an ECI vector is the error `ECI-to-ECEF in_frame() conversion requires an Epoch argument`. An `AttitudeLaw` argument is accepted only by the ECI-to-ECEF conversion. Every pair round-trips to within 1e-6 m (`tests/run_regression_tests.py`, K3).

## 10. Runtime behaviour

* **Bounds checking** (whitepaper §2.2): every `a[i]` is compared against the array size; an index out of range prints `Runtime error: array index out of bounds: index 5, size 2 at line L, col C` and aborts. Checks on constant in-range indices are removed by `canonicalize`.
* **Integer division by zero:** a constant zero divisor is a semantic error (S-U7). A zero divisor at run time stops with `Runtime error: division by zero at line L, col C`.
* **Int overflow:** `+`, `-`, `*`, unary `-` and `INT64_MIN / -1` on `Int` stop with `Runtime error: Int overflow at line L, col C`; a constant expression that overflows is the compile-time error `Int overflow in constant expression`. `INT64_MIN % -1` is 0. Each check is an overflow test and a branch; on a loop doing only `Int` arithmetic it costs about 18 %, and on `bench/run.sh` it is within noise. **Floating division by zero** follows IEEE (inf or NaN).
* **Latitude and longitude** known only at run time (a computed `GroundStation`/`Target` field, an assignment, or a `LoadGroundStations` row) are checked like constants: a latitude or `min_elevation` outside -90 to 90 degrees or a longitude outside -360 to 360 degrees stops with `Runtime error: latitude 95 deg must be within -90deg and 90deg at line L, col C` (from a file: `Runtime error: <path>: station N has latitude 95 deg, outside -90deg to 90deg`).
* **Earth orientation data:** `vyoma -o prog --eop <file> x.vy`, or the environment variable `VYOMA_EOP_FILE` at run time (it takes precedence), loads an IERS EOP C04 file in GMAT's format (`eopc04_08.62-now`). ECI to ECEF then uses UT1 = UTC + (UT1-UTC) and applies polar motion (x_p, y_p), interpolated linearly by day and held at the last row after the file ends. Without a file nothing changes. A file that cannot be opened stops with `Runtime error: cannot open Earth orientation file <path>`.
* **Printing:** one value per line. `Int` with `%ld`, `Boolean` as `true`/`false`, `Double` and quantities with `%.6f`; an exact zero prints `0.0`, so values below 5e-7 print as `0.000000`. Quantities print as plain numbers in base units with no suffix: `Distance` in metres, `Angle` in radians, `Duration` in seconds, `Epoch` as seconds since J2000 (`Epoch("2026-01-01T00:00:00Z")` prints `820411200.000000`).
* **`LoadGroundStations(path)`:** a file whose first non-blank character is `[` or `{` is read as JSON: an array of station objects, or an object whose first array member holds them. Each object needs `latitude` and `longitude` (degrees) and may give `altitude` (metres, default 0) and `min_elevation` (degrees, default 10); other keys are ignored. Malformed JSON stops with `Runtime error: <path>: invalid ground-station JSON (...)`. Any other file is read as lines `lat,lon,alt,minel` (comma or space separated). A missing file stops with `Runtime error: cannot open <path>`.
* **Keplerian eccentricity:** an `e` known only at run time is checked; `e < 0` or `e >= 1` stops with `Runtime error: Keplerian eccentricity e must satisfy 0 <= e < 1 at line L, col C`.
* **TimeGrid:** start and step known only at run time are checked: a step of zero or less, or a start not earlier than the end, stops with a runtime error.
* **Evaluation order:** left to right for arguments and operands.
* **`WalkerDelta` orbits:** the runtime builds every orbit with eccentricity e = 0.001 (`runtime/vyoma_rt.c`, `walker_delta`), not a circular orbit, so the altitude varies by about a·e around the requested value (about ±6.9 km at `alt: 500.0km`).
* **Memory:** arrays, matrix results and tabulation buffers are heap-allocated and freed after their last use (MLIR ownership-based buffer deallocation, run before LLVM lowering), so a long sweep that calls `inverse()` at every step runs in constant memory.

## 11. Grammar summary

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

sweep_stmt  := 'sweep' '(' axis (',' axis)* ')' block
             | 'sweep' 'over' '(' axis ')' block
             | 'sweep' '(' axis (',' axis)* ')' 'over' '(' axis ')' block
axis        := IDENT 'in' expr
when_stmt   := 'when' '(' expr ')' block

type        := 'Int' | 'Double' | 'Boolean' | 'String' | 'Void'
             | 'Distance' | 'Angle' | 'Duration' | 'Epoch' | 'TimeGrid'
             | 'Frame' | 'Orbit' | 'FOV' | 'Sensor' | 'AttitudeLaw'
             | 'Satellite' | 'GroundStation' | 'Target'
             | 'Constellation' | 'GroundNetwork'
             | 'Array' '<' type '>'
             | 'SpatialVector' '<' 'Frame' '::' IDENT '>'

primary     := INT_LIT | DOUBLE_LIT | STRING_LIT
             | DISTANCE_LIT | ANGLE_LIT | DURATION_LIT
             | 'true' | 'false'
             | IDENT
             | scoped_name                          # Frame::ECI, FOV::Circular
             | type '(' [args] ')'                  # Epoch("..."), Array<Double>(100, 0.0)
             | type '{' field (',' field)* '}'      # Satellite { orbit: o }
             | '[' [expr (',' expr)*] ']'           # array, Constellation or GroundNetwork literal
             | '(' expr ')'
scoped_name := type '::' IDENT
args        := arg (',' arg)*
arg         := [IDENT ':'] expr                     # positional or named
field       := IDENT ':' expr
```

Expression operators and their precedence are in §6. Only `Frame::X` is accepted inside `SpatialVector<...>`; the whitepaper's bare `SpatialVector<Frame>` is notation. `step` is a keyword but may also be a named-argument label (`propagate(..., step: 60s)`). The grammar has no shift/reduce conflicts (`%expect 0`). Points where the grammar decides by one token:

| Situation | Resolution |
|---|---|
| `Epoch start = ...` (declaration) vs `Epoch("...")` (constructor) | Both begin with `type`; `IDENT` next means a declaration, `(` or `{` an expression |
| `Foo<Bar>(...)` vs `a < b` | Only type keywords take `<` as a generic, and type names are keywords |
| `x - 5` vs `-5` | Unary minus is an operator; the lexer never folds `-` into a literal |
| `{` as a block vs a block initialiser | A block initialiser always follows a `type` token |

## 12. Diagnostics

Every diagnostic has the form `line:col: message` on stderr, and the compiler continues after it. Each phase ends with `N lexical error(s)`, `N syntax error(s)` or `N semantic error(s)` and exit status 1. A lexical or syntax error stops the compiler before semantic analysis. The parser and the checker stop after 50 errors.

**Lexical errors:** unknown character (`@`, `#`, `$`), unterminated string, unterminated block comment, unknown unit suffix (`120.0kg`), integer or floating number out of range (`99999999999999999999`, `1e999`), bad escape (`"\q"`). Each gives one message and the lexer passes a placeholder token on, so no syntax error follows; a non-ASCII character (one UTF-8 sequence) is one `unknown character` error.

**Syntax errors** use bison's verbose text; `expecting ...` appears only when at most four tokens are valid. Recovery resynchronises on `;` and `}`.

| Error | Example | Message |
|---|---|---|
| Unexpected token | `Distance = 5km;` | `1:10: syntax error, unexpected =, expecting identifier or :: or ( or {` |
| Missing `;` | `Int x = 5` then a new statement | `syntax error, unexpected Int` |
| Unclosed `{` or `[` | | `syntax error, unexpected end of file` (the opener's position is not shown) |
| Unclosed `(` | `Int x = (5;` | `1:11: syntax error, unexpected ;` (the next token that cannot continue the expression) |
| Number then identifier | `Distance d = 500.0 km;` | `1:20: syntax error, unexpected identifier` |
| Bad `sweep` header | `sweep (s fleet) over ...` | `syntax error, unexpected identifier` |
| `a to b` without `step` | | `syntax error, unexpected ;` |

**Semantic errors** point at the start of the offending sub-expression (for a binary operator, the operator) and are printed sorted by line and column. Unary-operator errors report position `0:0` (`!5`, `-true`). An expression of type `Error` silences most follow-on messages; some cascades remain (an unknown frame in `SpatialVector<Frame::Foo> v = SpatialVector<Frame::Foo>(...)` is reported three times). A variable whose initialiser failed is still declared with its declared type.

The semantic test suite (`tests/run_semantic_tests.sh -b build/vyoma`) has a passing and a failing program for each rule area:

| Rule area | Passing coverage | Failing coverage |
|---|---|---|
| Names and declarations | `pass/01_basic_types.vy` | `fail/01_undeclared_identifier.vy`, `fail/02_redeclaration.vy` |
| Numeric and assignment types | `pass/01_basic_types.vy` | `fail/09_type_mismatch.vy` |
| Boolean and comparison expressions | `pass/07_arrays_and_operators.vy` | `fail/10_boolean_arithmetic.vy` |
| Quantities and temporal arithmetic | `pass/02_units_and_time.vy`, `pass/07_arrays_and_operators.vy` | `fail/03_epoch_plus_epoch.vy`, `fail/11_quantity_mismatch.vy` |
| Time-grid validation | `pass/05_sweep_when.vy` | `fail/08_invalid_timegrid.vy` |
| Arrays and indexing | `pass/06_collections.vy`, `pass/07_arrays_and_operators.vy` | `fail/12_bad_index.vy`, `fail/13_array_type_mismatch.vy` |
| Domain constructors and initializers | `pass/03_domain_constructors.vy` | `fail/04_missing_domain_field.vy` |
| Spatial-vector frames and operations | `pass/04_spatial_vectors.vy`, `pass/08_domain_methods.vy`, `pass/09_remaining_domain_rules.vy` | `fail/05_frame_mismatch.vy` |
| Domain methods and constructors | `pass/08_domain_methods.vy`, `pass/09_remaining_domain_rules.vy` | covered by frame and type failures |
| Read-only domain attributes | `pass/03_domain_constructors.vy` | `fail/14_readonly_attribute.vy`, `fail/15_readonly_collection.vy` |
| Domain constant constraints and epoch validation | `pass/09_remaining_domain_rules.vy` | `fail/18_invalid_constant_domain_values.vy`, `fail/19_invalid_epoch.vy`, `fail/44_int_overflow_constant.vy` |
| Printable values | `pass/05_sweep_when.vy` | `fail/20_invalid_print.vy` |
| Void declarations and constant diagnostics | — | `fail/21_void_variable.vy`, `fail/22_constant_division_by_zero.vy` |
| Calendar and time-grid boundaries | `pass/10_leap_day.vy` | `fail/23_invalid_calendar_dates.vy`, `fail/26_timegrid_boundaries.vy` |
| Matrix element-type validation, static shapes | `pass/16_frames_labels_matrices.vy` | `fail/25_matrix_element_type.vy`, `fail/43_matrix_shape.vy` |
| Constant modulo by zero | — | `fail/27_constant_modulo_by_zero.vy` |
| Frames: CartesianState, cross product, ENU, Body, every `in_frame` pair, `label` reads | `pass/13_enu_in_frame.vy`, `pass/16_frames_labels_matrices.vy` | `fail/28_cartesian_state_frame.vy`, `fail/29_cross_frame_mismatch.vy`, `fail/33_enu_bad_arguments.vy`, `fail/34_body_frame_out_of_scope.vy`, `fail/42_label_read_only.vy` |
| Sensor attributes | `pass/11_sensor_attributes.vy` | `fail/31_sensor_bad_attribute.vy`, `fail/32_sensor_boresight_frame.vy` |
| `print` arguments | — | `fail/30_print_no_arguments.vy` |
| Mixed ground network | `pass/12_mixed_ground_network.vy` | — |
| `sweep` and `when` | `pass/05_sweep_when.vy` | `fail/06_when_outside_sweep.vy`, `fail/16_sweep_axis_write.vy`, `fail/17_sweep_outer_write.vy` |
| Assignment target validation | — | `fail/07_invalid_assignment.vy` |

The checker also annotates the AST with constant values, purity, read-only paths and sweep dependency masks, which AST optimization and code generation use. `--dump-typed-ast` prints the annotated tree and `--dump-optimized-ast` the tree after AST optimization.

## 13. Known limitations

| ID | Limitation |
|---|---|
| K1 | Propagation is two-body Kepler, as in the whitepaper's §3 example (I12). `orbit_prep` is described in `Vyoma.td` as also computing J2 secular rates, but no J2 kernel exists; `LoadTLE` loads orbital elements only |
| K2 | Earth rotation follows the IAU-76/FK5 reduction (IAU-1976 precession, IAU-1980 nutation, GMST and the equation of the equinoxes). Earth orientation data (polar motion, UT1-UTC) is applied only when an EOP file is given (`--eop` or `VYOMA_EOP_FILE`, section 10); the epoch is used as TT. Against GMAT the largest ECEF difference over 24 h is 0.061 to 0.18 km without the file and 1.0 m with GMAT's file. |
| K3 | `Epoch` precision: f64 seconds since J2000 resolve about 1e-7 s at +30 years |
| K4 | No `Frame::Body` conversions. `FOV::Rectangular(azimuth:, elevation:)` is accepted and compiles, so rectangular FOV is supported (I13 narrows I12) |
| K5 | Not checked by the checker: matrix dimensions whose shape is not known at compile time (a matrix variable that is reassigned, has a row assigned, or is passed to a function is checked at run time only), which `Orbit` variant an attribute belongs to, unknown `AttitudeLaw::` members, and `[]` without a target type |
| K6 | Calendar dates use the proleptic Gregorian calendar in UTC with no leap seconds; `Epoch` is seconds since 2000-01-01T12:00:00Z |
