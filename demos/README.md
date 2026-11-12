# Whitepaper demos

Build the backend, then run `bash demos/run.sh build-backend/vyoma`.
The runner compiles and executes every example at `-O0`, `-O1`, `-O2` and
`--no-domain-opts`, comparing stdout byte for byte with the adjacent `.expected`
files. It also displays the `--parallel --dump-passes` pipeline; output-producing
sweeps remain serial to preserve print order.

| Example | Paper section | Printed output |
|---|---|---|
| `01_ground_access.vy` | 3.1 | Visible epochs and slant ranges (metres) over one day |
| `02_constellation_coverage.vy` | 3.2 | Covered epochs and ranges for two satellites and a mixed Target/GroundStation network |
| `03_conjunction.vy` | 3.3 | Epochs and separations below 5 km |
| `04_eclipse.vy` | 3.4 | Normalized projection and the paper's Boolean shadow approximation |
| `05_maneuver.vy` | 3.5 | Pre/post-burn velocity and remaining mass |

Epochs print as runtime seconds since J2000. The paper contains `...` position
placeholders and references unavailable external catalogues. These examples fill
in the positions using `position`/`in_frame`, use explicit reproducible assets for
3.2 and 3.3, and add prints to make results observable. Coverage uses a one-day
window instead of one week; conjunction uses ten seconds instead of two days.
The eclipse example retains the paper's projection heuristic, not a physical
umbra/penumbra solver. Coverage demonstrates Sensor fields and TargetTracking;
the filter, as in the paper, checks range and elevation rather than sensor FOV.

To examine skipping, replace `step 60s` with `step 10s` in a copy of example 01:
`--emit-opt-mlir` includes `skip_min_el` and `skip_rate` at serial `-O2`.
`tests/run_regression_tests.py` performs the one-day/10-second comparison and
checks unsupported shapes, mutation and parallel/optimization-level exclusions.
