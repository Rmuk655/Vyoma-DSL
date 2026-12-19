# 9. Conclusions and Lessons Learned
Author: Praneeth Kodavati

## 9.1 What was built

The project produced a complete compiler for Vyoma, from source text to native
executables. Each phase is a separate component with its own tests.

| Phase | Result |
|---|---|
| Lexer | flex scanner with unit literals (`500.0km`, `10deg`, `5s`), a suffix lookup table for units and `line:col` error messages |
| Parser | bison grammar (C skeleton, compiled as C++) that builds an AST of raw-pointer node classes, with error recovery at statement level |
| Semantic checker | scoped symbol table and type checker for units, frames, domain constructors and attributes, built-in calls, and sweep safety (read-only assets, no writes to outer variables) |
| AST optimizer | constant and unit folding, constant propagation, algebraic simplification, dead-code removal, and annotations for the back end: purity, axis dependencies, reductions and orbit hints |
| MLIR generation | a walk over the AST that emits the custom `vyoma` dialect together with the standard `arith`, `memref` and `func` dialects |
| Dialect and passes | the `vyoma` dialect (defined in `Vyoma.td`) and the domain passes O1 to O8, plus predictive step skipping and visibility pruning |
| Lowering | `SweepToLoops` turns sweeps into `scf` loops, `VyomaToStd` lowers the domain operations to standard dialects, and a final conversion reaches the LLVM dialect |
| Runtime | `runtime/vyoma_rt.c`: printing, epoch parsing, TLE and ground-station loading, the Kepler equation solver, Walker-delta constellations, matrix operations and run-time checks (array bounds, matrix dimensions, Cartesian states) |
| Driver and binaries | the `vyoma` driver runs the whole chain (`vyoma-opt`, `mlir-translate`, `clang`) and produces a native binary; `-O0`/`-O1`/`-O2`, `--no-domain-opts`, `--parallel` and the `--emit-*` options expose each stage |

The whitepaper examples §3.1 to §3.5 (ground access, constellation coverage,
conjunction screening, eclipse test and orbit maneuver) are in `examples/`. Each
compiles to a native binary, and its output matches the expected output in
`demos/` at `-O0`, `-O1`, `-O2` and with `--no-domain-opts`
(`bash demos/run.sh`). The whitepaper's `...` placeholders were filled with
the position built-ins `s.position(t)` and `g.position()`.

## 9.2 Measured results

`bench/results.md` records a benchmark of compiler-built binaries: 8
satellites by 8 stations by 8641 epochs at 10-second steps, with Clang `-O2`
for every configuration. Every run produced identical output. Median wall
times:

| Configuration | Median ms | Speed-up vs V0 |
|---|---:|---:|
| V0: canonicalization only | 151.444 | 1.00× |
| V1: orbit split (O3), slot promotion, CSE, sweep scheduling (O1) | 149.777 | 1.01× |
| V2: V1 plus per-axis tabulation (O2) | 143.241 | 1.06× |
| V3: V2 plus elevation strength reduction (O4) | 139.171 | 1.09× |
| V3 plus predictive step skipping | 42.853 | 3.53× |
| driver `-O0` | 150.651 | 1.01× |
| driver `-O2` | 37.138 | 4.08× |

The full `-O2` pipeline is 4.06 times faster than `-O0` on this workload.
Predictive step skipping gives the largest single gain, 3.25 times over V3:
instrumented binaries evaluated 553,024 elevation tests without it and 137,090
with it, 75.2% fewer. The other passes give modest gains here, because process
startup and printing take a large part of each run. The numbers apply to the
measured machine and workload. `bash bench/run.sh --compiler build-backend/vyoma`
repeats the measurement.

Section 9.3 compares Vyoma with NASA GMAT on the same scenarios.

## 9.3 Comparison with NASA GMAT

