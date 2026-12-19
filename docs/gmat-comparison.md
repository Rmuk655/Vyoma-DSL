# Vyoma compared with NASA GMAT

All numbers below were measured on one machine on 2026-11-20, except the position probes and the example-epoch access rows of section 3, which were measured again on 2026-12-19 after the calendar and Earth-rotation fixes. Raw data: `gmat/results.json`
(timings, accuracy, LOC). Scenario files: `gmat/scenarios/`. Error programs: `gmat/errors/`.

## What each tool is

**GMAT** (General Mission Analysis Tool, R2025a) is NASA's open-source mission design system:
a GUI plus a scripting language and a C++ engine. It covers force modelling, numerical
integration, maneuver design, targeting and optimization, estimation and visualization.
Ground access is computed with a `ContactLocator` resource that finds contact windows
by root-finding on the propagated ephemeris.

**Vyoma** is a small domain-specific language for satellite and ground-station analysis.
A program declares orbits, satellites, ground stations and a time grid, then runs a `sweep`
over satellites, stations and time. The compiler type-checks units and reference frames
(ECI, ECEF), lowers the program through a `vyoma` MLIR dialect to LLVM IR, and produces a
native binary. Propagation is two-body Kepler only.

The two tools solve overlapping but different problems. This document compares only the
overlap: two-body propagation plus ground-station access. It does not compare mission design.

## Method

Machine: WSL2 (Linux 6.18, glibc 2.39), Intel Core i7-13700H, 20 logical CPUs. Both tools ran
single-threaded. Vyoma binaries and the GMAT install used for timing sit on the Linux
filesystem (`~/gmatwork`, `/tmp/vy`); `gmat/GMAT-R2025a` is a byte copy of that install.

Versions: GMAT R2025a, `gmat-ubuntu-x64-R2025a.tar.gz` from SourceForge, run headless with
`GmatConsole-R2025a --run <abs path>`. Vyoma: branch `feature/vyoma-mlir-codegen` at `dee9dbe`
plus working tree, `build-backend/vyoma -O2 -o <bin> <file.vy>`, clang-21 and MLIR 21.

Physics matched in GMAT: point-mass Earth (degree 0, order 0 gravity), no drag, no SRP,
no third bodies, RungeKutta89 with accuracy 1e-13; `Earth.Mu = 398600.4418 km^3/s^2`,
equatorial radius 6378.137 km, flattening 1/298.257223563; ground stations on the ellipsoid
with geodetic latitude; no light-time delay, no aberration, no refraction.

Access method in GMAT: `ContactLocator`, one per satellite, all stations as observers,
`IntervalStepSize` equal to the Vyoma step. GMAT has no elevation parameter that can be
reported from the mission sequence, so a report-in-a-loop version is not possible; the
locator is the only practical route. `ReportFormat = AzimuthElevationRangeReport` gives
sampled elevation and range and was used for range comparisons.

Equal scenario definition:

- Orbit elements in Vyoma are defined at J2000 (`t0 = 0`). The generator advances the mean
  anomaly to the window start and gives GMAT that true anomaly in `EarthMJ2000Eq`.
- GMAT's epoch is the real UTC instant J2000 + t, where t is the Vyoma epoch value. This
  matches the elapsed time and Earth rotation angle Vyoma uses (see the calendar and frame note below).
- Scenarios: (a) `examples/01_ground_access.vy` (one satellite, one station, 24 h, 60 s);
  (b) `examples/02_constellation_coverage.vy` (two satellites, two sites, 24 h, 30 s, elevation
  >= 20 deg and range <= 2000 km; at this altitude the 20 deg mask already implies the range
  limit, and the sensor and attitude fields of the example do not affect the result);
  (c) three scaled benchmarks, Walker constellation at 550 km, 53 deg, 10 deg mask, window
  starts at J2000: small 8 sats x 5 stations x 361 steps (6 h, 60 s), medium 24 x 5 x 1441
  (24 h, 60 s), large 100 x 10 x 8641 (24 h, 10 s).
- Timing: Vyoma compile and run measured separately, 5 repetitions each, median reported.
  GMAT whole console process wall time, 3 repetitions,
  median reported; GMAT's own "Total Run Time" line is listed separately.
  The empty-mission GMAT start-up floor is 0.42 s (median of 3).

### Calendar and Earth-fixed frame

