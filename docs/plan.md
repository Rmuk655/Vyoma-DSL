# Plan: what is left

Updated 2026-12-18 on `main` (`3abd78e` plus the bug-fix batch). Only open work is listed; finished items are removed.

The bug-fix batch closed C1-C12, C14, C15, C17-C22, C24, C25, C28, D1-D3 and E1-E13, E15-E19 and E21, and the plan's E22 (sweep axis order) is not a bug: every axis is already checked against its collection, and any axis order is allowed by manual rule S-S7. Each fix has a test in `tests/semantic/` or `tests/run_regression_tests.py`.

## Order

1. Part C rows: C26 (JSON), then C13 (deallocation), C27 (precession), C23 (`.label`).
2. Part E rows, if time allows.

After each fix, run `make test-all` and the differential check (the same program at -O0, -O1 and -O2 must print the same output).

## Part A: documents

| Item | Status | Note |
|---|---|---|
| A1. Changelog and LOC | Partial | LOC recounted at `0947745` (`phase-deliverables/loc-per-member.md`, 20,514 lines). Left: rerun the same command on the final `main` commit after the merge |
| A2. Known bugs at submission | Not implemented | Report sections 4, 6 and 8 point to `CHANGELOG.md` for open bugs, but it lists only semantic and lexer bugs. On the final commit, add `### Known bugs (code generation and runtime, open at <commit>)` to `CHANGELOG.md` with every Part C row still open |
| A3. Final presentation, 15-min video | Not implemented | Slides done 2026-11-14: 11 slides with speaker notes, `final-presentation/Vyoma-final-presentation.pdf` (+ `.html`, source in `deck/`). Demo slide uses `tests/semantic/fail/vy/16_sweep_axis_write.vy`. Left: record the 15-min video |


## Part C: open bugs and gaps (code)

| Item | Status | Note |
|---|---|---|
| C13. Memory leaks: tabulation buffers and matrix results | Open | Found 2026-11-13. `m.inverse()` inside a long time sweep reaches 95 MB max RSS at every level; a tabulated fleet × network sweep inside an outer loop reaches 42.6 MB at -O2 against 2.1 MB at -O0. No `memref.dealloc` is emitted anywhere: `TabulateOpLowering` (`VyomaToStd.cpp:786`), mult/transpose/inverse (`:1823`, `:1935`, `:1957`), and `:319`, `:387`, `:914`, `:968`, `:1001`, `:1286`, `:1364`. Fix: run the MLIR buffer-deallocation pipeline (`-ownership-based-buffer-deallocation` then `-buffer-deallocation-simplification`, `-bufferization-lower-deallocations`) before LLVM lowering, or emit `memref.dealloc` after the last use |
| C23. `.label` on `Constellation` / `GroundNetwork` | Not implemented | Whitepaper §2.4 lists it; sema says `has no attribute 'label'`. Fix: in sema next to `size` (`sema.hpp:959`) return String for `label`; store the label in the collection struct; or record it in the evolution log as dropped |
| C26. `LoadGroundStations` JSON | Open | A missing file now stops with `Runtime error: cannot open <path>`. Still open: the loader reads CSV/space-separated lines, not the JSON the whitepaper shows. Fix: a small JSON reader, or record CSV as the decided format in the evolution log and the manual |
| C27. No precession or nutation in ECI to ECEF | Open | Found 2026-11-20 against NASA GMAT (`docs/gmat-comparison.md`). `frame_matrix` rotates by GMST only, so Earth-fixed positions at a 2026 epoch differ from GMAT by up to 45.7 km (0.34 km at J2000). Fix: apply the IAU-76 precession matrix (and optionally nutation) in `VyomaToStd.cpp` and `tests/reference/vyoma_ref.py`. |

## Part E: Optional

Correctness gaps that give no wrong output in normal programs. Rows still open stay listed as known limitations.

| Item | Status | Note |
|---|---|---|
| E14. Runtime-valued `Keplerian` arguments | Optional | Runtime `WalkerDelta` arguments (non-positive, or sats not a multiple of planes) and runtime TimeGrid steps of zero or less now stop with a runtime error. Still open: `Keplerian(e: ee)` with a runtime `ee = 1.5` is accepted. Fix: a runtime check `0 <= e < 1` in `KeplerianCallOpLowering` |
| E15. `--dump-passes --check` | Optional | Conflicting modes, a second input file, a directory input and `-o` equal to the input are now rejected. Still open: `--dump-passes --check` prints nothing (the pipeline is not built in check mode). Fix: reject `--dump-passes` without a backend mode, or print the pipeline anyway |
| E20. Front-end minor items | Optional | An out-of-range integer and a UTF-8 BOM are fixed, and `ArrayIndex`/Int `Div`/`Mod` are no longer marked pure (DCE keeps their run-time traps). Still open: other lex errors drop the token, so spurious syntax errors follow (`lexer.l`); non-ASCII gives one error per byte; `TimeGrid` order is checked only for literal epochs; Keplerian positional arguments are accepted; Int overflow wraps at run time. Fixes: lexer error rules return a placeholder token; one rule for a whole UTF-8 sequence; runtime check `start < end` in the TimeGrid lowering; reject positional Keplerian arguments if the manual says named only; document Int wrapping or use `arith` overflow checks |