GMAT (General Mission Analysis Tool) is NASA's open-source mission design
system: a GUI, a scripting language and a C++ engine for force modelling,
numerical integration, maneuver design, targeting, optimization and
estimation. Ground contact is computed by a `ContactLocator` resource, which
finds contact windows by root-finding on the propagated ephemeris. GMAT is a
reference tool for the kind of analysis Vyoma targets, so we compared the two
on the part they share: two-body propagation and ground-station access. Mission
design, which only GMAT does, is not compared.

All numbers below were measured on one machine on 2026-11-20. The detailed
write-up is `docs/gmat-comparison.md`; the GMAT install, the scenario
generators and the raw results (`results.json`, `accuracy.json`) are in the
`gmat/` folder, which is excluded from git because the GMAT install is 701 MB.

### 9.3.1 Method

| Item | Setting |
|---|---|
| Machine | WSL2 (Linux 6.18, glibc 2.39), Intel Core i7-13700H, 20 logical CPUs; both tools single-threaded |
| GMAT | R2025a, Linux build, run headless with `GmatConsole-R2025a --run <script>` |
| Vyoma | branch `feature/vyoma-mlir-codegen` at `dee9dbe`, `vyoma -O2`, clang 21 and MLIR 21 |
| Physics in GMAT | point-mass Earth (gravity degree 0, order 0), no drag, no solar radiation pressure, no third bodies; RungeKutta89, accuracy 1e-13 |
| Constants | `Earth.Mu = 398600.4418 km^3/s^2`, equatorial radius 6378.137 km, flattening 1/298.257223563 (same as Vyoma) |
| Stations | on the ellipsoid with geodetic latitude; no light-time delay, aberration or refraction |
| Access in GMAT | one `ContactLocator` per satellite, all stations as observers, step equal to the Vyoma step |
| Epochs | Vyoma orbit elements are defined at J2000. GMAT gets the true anomaly at the window start in `EarthMJ2000Eq` and the epoch J2000 + t, where t is Vyoma's epoch value, so both tools use the same elapsed time (with the Gregorian calendar this is also the real UTC date) |
| Timing | Vyoma compile and run measured separately, 5 repetitions, median. GMAT whole process, 3 repetitions, median. GMAT's empty-mission start-up time is 0.42 s |

GMAT was set up with a non-default point-mass model so that both tools solve
the same physical problem. This makes the comparison fair on physics but uses
only a small part of GMAT.

Five scenarios were run:

| Scenario | Satellites × stations × time steps | Window and step | Source |
|---|---|---|---|
| 01 ground access | 1 × 1 × 1441 | 24 h, 60 s | `examples/01_ground_access.vy` |
| 02 constellation coverage | 2 × 2 × 2881 | 24 h, 30 s; elevation ≥ 20° and range ≤ 2000 km | `examples/02_constellation_coverage.vy` |
| small | 8 × 5 × 361 | 6 h, 60 s | Walker constellation, 550 km, 53°, 10° mask |
| medium | 24 × 5 × 1441 | 24 h, 60 s | same constellation family |
| large | 100 × 10 × 8641 | 24 h, 10 s | same constellation family |

In scenario 02 the 20° mask already implies the 2000 km range limit at this
altitude, and the sensor and attitude declarations of the example do not
change the result.

### 9.3.2 Program size

Lines are non-blank, non-comment lines. GMAT requires one statement per line,
and its scripts were generated.

| Scenario | Vyoma lines | GMAT lines | Vyoma tokens | GMAT tokens |
|---|---:|---:|---:|---:|
| 01 ground access | 16 | 52 | 217 | 211 |
| 02 coverage | 22 | 79 | 349 | 324 |
| small 8 × 5 | 18 | 214 | 304 | 938 |
| medium 24 × 5 | 18 | 502 | 304 | 2250 |
| large 100 × 10 | 23 | 1915 | 444 | 9657 |