Until 2026-12 `vy_epoch_parse` used 30-day months, so `2026-10-01T00:00:00Z` landed 3.74 days
early, and the ECI to ECEF rotation used GMST only. Both are fixed: dates use the proleptic
Gregorian calendar in UTC, and `vy_frame_matrix` (`runtime/vyoma_rt.c`) applies the IAU-76/FK5
reduction (IAU-1976 precession, IAU-1980 nutation, IAU-1982 GMST and the equation of the
equinoxes). Without an Earth orientation file Vyoma uses its epoch value as both UT1 and TT
and applies no polar motion. With an IERS file (`--eop <file>` or `VYOMA_EOP_FILE`) it also
applies UT1-UTC and polar motion (xp, yp), as GMAT does (section 3).

## Results

### 1. Program size (non-blank, non-comment lines; tokens)

| Scenario | Vyoma lines | GMAT lines | Vyoma tokens | GMAT tokens |
|---|---:|---:|---:|---:|
| 01 ground access | 16 | 52 | 217 | 211 |
| 02 coverage | 22 | 79 | 349 | 324 |
| small 8 x 5 | 18 | 214 | 304 | 938 |
| medium 24 x 5 | 18 | 502 | 304 | 2250 |
| large 100 x 10 | 23 | 1915 | 444 | 9657 |

GMAT scripts here are generated, one statement per line, as GMAT requires. Fixed GMAT
boilerplate (force model, propagator, Earth constants) is about 30 lines. For the single
satellite and station scenarios the token counts are equal: Vyoma saves lines, not tokens.
The gap opens with scale: GMAT needs one spacecraft, one locator and one station block
per object, while Vyoma uses `WalkerDelta(...)`, a station list and one `sweep`. Example 02's
Vyoma source also carries sensor and attitude declarations the GMAT version omits.

### 2. Runtime (median seconds)

| Scenario | Sat x stn x steps | Vyoma compile | Vyoma run | Vyoma total | GMAT total | GMAT "run" line | GMAT / Vyoma total |
|---|---|---:|---:|---:|---:|---:|---:|
| 01 | 1 x 1 x 1441 | 1.494 | 0.0034 | 1.50 | 3.14 | 0.48 | 2.1 |
| 02 | 2 x 2 x 2881 | 1.497 | 0.0107 | 1.51 | 5.74 | 1.24 | 3.8 |
| small | 8 x 5 x 361 | 1.544 | 0.0133 | 1.56 | 13.80 | 2.81 | 8.9 |
| medium | 24 x 5 x 1441 | 1.595 | 0.135 | 1.73 | 56.54 | 30.80 | 32.7 |
| large | 100 x 10 x 8641 | 1.482 | 6.650 | 8.13 | 313.41 | 252.46 | 38.5 |

Vyoma compile time is a fixed cost of about 1.5 s (front end, MLIR, `clang`). The run time
of the produced binary is milliseconds for the examples. GMAT spends a growing share outside
the propagation: total minus the "run" line is 2.7 s (01), 11.0 s (small), 25.7 s (medium) and
61.0 s (large), which is script interpretation and object initialization, not the run itself.
Comparing run phases only (Vyoma binary vs GMAT run line) gives roughly 38x to 230x.

These are not equal amounts of work. GMAT integrates numerically (RK89) and locates window
edges to millisecond precision by root-finding. Vyoma evaluates closed-form Kepler at each grid
point and reports samples, so its window edges are quantized to the step. If sub-step edge
precision is required, Vyoma has to refine edges itself.

### 3. Accuracy agreement

Propagated position, satellite 1, 1441 samples over 24 h at 60 s (`gmat/scenarios/cmp_pos.py`):

| Epoch | Max ECI difference | Max ECEF difference, no EOP file | Max ECEF difference, with EOP file |
|---|---:|---:|---:|
| 2000-01-01 12:00 (J2000) | 0.99 m | 0.18 km | 0.0010 km |
| `2026-10-01` | 0.99 m | 0.061 km | 0.0010 km |

ECI as a function of elapsed time matches to about 1 m after 24 h, so the Kepler
propagator and constants agree. Both tools apply the IAU-76/FK5 reduction. Without an Earth
orientation file, the ECEF gap is UT1-UTC (+0.355 s at J2000, 0.18 km of Earth rotation at
7000 km) and polar motion, which GMAT applies and Vyoma then does not. With GMAT's own file
(`eopc04_08.62-now`) the ECEF gap falls to 1.0 m, the same as the ECI gap. That file ends on
2025-09-18; for the 2026 epoch Vyoma, like GMAT, holds the last row. Before the frame fix (Vyoma
rotating by GMST only) the gaps were 0.34 km at J2000 and 45.7 km at the 2026 epoch, the
missing precession (see Follow-up measurements).

To repeat the EOP rows, run `scripts/get-gmat.sh` (it prints the file path), then
`VYOMA_EOP_FILE=<path> ./pos_2026` or compile with `vyoma --eop <path> -o pos_2026 ...`.
The file is IERS EOP 08 C04 (`eopc04_08.62-now`), shipped with GMAT under
`data/planetary_coeff/`, and also published by the IERS Earth Orientation Centre. Any file in
the same format works. It is not stored in this repository.

