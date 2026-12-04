# 1. Introduction
Author: Praneeth Kodavati

## 1.1 The problem

Satellite and space-system analysis asks a small set of questions again and
again. Where is each satellite at a given time? Which ground stations can see
it, and for how long? Which targets does a constellation cover in a day? Do two
objects come too close? Answering them means propagating orbits, converting
positions between reference frames and testing geometric conditions over a
grid of satellites, stations and time steps.

Today this work is usually written in general-purpose languages such as Python,
C++ or MATLAB. In that code a distance is just a `double`, so nothing stops a
program from adding kilometres to metres, or seconds to metres. A position is
just three numbers, so nothing stops it from subtracting an Earth-fixed vector
from an inertial one. These mistakes compile, run and give plausible but wrong
answers. The loops over satellites, stations and time are also written by hand,
so the programmer must hoist invariant work out of them and order them for
speed. A general-purpose compiler cannot do this, because it does not know that
an orbit does not depend on the ground station.

## 1.2 What Vyoma is

Vyoma is a domain-specific language for this kind of analysis. Its main
features are:

- **Physical units in the type system.** Literals such as `500.0km`, `10deg`,
  `5s` and `2.0days` have the types `Distance`, `Angle` and `Duration`.
  `Epoch` is a point in time. The type checker rejects operations that mix
  dimensions, such as a distance plus a duration or the sum of two epochs.
- **Frame-tagged vectors.** A position has a type such as
  `SpatialVector<Frame::ECI>` or `SpatialVector<Frame::ECEF>`. Vectors in
  different frames cannot be combined until one is converted with `in_frame`.
- **Domain types.** `Orbit`, `Satellite`, `GroundStation`, `Target`, `Sensor`,
  `Constellation` and `GroundNetwork` are built into the language, with
  constructors such as `Keplerian(...)`, `CartesianState(...)` and
  `LoadTLE(...)`, and methods such as `position`, `elevation` and `distance`.
- **The `sweep` statement.** One statement iterates over satellites, stations
  and a `TimeGrid`, and `when` filters the iterations. Assets are read-only
  inside a sweep, so its iterations are independent.

Propagation is two-body Kepler motion, with no perturbations. Attitude
geometry in the `Body` frame is out of scope. The execution schedule is
chosen only through driver flags (`-O0`/`-O1`/`-O2`, `--parallel`,
`--no-domain-opts`); a program cannot set its own loop order or data layout.

## 1.3 What the compiler does

The `vyoma` compiler takes a `.vy` source file to a native executable. A flex
lexer and a bison parser build an abstract syntax tree. A semantic checker
resolves names and checks types, units, frames, domain rules and sweep
safety, and reports every error with its line and column. An AST optimizer
folds constants and records facts for the back end, such as which sweep axes
each expression depends on.

The back end generates MLIR in a custom `vyoma` dialect, whose operations
express domain concepts such as propagation, frame conversion, elevation and
sweeps. Domain passes optimize this IR. Lowering passes turn it into the
standard MLIR dialects and then into the LLVM dialect. `mlir-translate`
produces LLVM IR, and `clang` compiles it and links it with a small C runtime
(`runtime/vyoma_rt.c`) for printing, TLE loading and run-time checks.

## 1.4 What makes Vyoma different

**An original domain language.** Vyoma is not a library on top of an existing
language. Units, frames, assets and sweeps are part of its syntax and type
system. The language has no general loops, branches or user functions:
repetition is a `sweep` and selection is a `when`. This keeps programs short
and makes their structure visible to the compiler.

**A strong semantic checker.** The checker enforces dimensional analysis on
every expression, frame agreement on every vector operation and domain rules
on every constructor (for example, required orbit elements and a valid
eccentricity). It also enforces sweep safety: no writes to assets or outer
variables inside a sweep. It recovers after each error, so one run reports all
of them.

**A custom MLIR dialect with domain passes.** The `vyoma` dialect keeps the
meaning of the program that a general-purpose IR would lose. Eight domain
passes, O1 to O8, use it: sweep scheduling and hoisting (O1), per-axis
tabulation (O2), splitting propagation into a per-satellite part and a
per-time part (O3), elevation strength reduction (O4), Kepler solver
specialization (O5), slot promotion with the standard canonicalization and
CSE pipeline (O6), constant `when` guard folding and loop unswitching of `when` guards (O7) and parallel sweeps
(O8). Two further passes implement the whitepaper's predictive step skipping
and visibility pruning.

**Lowering to LLVM and native binaries.** The optimized dialect is lowered
through the standard MLIR dialects to LLVM, so the output is an ordinary native
program linked with `runtime/vyoma_rt.c`. The same source gives the same
output at `-O0` and `-O2`, and the domain passes make the optimized binary
faster (section 9 gives the measured numbers).

## 1.5 How to read this report

Section 2 is a tutorial: it introduces the language through short programs
that compile and run, and it is the best place to start. Section 3 is the
reference manual. Section 4 is the project plan, and section 5 records how the
language changed from the whitepaper. Section 6 describes the compiler
architecture, including the dialect and the passes. Section 7 covers the
development environment, and section 8 the test plan and test suites.
Section 9 gives the conclusions and lessons learned, and section 10 lists the
source code.

## 1.6 Team

Team CGPA (declared as the course asks): max 9.35, min 7.00, average 8.44.