For one satellite and one station the token counts are about equal: Vyoma
saves lines, not tokens. About 30 GMAT lines are fixed set-up (force model,
propagator, Earth constants). The gap grows with scale because GMAT needs one
spacecraft block, one locator and one station block per object, while a Vyoma
program uses `WalkerDelta(...)`, a station list and one `sweep` whatever the
number of objects. The large scenario is 23 lines of Vyoma and 1915 lines of
GMAT.

### 9.3.3 Run time

Median seconds:

| Scenario | Vyoma compile | Vyoma run | Vyoma total | GMAT total | GMAT run phase | GMAT total / Vyoma total |
|---|---:|---:|---:|---:|---:|---:|
| 01 | 1.494 | 0.0034 | 1.50 | 3.14 | 0.48 | 2.1 |
| 02 | 1.497 | 0.0107 | 1.51 | 5.74 | 1.24 | 3.8 |
| small | 1.544 | 0.0133 | 1.56 | 13.80 | 2.81 | 8.9 |
| medium | 1.595 | 0.135 | 1.73 | 56.54 | 30.80 | 32.7 |
| large | 1.482 | 6.650 | 8.13 | 313.41 | 252.46 | 38.5 |

"GMAT run phase" is GMAT's own "Total Run Time" line. Vyoma's compile time is
a fixed cost of about 1.5 s (front end, MLIR passes, clang), and the compiled
binary runs in milliseconds for the two examples. In GMAT the time outside the
run phase grows with the number of objects: 2.7 s for scenario 01, 11.0 s
(small), 25.7 s (medium) and 61.0 s (large). This time goes to parsing the
script and building objects. Comparing only the run phases (Vyoma binary
against the GMAT run line) gives a ratio of about 38× to 230×.

The two tools do not do equal work. GMAT integrates numerically with RK89 and
locates window edges to about a millisecond by root-finding. Vyoma evaluates
the closed-form Kepler solution at each grid point and reports samples, so its
window edges are only as precise as the time step. Part of the speed
difference is therefore less work, not faster code for the same work. Vyoma's
compiler is fast here because the problem (two-body motion on a fixed grid)
has a closed form that the compiler can exploit with the passes of section 6.

### 9.3.4 Agreement of results

Propagated position of satellite 1, 1441 samples over 24 h at 60 s:

| Epoch | Max ECI difference | Max ECEF difference, no EOP file | Max ECEF difference, with EOP file |
|---|---:|---:|---:|
| J2000 (2000-01-01 12:00) | 0.99 m | 0.18 km | 0.0010 km |
| `2026-10-01` | 0.99 m | 0.061 km | 0.0010 km |

Inertial positions agree to about 1 m after 24 h, so Vyoma's Kepler solver and
constants match GMAT's integrator. Both tools apply the IAU-76/FK5 reduction.
Without an Earth orientation (EOP) file the Earth-fixed gap is UT1−UTC (+0.355 s
at J2000, 0.18 km of Earth rotation at 7000 km) and polar motion, which GMAT
applies. Given GMAT's IERS file (`vyoma --eop <file>` or `VYOMA_EOP_FILE`),
Vyoma applies both and the gap falls to 1.0 m, the same as the inertial gap.
These rows were measured on 2026-12-19. Before the frame fix Vyoma rotated
by GMST only and the gaps were 0.34 km at J2000 and 45.7 km at the 2026 epoch,
the missing precession (section 9.3.7).

Access windows (GMAT windows clipped to the scenario span):