Access windows (`gmat/scenarios/cmp_final.py`, GMAT windows clipped to the scenario span):

| Case | Vyoma passes / GMAT windows | First visible Vyoma sample minus GMAT start (s) | GMAT stop minus last Vyoma sample (s) | Visible time Vyoma / GMAT (s) |
|---|---|---|---|---|
| 01, J2000 epoch, 1 s step | 3 / 3 | 0.00 to 0.66 | 0.36 to 0.97 | 1209 / 1209.2 |
| 01, example epoch, 60 s step | 2 / 2 | 29.7 to 48.1 | 28.8 to 60.0 | 960 / 1006.6 |
| 02, J2000 epoch, 30 s step | 7 / 10 (4 matched; Vyoma output unlabeled, pairs merge) | 4.7 to 24.9 | 1.8 to 19.5 | 3810 / 3774.4 |
| 02, example epoch, 30 s step | 7 / 10 (4 matched) | 0.2 to 10.8 | 4.8 to 26.9 | 3630 / 3600.0 |
| 100 x 10 benchmark, J2000 | | | | 1,661,010 / 1,660,993 (0.001 %) |
| 24 x 5 benchmark, J2000 | | | | 199,260 / 199,253 (0.003 %) |
| 8 x 5 benchmark, J2000 | | | | 16,320 / 16,126 (1.2 %) |

For the 1 s case every edge agrees within the sampling step (a sampled edge cannot be
closer than one step). Slant range on 464 common samples differs by at most 165.6 m. At the
example epoch every edge also agrees within one step. Before the calendar and frame fixes the
first sample of a pass sat up to 5.6 s before GMAT's start there. Visible-time totals in the benchmarks agree to better than
1.2 %; the benchmark epoch is J2000, so no frame offset applies. The 1.2 % small-case
difference was not investigated further; Vyoma visible time is `events * step`, so sampling quantization is the likely cause.

Real-calendar run: before the calendar fix, GMAT started at the real date 2026-10-01 found
2 passes in 24 h, the first 20,910 s after the window start, while Vyoma read the same text as
a time 3.74 days earlier and reported 3 passes. With the fix the example-epoch rows above are
that real date, and both tools find the same 2 passes.

### 4. Static error detection

Each Vyoma program is example 01 with one change (`gmat/errors/e*.vy`). Each GMAT script is the
01 scenario with the nearest equivalent change (`gmat/errors/g*.script`). GMAT has no units,
frames as types or sweep construct, so cases 1, 2 and 5 are analogues.

| # | Defect | Vyoma | GMAT |
|---|---|---|---|
| 1 | add km to seconds | compile error: `13:62: error: cannot apply operator to mismatched units 'Distance' and 'Duration'` | accepted silently (`d = Sat1.SMA + Sat1.ElapsedSecs`, exit 0, runs) |
| 2 | ECI value assigned to an ECEF variable | compile error: `cannot initialize variable 'sat_pos' of type 'SpatialVector<Frame::ECEF>' with value of type 'SpatialVector<Frame::ECI>'` | accepted silently (`Sat1.EarthFixed.X - Sat1.EarthMJ2000Eq.X`, exit 0) |
| 3 | misspelled variable | compile error: `15:15: error: use of undeclared identifier 'slant_rnge'` | load-time error: `Undefined function, object, or disallowed ...` (exit 1, nothing runs) |
| 4 | wrong argument type | compile error: `first argument to elevation() must be GroundStation or Target` | initialization error before propagation: `The object named "GS1" of type "GroundStation" has no parameter defined with "Add"`, then `Sandbox Exception: Errors were found in the mission control sequence` (exit 1) |
| 5 | mutate an asset inside a sweep | compile error: `cannot assign to read-only variable 's'` | permitted by design: state changed inside a loop, ran, exit 0 |
| 6 | station latitude 94 deg | compile error: `field 'latitude' in GroundStation must be within -90deg and 90deg` (at the first run: no error, 114 "visible" samples of meaningless geometry) | load-time error: `The value of "94" for field "Latitude" ... Real Number >= -90.0 and <= 90.0` (exit 1) |

Vyoma catches 6 of 6 at compile time, with line and column (5 of 6 at the first run, before
constant coordinates were range-checked); GMAT catches 3 of 6 before the run (2 at load, 1 at
initialization) and accepts 3 silently. GMAT still checks more in case 6: Vyoma does not
range-check a computed latitude or one read by `LoadGroundStations`.

### 5. Deployment

