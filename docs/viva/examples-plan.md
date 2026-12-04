# Viva Examples Plan

Course rule: two non-trivial working examples and two non-working (compilation fail) examples; live demo; questions and live feature changes possible.

The working examples are the whitepaper §3 programs in `examples/`. Checked 2026-11-15 at `6325617` with `build-backend/vyoma`: all five give the same output at -O0, -O1, -O2 and `--no-domain-opts`, match `demos/*.expected`, and avoid every construct hit by an open Part D bug (compound assignment on an array element, `String == String`, Int division by a value that is zero at run time, `.label`, `.frame`, unsupported `in_frame` directions, `Array<Orbit>`, a station position used directly inside a sweep).

| Item | Status | Note |
|---|---|---|
| Working 1: ground-station access (§3.1) | Done | `examples/01_ground_access.vy`: sweep over fleet, network and a one-day grid, `when` elevation above the station minimum, prints access epochs and slant ranges. Show `bash bench/run.sh` for -O0 vs -O2 time |
| Working 2: constellation coverage (§3.2) | Done | `examples/02_constellation_coverage.vy`: two satellites, a sensor and a mixed Target/GroundStation network |
| Spare working examples (§3.3-§3.5) | Done | `03_conjunction.vy`, `04_eclipse.vy`, `05_maneuver.vy` in `examples/` |
| Fail 1: frame mismatch | Done | `vyoma --check tests/semantic/fail/vy/05_frame_mismatch.vy` prints `3:43: error: frame mismatch in vector operation: ECI vs ECEF` |
| Fail 2: sweep rule | Done | `vyoma --check tests/semantic/fail/vy/16_sweep_axis_write.vy` prints `6:5: error: cannot assign to read-only variable 'sat'` |
| Rehearse a live change | Not implemented | e.g. add a unit suffix, a built-in, or a new semantic check, and know which files change |