| Case | Vyoma passes / GMAT windows | First visible Vyoma sample minus GMAT start (s) | GMAT stop minus last Vyoma sample (s) | Visible time Vyoma / GMAT (s) |
|---|---|---|---|---|
| 01, J2000 epoch, 1 s step | 3 / 3 | 0.00 to 0.66 | 0.36 to 0.97 | 1209 / 1209.2 |
| 01, example epoch, 60 s step | 2 / 2 | 29.7 to 48.1 | 28.8 to 60.0 | 960 / 1006.6 |
| 02, J2000 epoch, 30 s step | 7 / 10 (4 matched) | 4.7 to 24.9 | 1.8 to 19.5 | 3810 / 3774.4 |
| 02, example epoch, 30 s step | 7 / 10 (4 matched) | 0.2 to 10.8 | 4.8 to 26.9 | 3630 / 3600.0 |
| large 100 × 10, J2000 | | | | 1,661,010 / 1,660,993 (0.001 %) |
| medium 24 × 5, J2000 | | | | 199,260 / 199,253 (0.003 %) |
| small 8 × 5, J2000 | | | | 16,320 / 16,126 (1.2 %) |

With a 1 s step every window edge of scenario 01 agrees with GMAT to within
one step, which is the best a sampled edge can do. Slant range on the 464
common samples differs by at most 165.6 m. In scenario 02, Vyoma prints
visible samples without the satellite and station names, so overlapping passes
of different pairs merge and only 4 windows can be matched one to one. At
the example epoch every edge agrees within one step (example-epoch rows
measured on 2026-12-19; before the calendar and frame fixes a pass could start
up to 5.6 s earlier in Vyoma than in GMAT). For the benchmarks (epoch
J2000, no frame offset) the total visible time agrees to within 1.2 %; Vyoma's
visible time is the number of visible samples times the step, so step
quantization is the likely cause of the 1.2 % in the smallest case. That case
was not investigated further.

Until 2026-12 Vyoma read dates with a simplified calendar of 30-day months
(`vy_epoch_parse` in `runtime/vyoma_rt.c`): `2026-10-01T00:00:00Z` landed 3.74
days early, so a GMAT run at the real date found 2 passes, the first 20,910 s
after the window start, while Vyoma reported 3 passes, the first at 0 s. Dates
now use the Gregorian calendar, and at the real 2026-10-01 both tools find the
same 2 passes (the example-epoch row above).

### 9.3.5 Errors found before the program runs

Each Vyoma program is example 01 with one seeded mistake. Each GMAT script is
scenario 01 with the closest equivalent change. GMAT has no unit types, no
frame types and no sweep construct, so cases 1, 2 and 5 are analogues.

| # | Mistake | Vyoma | GMAT |
|---|---|---|---|
| 1 | add kilometres to seconds | compile error: `cannot apply operator to mismatched units 'Distance' and 'Duration'` | accepted; runs, exit 0 |
| 2 | ECI value assigned to an ECEF variable | compile error: `cannot initialize variable 'sat_pos' of type 'SpatialVector<Frame::ECEF>' with value of type 'SpatialVector<Frame::ECI>'` | accepted; runs, exit 0 |
| 3 | misspelled variable | compile error: `use of undeclared identifier 'slant_rnge'` | error when the script loads; nothing runs |
| 4 | wrong argument type | compile error: `first argument to elevation() must be GroundStation or Target` | error at initialization, before propagation |
| 5 | change an asset inside a sweep | compile error: `cannot assign to read-only variable 's'` | allowed by design; runs, exit 0 |
| 6 | station latitude 94° | compile error: `field 'latitude' in GroundStation must be within -90deg and 90deg` | error when the script loads: latitude must be between −90 and 90 |

Vyoma reports all 6 mistakes at compile time with a line and column.
GMAT stops on 3 of 6 before the run and runs the other 3. The two mistakes
GMAT accepts silently, unit and frame mismatches, are the ones Vyoma's type
system was designed for (sections 3 and 5). For case 6 Vyoma checks constant
coordinates at compile time; a computed latitude, or one read by
`LoadGroundStations`, is checked when the program runs.

### 9.3.6 Deployment

