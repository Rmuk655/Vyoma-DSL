# Submission Checklist (course schedule, all due Fri Nov 20, 2026)

## Code generation phase (common submission guidelines)

| Item | Status | Note |
|---|---|---|
| Code on GitHub, each member pushes own code | Done (merge pending) | Merge `feature/vyoma-mlir-codegen` into `main` |
| Code readable and well commented | Partly | Audit 2026-11-20: about 5% comment lines overall; 11 files over 300 lines are under 10% (VyomaToStd.cpp 3%, sema.hpp 2%, mlirgen.cpp 4%, parser.y 3%, main.cpp 2%); about 20 files have no header comment; long uncommented functions (`main()` in `src/driver/main.cpp`, several `matchAndRewrite` bodies in VyomaToStd.cpp). No TODOs or commented-out code; naming consistent per module. Cheapest fix: a header comment per file and a purpose comment per pattern and on `main()` |
| Changelog with known bugs | Done (draft) | `phase-deliverables/codegen-changelog.md` |
| Lines of code, total and per member | Done (draft) | `phase-deliverables/loc-per-member.md`; recount on final commit |

## Engineering left before the final

| Item | Status | Note |
|---|---|---|
| Fix the -O2 stale-read bug (`[Pure]` reads) | Done | Fixed at `0947745`; see `codegen-changelog.md` |
| §4.3 predictive step skipping pass | Done | `src/passes/StepSkip.cpp`, `--vyoma-step-skip` |
| V0-V3 speed-ups measured with compiler-built binaries | Done | `bash bench/run.sh --compiler build-backend/vyoma`; the hand-written C++ kernels are `--kernels` |
| `bench/results.md` | Done | Run of 2026-11-12: driver `-O2` 4.06x faster than `-O0` |
| `examples/` and `demos/` for whitepaper §3.1-§3.5 | Done | `bash demos/run.sh build-backend/vyoma` passes at four settings |
| Clean-clone build check | Done (repeat on the final commit) | Passed 2026-11-12 (`tests/clean-clone-check.md`); rerun `scripts/check-clean-clone.py` after the merge |

## Viva (online, 24 Nov 2026, date not confirmed)

| Item | Status | Note |
|---|---|---|
| Two non-trivial working programs | Done | `examples/01_ground_access.vy`, `02_constellation_coverage.vy`; see `viva/examples-plan.md` |
| Two compile-fail programs | Done | `tests/semantic/fail/vy/05_frame_mismatch.vy`, `16_sweep_axis_write.vy`; see `viva/examples-plan.md` |
| Live demo ready (screen share, build, run, flags) | Not implemented | |
| Be ready for a live feature change | Not implemented | Each member must know their code |

## Final submission

| Item | Status | Note |
|---|---|---|
| Report sections 1-10 | Draft | `report/`; all ten sections are written; section 10 (`report/source-listing.pdf`) is generated at `dee9dbe` and must be regenerated on the final `main` commit; section 9.3 compares Vyoma with NASA GMAT |
| Tutorial (K&R ch. 1) | Draft | `report/02-language-tutorial.md` |
| Reference manual (K&R App. A) | Draft | `report/03-language-reference-manual.md` |
| Slides (Google Slides, format to be circulated) | Done (import pending) | `final-presentation/Vyoma-final-presentation.pptx` (18 slides) for import into Google Slides; LaTeX Beamer version `Vyoma-final-presentation.pdf` has the same content |
| One video, 6-10 min (instructor mail of 2026-11-15; the schedule said 15 min) | In progress (Praneeth) | Intro and objectives, demo of each feature, workflow, limitations, build and run |
| Max and min CGPA of members declared | Done | Max 9.35, min 7.00, average 8.44 |
