# Vyoma

![Language: C++17](https://img.shields.io/badge/language-C%2B%2B17-00599C?logo=cplusplus&logoColor=white)

A domain-specific language and optimizing compiler for satellite and space-system analysis: orbits, reference frames, ground-station access and coverage sweeps.

The compiler is written in C++ with flex and bison. It lowers through a custom MLIR dialect to LLVM IR and links native executables against a small C runtime.

## Features

- **Domain types with checked units and frames.** `Distance`, `Angle`, `Duration` and `Epoch` literals (`500.0km`, `10deg`, `60s`), and `SpatialVector<Frame::ECI>` / `<Frame::ECEF>` / `<Frame::ENU>` with frame rules enforced at compile time.
- **Orbits and constellations.** `Keplerian(...)` orbits, `WalkerDelta(...)` constellations, TLE files (`LoadTLE`) and ground-station files (`LoadGroundStations`).
- **Sweeps.** `sweep (s in fleet, g in network) over (t in window) { ... }` iterates over satellites, stations and a time grid, with `when` blocks for access conditions.
- **Static checks.** Types, units, frames, scopes, collection rules and constant range checks (station latitude, longitude and elevation mask, array literal indices, WalkerDelta arguments), each reported as `line:col: error: message`; a constant index past the end of an array variable gets a warning and the run-time bounds check.
- **Domain optimizations O1-O8** as MLIR passes: sweep loop ordering, per-axis tabulation, orbit preparation split, elevation strength reduction, Kepler solver specialization, slot promotion, `when` hoisting and parallel sweeps, plus visibility pruning and predictive step skipping. On the benchmark workload `-O2` runs about 4x faster than `-O0` with identical output ([bench/results.md](bench/results.md)).
- **Run-time checks** with source positions: array bounds, division by zero, invalid array sizes, zero-length vectors, non-positive time steps, singular matrices and missing input files.

## Quick Start

On Ubuntu 24.04 or WSL2:

```bash
bash setup.sh                       # installs the tools from requirements.txt and builds everything
./build-backend/vyoma -o ground_access examples/01_ground_access.vy
./ground_access
```

## Setup

`setup.sh` installs the system packages listed in `requirements.txt` (g++, flex, bison, cmake, LLVM/MLIR 21, clang-21), checks them with `scripts/check-requirements.sh`, and builds two directories:

| Directory | Contents |
|---|---|
| `build/` | front end only (`build/vyoma`: lexer, parser, semantic analysis) |
| `build-backend/` | full compiler (`build-backend/vyoma`, `build-backend/vyoma-opt`) |

Options: `--no-install` skips apt (tools already installed), `--frontend-only` builds only `build/` and needs no LLVM, `--jobs N` sets the build parallelism (default 4).

If apt cannot find the LLVM 21 packages, add the apt.llvm.org repository (`llvm.sh 21`) and run `setup.sh` again.

The same build by hand:

```bash
sudo apt install $(grep -vE '^\s*#|^\s*$|run:' requirements.txt | awk '{print $1}')
bash scripts/get-gmat.sh            # NASA GMAT, only for the GMAT comparison runs
cmake -S . -B build
cmake --build build
cmake -S . -B build-backend -G Ninja -DVYOMA_BUILD_BACKEND=ON \
      -DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build-backend
```

### Without sudo

`setup.sh --conda` takes g++, flex, bison, cmake, ninja and LLVM/MLIR/Clang 21.1.8 from conda-forge instead of apt. They go into a micromamba environment (about 3.3 GB) in `~/.vyoma-env`, or in `$VYOMA_CONDA_PREFIX` if set. micromamba is downloaded to `~/.local/bin` if it is not on `PATH`. The script then builds the same two directories and installs GMAT:

```bash
bash setup.sh --conda
export PATH="$HOME/.vyoma-env/bin:$PATH"    # the environment's tools, for make and the tests
make test-all
```

`--conda --no-install` builds with an existing environment. GMAT needs libexpat and libpython 3.12, which Ubuntu 24.04 normally has. If `GmatConsole` reports one of them missing, get both from conda-forge with `micromamba install -p ~/.vyoma-env -c conda-forge expat python=3.12` and run GMAT with `LD_LIBRARY_PATH=$HOME/.vyoma-env/lib`.

## Example

`examples/01_ground_access.vy` prints every minute of one day in which a polar-orbit satellite is at least 10 degrees above the horizon of a ground station, with the slant range:

```
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
GroundStation shar = GroundStation { latitude: 13.72deg, longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
Constellation fleet = [sat1];
GroundNetwork network = [shar];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 60s;
sweep (s in fleet, g in network) over (t in window) {
    SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);
    SpatialVector<Frame::ECEF> station_pos = g.position();
    Angle el = sat_pos.elevation(g, t);
    when (el >= g.min_elevation) {
        Distance slant_range = sat_pos.distance(station_pos);
        print(t);
        print(slant_range);
    }
}
```

More programs are in [examples/](examples/) (constellation coverage, conjunction, eclipse, manoeuvre) and [demos/](demos/README.md).

## Compiler Stages

Each stage can be inspected with a driver flag:

| Stage | What it does | Flag |
|---|---|---|
| Lexer (`src/lexer/lexer.l`) | Tokens, including unit literals such as `500.0km` and `10deg` | `--dump-tokens` |
| Parser (`src/parser/parser.y`) | Builds the AST | `--parse`, `--dump-ast` |
| Semantic analysis (`src/semantic/`) | Types, units, frames, scopes and domain rules | `--check`, `--dump-typed-ast` |
| AST optimization | Constant folding and propagation, algebraic simplification, dead-code removal | `--dump-optimized-ast` |
| MLIR generation (`src/mlirgen/`) | Emits the `vyoma` dialect | `--emit-mlir` |
| Domain passes (`src/passes/`) | O1-O8, visibility pruning, predictive skipping | `--emit-opt-mlir`, `-O0/-O1/-O2`, `--parallel`, `--no-domain-opts` |
| Lowering (`src/lowering/`) | `vyoma` to affine/scf/arith/math/memref, then the LLVM dialect and LLVM IR | `--emit-llvm` |
| Linking (`runtime/vyoma_rt.c`) | Native executable with the C runtime | `-o program` |

`-O2` is the default. `-O0` and `--no-domain-opts` run canonicalization only; `-O1` runs O3, O1, O4, O2, O5 and O7. `--parallel` enables O8 for eligible sweeps. `--dump-passes` prints the selected pipeline. Plain `vyoma file.vy` is the same as `--check`.

Each pass also runs alone in `vyoma-opt`:

| Pass | Flag |
|---|---|
| O1 sweep loop order | `--vyoma-sweep-schedule` |
| O2 per-axis tabulation | `--vyoma-tabulate` |
| O3 orbit split | `--vyoma-orbit-split` |
| O4 strength reduction | `--vyoma-strength-reduce` |
| O5 Kepler specialization | `--vyoma-kepler-specialize` |
| O6 slot promotion | `--vyoma-mem2reg-lite` |
| O7 `when` hoisting | `--vyoma-when-hoist` |
| O8 parallel sweeps | `--vyoma-parallel-sweep` |
| Predictive step skipping | `--vyoma-step-skip` |
| Visibility pruning | `--vyoma-visibility-prune` |
| Full pipeline | `--vyoma-pipeline` (options `enable-parallel=true`, `enable-domain-opts=false`, `opt-level=0`) |
| Lowering | `--convert-vyoma-sweep-to-loops`, then `--convert-vyoma-to-std` |

To see what the pipeline changes:

```bash
f=tests/semantic/pass/vy/05_sweep_when.vy
./build-backend/vyoma --emit-mlir $f > before.mlir
./build-backend/vyoma --emit-opt-mlir $f > after.mlir
diff -u before.mlir after.mlir
```

## Project Layout

| Path | Contents |
|---|---|
| `src/lexer/`, `src/parser/` | flex scanner and bison grammar |
| `src/semantic/` | AST, symbol table, semantic analysis, AST optimizer |
| `src/dialect/` | `vyoma` MLIR dialect (TableGen) |
| `src/mlirgen/` | AST to `vyoma` dialect |
| `src/passes/` | domain optimization passes |
| `src/lowering/` | sweep lowering and `vyoma` to standard dialects |
| `src/driver/` | `vyoma` command-line driver and LLVM emission |
| `src/mlirtool/` | `vyoma-opt` |
| `runtime/` | C runtime (printing, epochs, frames, TLE and station loading, matrices) |
| `examples/`, `demos/` | sample programs; demos have saved expected output |
| `tests/` | test suites (see below) |
| `bench/` | benchmark generator, runner and results |
| `docs/` | language reference, architecture notes, changelog |
| `Whitepaper.pdf` | language design |

## Tests

```bash
make test-all
```

This runs every suite with the binaries in `build/` and `build-backend/`:

| Suite | Location | Checks |
|---|---|---|
| Lexer | `tests/lexer` | token dumps and lexical errors |
| Parser | `tests/parser`, `tests/vyoma_parser_tests` | grammar coverage and syntax errors |
| AST | `tests/ast` | AST dumps |
| Semantic | `tests/semantic` | accepted programs and expected error messages |
| Optimized AST | `tests/optimized-ast` | AST optimizer output |
| Passes | `tests/passes` | each MLIR pass alone |
| Code generation | `tests/codegen` | MLIR goldens, driver flags, round trip through `vyoma-opt` |
| Optimizations | `tests/optimizations` | effect of each of O1-O8 |
| Regression | `tests/run_regression_tests.py` | native runs at every optimization level must agree; run-time errors; fixed bugs |
| Reference | `tests/reference/vyoma_ref.py` | numbers checked against an independent Python model |
| Demos | `demos/run.sh` | demo programs at four compiler settings |

One suite with a name filter: `tests/run_lexer_tests.sh -b build/vyoma arrays` (the other `tests/run_*_tests.sh` scripts take the same arguments). `make check-tools BACKEND=1` lists missing tools. `python3 scripts/check-clean-clone.py --jobs 3` builds and tests the current tree in a fresh clone under `/tmp`.

Benchmarks: `bash bench/run.sh --compiler build-backend/vyoma` (see [bench/results.md](bench/results.md)).

## Known Limitations

- Earth orientation data (polar motion, UT1-UTC) is optional. Without a file, Earth-fixed positions differ from NASA GMAT by 0.06 to 0.18 km; with GMAT's IERS file (`vyoma --eop <file>` or `VYOMA_EOP_FILE`), by 1.0 m ([docs/gmat-comparison.md](docs/gmat-comparison.md)). `scripts/get-gmat.sh` prints the file's path.

## Team

Praneeth Kodavati, Maka Nehith, Jeshwanth Krishna, Krishnan R, Mahidhar, Budde Dhathvi Charan, Nikunj Pokharel.