| Item | Vyoma | GMAT R2025a |
|---|---|---|
| What runs the scenario | a 30,800-byte native binary | the full install |
| Run-time dependencies | libc and libm | GMAT libraries, libstdc++, libc and GMAT data files |
| Download | not packaged | 422 MB archive |
| Size on disk | compiler 6.9 MB plus LLVM/MLIR 21 (1.6 GB development install on the test machine) | 701 MB (data 231 MB, binaries 158 MB, documents 154 MB, plugins 18 MB) |
| Toolchain needed on the target machine | only to compile, not to run | none beyond the install |

A compiled Vyoma program can be copied to another Linux machine and run with
nothing else installed. Building it needs LLVM and MLIR, which are larger than
GMAT's whole install.

### 9.3.7 Follow-up measurements

Four follow-up measurements checked the open questions of the first round.
Scripts are in `gmat/extra/` and the numbers in `gmat/extra/results_extra.json`.

**Time step explains the visible-time gap.** The small benchmark (8 satellites,
5 stations, 24 h) was rerun with three Vyoma steps against the same GMAT
`ContactLocator` result (38 windows, 16,125.8 s visible at every step):

| Vyoma step | Vyoma visible time (s) | Samples | Difference from GMAT |
|---|---:|---:|---:|
| 60 s | 16,320 | 272 | +1.204 % |
| 10 s | 16,120 | 1,612 | −0.036 % |
| 1 s | 16,125 | 16,125 | −0.005 % |

The number of Vyoma samples equals the number of grid points that fall inside
GMAT's windows (exactly at 60 s and 10 s, two off at 1 s). The 1.2 % difference
is therefore sampling at a coarse step, not a geometry error.

**Precession explained the Earth-fixed offset (before the frame fix).** For scenario 02 at a 2026 epoch,
Vyoma's inertial position agrees with GMAT's EarthMJ2000Eq to 0.001 km, and
its Earth-fixed position differs from GMAT's EarthFixed by 12.1 to 45.7 km.
GMAT's mean-of-date frame (MODEq) differs from MJ2000 by the same 45.7 km.
Rotating GMAT's MODEq position by GMST alone gives a position within 0.33 km
of GMAT's EarthFixed, and the fitted J2000-to-mean-of-date rotation is 0.374°
(residual 2.3 m). Applying that rotation to Vyoma's output also leaves
0.33 km. The missing precession is the whole 45.7 km; the remaining 0.33 km is
nutation, polar motion and UT1, the same size as the 0.34 km seen at J2000.
Vyoma now applies precession and nutation, and polar motion and UT1 when given
an EOP file (section 9.3.4).

**Effect of the two-body model.** The same orbits were propagated in GMAT
with richer force models and compared with Vyoma's two-body positions
(largest inertial difference):

| Orbit | GMAT force model | 1 h | 1 day | 3 days | 7 days |
|---|---|---:|---:|---:|---:|
| 7000 km, example 01 | point mass | 0.05 m | 0.99 m | 2.95 m | 6.9 m |
| 7000 km, example 01 | J2 only | 25.8 km | 477 km | 1,445 km | 3,336 km |
| 7000 km, example 01 | full model | 24.4 km | 464 km | 1,417 km | 3,320 km |
| 550 km, 53° Walker | point mass | 0.05 m | 0.99 m | 2.96 m | 6.9 m |
| 550 km, 53° Walker | J2 only | 49.7 km | 1,030 km | 3,074 km | 6,862 km |
| 550 km, 53° Walker | full model | 48.1 km | 1,015 km | 3,058 km | 6,942 km |

"Full model" is JGM-3 gravity to degree and order 20, Jacchia-Roberts drag,
Sun and Moon, and solar radiation pressure, with GMAT's default spacecraft
(850 kg, Cd 2.2, 15 m² drag area). With the same point-mass physics the two
tools agree to under 7 m after a week. J2 alone accounts for about 97 % of the
difference to the full model: in low Earth orbit the J2 nodal drift moves the
satellite hundreds of kilometres along its orbit within a day. In LEO a Vyoma
position is already 24 to 50 km from the J2 orbit after one hour, so Vyoma
results there hold only for short spans unless a J2 term is added. The force
model was not compared for the GPS-like orbit.