| Item | Vyoma | GMAT R2025a |
|---|---|---|
| Artifact that runs the scenario | 30,800-byte native binary | the full install |
| Runtime dependencies of that artifact | libc, libm (`ldd`) | libGmatBase, libGmatUtil, libstdc++, libc and its data files |
| Download | not packaged | 422 MB tarball (`gmat-ubuntu-x64-R2025a.tar.gz`) |
| Install on disk | compiler 6.9 MB, plus LLVM/MLIR 21 (libMLIR 96 MB, libLLVM 138 MB, `mlir-translate-21` 58 MB, `clang-21`); the dev install on this machine is 1.6 GB | 701 MB (data 231 MB, bin 158 MB, docs 154 MB, plugins 18 MB) |
| Needs a toolchain on the target | only to compile, not to run | no |

A finished Vyoma program is a very small self-contained binary. Building one needs the
LLVM/MLIR toolchain, which is larger than GMAT's whole install if the full dev package is
used. GMAT needs nothing beyond its own folder to run (the MATLAB plugin warning at start-up
is harmless).

## Follow-up measurements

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
nutation, polar motion and UT1, the same size as the 0.34 km seen at J2000. Vyoma now
applies precession and nutation, and polar motion and UT1 when given an EOP file (section 3).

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

## Where GMAT is better

- Force models: spherical-harmonic gravity (J2 and higher degrees), drag, solar radiation
  pressure, third-body perturbations, relativity. Vyoma is two-body only, so its positions drift
  from reality over days in LEO.
- Numerical integrators with error control and a DE405 planetary ephemeris.
- Reference frames and time: full IAU-76/FK5 reduction, Earth orientation data, UTC leap seconds,
  TAI/TT/TDB. Vyoma has the IAU-76/FK5 rotation and optional Earth orientation data (without
  the file, a 0.06 to 0.18 km ECEF residual), but no leap seconds.
- Precise event location: window edges by root-finding, light-time and aberration options,
  custom horizon masks, antenna fields of view.
- Targeters and optimizers (differential corrector, optimizer plugins), finite and impulsive
  maneuvers, estimation (batch least squares, EKF), measurement simulation.
- GUI, 3D views, plotting, MATLAB and Python APIs, large sample library.
- Qualification and use on real missions: the install ships a flight-qualification report
  (`docs/GMAT_FlightQualification-ACE.pdf`). Vyoma has a university test suite only.
- Input validation of physical ranges, as shown by the latitude case.

## Where Vyoma is better (measured here)

- Compile-time checking of units, frames, types, read-only assets and constant coordinates: 6 of 6 defects.
- Size of the program for parameter sweeps: 18 to 23 lines against 214 to 1915 for 40 to 1000
  scenario objects.
- Wall time for sampled two-body access on this task: 2x to 38x faster end to end including a
  1.5 s compile (104x for the 7-day GPS-like case), and 38x to 230x for the run phase alone.
- Output is a 30 KB binary with only libc and libm.

Limits of this comparison: ratios come from one laptop, two scenario families (LEO Walker
over 24 h, GPS-like MEO over 7 days), and GMAT used with a non-default point-mass model that does not
exercise most of its features.

## Reproduce

```bash
# 1. GMAT (installed under gmat/GMAT-R2025a; a Linux-filesystem copy is faster for timing)
wget -O gmat.tgz "https://sourceforge.net/projects/gmat/files/GMAT/GMAT-R2025a/gmat-ubuntu-x64-R2025a.tar.gz/download"
mkdir -p ~/gmatwork/ex && tar xzf gmat.tgz -C ~/gmatwork/ex      # -> ~/gmatwork/ex/GMAT/R2025a/bin/GmatConsole-R2025a
git clone --depth 1 --branch GMAT-R2025a https://git.code.sf.net/p/gmat/git gmat/source   # optional source (gmat/source holds only application/)

# 2. Scenario files (Vyoma .vy and GMAT .script), then program sizes
python3 gmat/scenarios/make_scenarios.py
python3 gmat/loc.py

# 3. Accuracy (needs build-backend/vyoma and GMAT; writes gmat/accuracy.json)
python3 gmat/run_accuracy.py

# 4. Timings (writes gmat/results.json; the large GMAT case takes about 6 minutes)
python3 gmat/run_bench.py --reps 5 --gmat-reps 3

# 5. Static-error cases
for f in gmat/errors/e*.vy; do build-backend/vyoma -O2 -o /tmp/err.bin "$f"; done
for f in gmat/errors/g*.script; do ~/gmatwork/ex/GMAT/R2025a/bin/GmatConsole-R2025a --run "$PWD/$f"; done
```

GMAT needs an absolute script path and writes its reports to `gmat/out/`.