**A second scenario family.** A GPS-like constellation (24 satellites in 6
planes, a = 26,560 km, i = 55°, 5 stations, 7 days at a 60 s step, 10,081
steps) was written in both tools:

| Measure | Vyoma | GMAT |
|---|---:|---:|
| Lines / tokens | 18 / 304 | 502 / 2250 |
| Compile (median of 5) | 1.60 s | |
| Run (median of 5 for Vyoma, 3 for GMAT) | 0.91 s | 260.07 s total, 242.06 s run line |
| Visible time | 21,353,160 s | 21,349,595.6 s (1,130 windows) |

Visible time agrees to +0.017 %, and Vyoma is about 104× faster end to end.
The higher orbit moves slowly relative to the 60 s step, so the sampling
error is smaller than in LEO.

**A second machine.** GMAT ran the medium case on the IITH server (Xeon Silver
4210R) in 17.4 s, about 3.2× faster than on the laptop (56.5 s). The Vyoma
binaries built on the laptop need glibc 2.34/2.38 and did not run on the
server (glibc 2.31), and the server's GMAT window file did not match the
laptop's byte for byte (not investigated). The server timing is therefore
reported but not used in any ratio.

### 9.3.8 Summary

| Aspect | Better tool | Evidence |
|---|---|---|
| Checking units, frames and read-only assets before the run | Vyoma | 6 of 6 seeded mistakes at compile time; GMAT 3 of 6 |
| Program size for parameter sweeps | Vyoma | 18 to 23 lines against 214 to 1915 |
| Run time for sampled two-body access | Vyoma | 2.1× to 38.5× faster including a 1.5 s compile (104× for the 7-day GPS-like case); about 38× to 230× for the run phase |
| Size of the deployed program | Vyoma | 30.8 KB binary against a 701 MB install |
| Physical fidelity | GMAT | Vyoma is two-body only (477 to 1,030 km from a J2 orbit after one day in LEO); GMAT has harmonic gravity, drag, solar radiation pressure, third bodies, relativity |
| Frames and time | GMAT | full IAU-76/FK5 reduction, Earth orientation data, leap seconds, TAI/TT/TDB; Vyoma has the IAU-76/FK5 rotation and optional Earth orientation data (0.06 to 0.18 km without the file, 1.0 m with it) and no leap seconds |
| Event precision | GMAT | root-found window edges, light-time and aberration options, horizon masks; Vyoma edges are quantized to the step |
| Mission design | GMAT | maneuvers, targeters, optimizers, estimation; Vyoma has none |
| Input range validation | Tie | both reject a constant latitude of 94° and check loaded values |
| Tooling and qualification | GMAT | GUI, 3D views, plots, MATLAB and Python APIs, flight qualification; Vyoma has a golden-file test suite |

Vyoma is the better tool for what it was designed for: writing a short,
statically checked sweep over many satellites and stations and running it
quickly, over short time spans in low Earth orbit (section 9.3.7 gives the drift). GMAT is the better tool for anything that needs real orbital
fidelity or mission design. The comparison also found two Vyoma limitations
that the test suite did not catch: the missing precession and the
30-day-month calendar. The Python reference model used by the tests
(`tests/reference/vyoma_ref.py`) also rotated by GMST only and copied the
runtime's calendar rule, so the tests could not see either one. Both are
fixed (2026-12), and the reference model now follows the IAU-76/FK5 reduction
and the Gregorian calendar; section 3, §13 (K2 and K6) gives what remains.

### 9.3.9 Limits of this comparison

- Timings that enter a ratio come from one laptop; the server run covered
  GMAT only.
- Two scenario families (LEO Walker constellations over 24 h, and one
  GPS-like MEO constellation over 7 days).
- GMAT ran with a point-mass model that does not use most of its features, and
  it did more work per scenario (numerical integration, edge root-finding).
- The force-model runs used GMAT's default spacecraft properties, not
  measured ones, so the drag and radiation-pressure numbers are indicative.
- The GMAT scripts were generated by our own scripts; a GMAT expert might write
  shorter ones, for example with loops in the mission sequence. GMAT cannot
  report elevation from the mission sequence, so `ContactLocator` was the only
  practical way to compute access.

## 9.4 Changes from the whitepaper

The language changed in several places during implementation. The largest
change is the removal of `if`, `while`, `for`, `return` and user functions
(L20). Section 5 lists every change with its reason.

## 9.5 Lessons learned

**Language guru.** A small language is easier to design well than a large one.
Removing general control flow (L20) looked like a loss at first, but it made
the grammar smaller, removed whole groups of checker rules, and let `sweep`
and `when` carry the meaning that the optimizer needs. Writing every decision
into the evolution log, instead of rewriting the whitepaper, kept the
reference manual and the tests consistent.

**System architect.** The first plan was a parser without an AST, with the
checks done in grammar actions (I7). It was replaced five days later by an AST
(I10), because semantic analysis, AST optimization and MLIR generation each
need their own walk over the program. The early switch was cheap; a late one
would not have been. A second lesson came from the dialect: traits must state
the real memory effects. The field and index read operations were first marked
`Pure`, so CSE at `-O2` merged two reads of the same field across a write to
it. Declaring them as memory reads (`MemRead`) and the writes as `MemWrite`
fixed the bug. In MLIR an operation's traits are a promise to every pass.

**Project manager.** MLIR has a steep learning curve, and code generation had
only a short window after semantic analysis. The MLIR work therefore started
in parallel with semantic analysis: the Toy tutorial first, then a
hand-written `.mlir` file lowered to a running binary, then the generator.
This parallel track was what made the back end possible in time. Splitting
the checker rules by ID and owner also let several people work on the
semantic phase at once without conflicts.

**System integrator.** Each phase has its own test suite and its own expected
outputs, so a failure points to one component. The front-end suites run with
`make test`, and `make test-all` adds the pass, codegen, optimization and
regression suites and the demos.
A clean-clone build check confirms that the project builds and passes its
tests from a fresh checkout, without files that exist only in a developer's
tree. Keeping the driver as the single entry point, with
options to stop at each stage, made it easy to find where a wrong result
started.

**Tester.** Differential testing was the most productive method. Every program
should give the same output at `-O0` and `-O2`, so comparing the two outputs
needs no hand-written expected values. These comparisons found real optimizer
bugs that no single-level test showed. Each fixed bug became a regression
test. Failing tests are as important as passing ones: every semantic rule has
at least one program that must be rejected with the right message.

## 9.6 Future work

- **Parallel sweeps through OpenMP.** Pass O8 marks safe sweeps as
  `scf.parallel`, but the lowering turns `scf.parallel` into serial loops.
  Lowering it through the OpenMP dialect would use several cores.
- **Source positions in more run-time errors.** The array bounds error prints a
  line and column, but they come from the generated MLIR text, not from the
  `.vy` file (the driver prints the module without debug info before
  `vyoma-opt` re-parses it), and the other run-time errors (matrix
  dimensions, Cartesian states, file loading) have no position.
- **Perturbations beyond two-body motion.** Propagation is two-body Kepler.
  Secular J2 rates are the natural next step; they would be new entries
  in the `orbit_prep` constants.
- **Body frame.** Attitude geometry in the `Body` frame would allow sensor
  footprint tests, not only range and elevation tests.
- **User control of the schedule.** Loop order and data layout are chosen
  only through driver flags; a program cannot choose them itself.
- **Structure-of-arrays layout (whitepaper §4.4).** Storing orbital elements
  and station positions as separate arrays would make the inner loops easier
  to vectorize.
