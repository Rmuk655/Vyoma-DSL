# Vyoma Compiler

Vyoma is a domain-specific language and optimizing compiler for satellite and space-system analysis: orbits, reference frames, ground-station access and coverage sweeps. The compiler is written in C++ with flex and bison, lowers through a custom MLIR dialect to LLVM IR, and links native executables against a small C runtime.

Team: Praneeth Kodavati, Maka Nehith, Jeshwanth Krishna, Krishnan R, Mahidhar, Budde Dhathvi Charan, Nikunj Pokharel.

## Quick Start

On Ubuntu 24.04 or WSL2, from the project root:

```bash
# 1. Install the tools (g++, flex, bison, cmake, make, LLVM/MLIR 21, clang-21)
sudo apt install $(grep -vE '^\s*#|^\s*$' requirements.txt | awk '{print $1}')
make check-tools BACKEND=1

# 2. Build the full compiler (front end + MLIR backend)
cmake -S . -B build-backend -DVYOMA_BUILD_BACKEND=ON
cmake --build build-backend

# 3. Compile and run an example program
./build-backend/vyoma -o ground_access examples/01_ground_access.vy
./ground_access

# 4. Run every test suite
make test-all
```

## Workflow

A `.vy` source file goes through these stages; each one can be inspected with a driver flag:

| Stage | What it does | Flag to inspect it |
|---|---|---|
| Lexer (`src/lexer/lexer.l`) | Tokens, including unit literals such as `500.0km` and `10deg` | `--dump-tokens` |
| Parser (`src/parser/parser.y`) | Builds the AST | `--parse`, `--dump-ast` |
| Semantic analysis (`src/semantic/`) | Types, units, frames, scopes and domain rules | `--check`, `--dump-typed-ast` |
| AST optimization | Constant folding and propagation, algebraic simplification, dead-code removal | `--dump-optimized-ast` |
| MLIR generation (`src/mlirgen/`) | Emits the `vyoma` dialect | `--emit-mlir` |
| Domain passes O1-O8 (`src/passes/`) | Sweep loop ordering, hoisting, Kepler specialization, visibility pruning, predictive skipping, parallel sweeps | `--emit-opt-mlir`, `-O0/-O1/-O2`, `--parallel` |
| Lowering (`src/lowering/`) | `vyoma` to affine/scf/arith/math/memref, then LLVM dialect and LLVM IR | `--emit-llvm` |
| Linking (`runtime/vyoma_rt.c`) | Native executable with the C runtime (printing, TLE and station loading) | `-o program` |

## Known Issues and Work in Progress

These are known open issues; small fixes for them may still be committed until 21 Nov 2026.

- Declarations without an initializer (`TimeGrid grid;`) and empty arrays `[]` pass `--check` but fail in code generation.
- Use of a variable before its declaration is not rejected by `--check`.
- TLE epochs are ignored, and the epoch calendar treats every month as 30 days.
- The ECI to ECEF rotation has no precession or nutation (Earth-fixed positions at a 2026 epoch differ from NASA GMAT by up to 45.7 km), and station latitude/longitude are not range-checked.
- Reading `orbit.nu` back is wrong for `e > 0`; the Kepler solve can diverge for `e >= 0.99`.
- Compound assignment on an array element (`a[0] += 1`) and assigning a whole matrix row fail.
- `has_line_of_sight` ignores the station's elevation mask at `-O1`/`-O2` (it uses 10 degrees).
- Some sweep end points are dropped by floating-point rounding, and `orbit.propagate` can take one step fewer than an equivalent sweep.
- `v.frame` fails in code generation.
- Integer division or modulo by a value that is zero at run time is not trapped (`Int n = 5; print(n / (n - 5));` prints 1).
- A station position used directly inside a sweep (for example `print(station_pos.x);`) fails IR verification at `-O1`/`-O2`.
- At `-O1`/`-O2`, strength reduction ignores a conditional reassignment of the elevation variable.
- `Keplerian(e: 0, ...)` with an `Int` eccentricity and `String == String` pass `--check` but fail in code generation.
- `m.inverse()` of a singular matrix returns a large wrong value instead of an error.
- `.label` on collections and `.distance(groundEntity)` from the whitepaper are not implemented.
- Long sweeps that call `inverse()` or tabulation leak memory.

## Prerequisites

The full list is in `requirements.txt` (Ubuntu 24.04 / WSL2 system packages). To install everything:

```bash
sudo apt install $(grep -vE '^\s*#|^\s*$' requirements.txt | awk '{print $1}')
```

Check what is installed:

```bash
make check-tools              # front end tools: g++, flex, bison, cmake, make
make check-tools BACKEND=1    # also the MLIR 21 toolchain (mlir-opt-21, clang-21, ...)
```

The front end (lexer, parser, AST, semantic analysis) needs only g++ (C++17), flex, bison, cmake and make. The MLIR backend additionally needs LLVM/MLIR 21 (`llvm-21-dev libmlir-21-dev mlir-21-tools clang-21 llvm-21-tools`) and is enabled with `cmake -S . -B build -DVYOMA_BUILD_BACKEND=ON`.

When the backend is enabled, `--emit-mlir` prints the verified MLIR module,
`--emit-llvm` lowers and translates it to LLVM IR, and `-o` links a native
executable with the project runtime:

```bash
cmake -S . -B build -DVYOMA_BUILD_BACKEND=ON
cmake --build build
./build/vyoma --emit-mlir tests/<example>.vy
./build/vyoma --emit-llvm tests/<example>.vy > program.ll
./build/vyoma -o program tests/<example>.vy
```

## Build with CMake

From the project root (the directory containing `CMakeLists.txt`):

```bash
cmake -S . -B build -G "Unix Makefiles"
```

Build the project:

```bash
cmake --build build
```

The executable will be generated at:

```text
build/vyoma
```

### Alternatively

After configuring with CMake, you can enter the build directory:

```bash
cd build
make
```

## Run the Lexer

The executable expects:

```bash
./build/vyoma --dump-tokens <file.vy>
```

For example:

```bash
./build/vyoma --dump-tokens tests/lexer/pass/vy/arrays.vy
```

## Run the Parser

```bash
./build/vyoma --parse <file.vy>
```

A valid program prints nothing and exits 0. Syntax errors are printed as `line:col: message` on stderr, followed by
`N syntax error(s)`, and the exit status is 1. Lexical errors also give exit status 1. Plain `./build/vyoma <file.vy>` is the same as `--check`.

## Run Tests

### Run All Front-End Tests

From the project root:

```bash
cmake --build build --target test-frontend
```

Or use `make test` from the repository root. In a CMake build directory,
`make test` runs the CTest runtime checks instead.

The frontend target runs six suites: the lexer suite (`tests/lexer`, 20 tests), the parser smoke suite
(`tests/parser`, 17), the parser requirement suite (`tests/vyoma_parser_tests`, 56), the
AST golden suite (`tests/ast`, 34), the semantic suite (`tests/semantic`, 47), and the
optimized-AST suite (`tests/optimized-ast`, 28).
Each prints `passed N / N`; all suites must end with `all tests passed`.

To run one suite: `tests/run_lexer_tests.sh`, `tests/run_parser_tests.sh`,
`tests/run_vyoma_parser_tests.sh`, `tests/run_ast_tests.sh`, `tests/run_semantic_tests.sh`, or
`tests/run_optimized_ast_tests.sh` (all take `-b build/vyoma` and a name filter).

### Run a Specific Test

The test script supports a test-name filter.

From the project root:

```bash
tests/run_lexer_tests.sh -b build/vyoma arrays
```

For example:

```bash
tests/run_lexer_tests.sh -b build/vyoma keywords
```

```bash
tests/run_lexer_tests.sh -b build/vyoma units
```

> **Note:** `make test arrays` does not work because `make` interprets `arrays` as a separate Make target.

### Backend Tests and Checks

These need the backend build (`-DVYOMA_BUILD_BACKEND=ON`, MLIR 21) and binaries in `build-backend/`:

```bash
cmake -S . -B build-backend -G Ninja -DVYOMA_BUILD_BACKEND=ON \
      -DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build-backend

cmake --build build-backend --target test-backend   # single-pass, codegen, optimization-effect, regression and demo suites

bash tests/run_pass_tests.sh         -b ./build-backend/vyoma-opt   # one pass at a time (tests/passes)
bash tests/run_codegen_tests.sh      -b ./build-backend/vyoma       # MLIR goldens, flags, round trip
bash tests/run_optimization_tests.sh -b ./build-backend/vyoma       # O1-O8 effects (tests/optimizations)
./bench/run.sh --compiler build-backend/vyoma                      # compiler benchmarks V0–V3
```

The full command list is under "Command Reference" below.

## Testing and Optimizations

How to run single passes, view before/after MLIR, benchmark, and verify that O1 to O8 fire.

### Running Individual O1-O8 Passes with `vyoma-opt`

Each pass has its own flag:

| Opt | Flag |
|---|---|
| O1 | `--vyoma-sweep-schedule` |
| O2 | `--vyoma-tabulate` |
| O3 | `--vyoma-orbit-split` |
| O4 | `--vyoma-strength-reduce` |
| O5 | `--vyoma-kepler-specialize` |
| O6 | `--vyoma-mem2reg-lite` |
| O7 | `--vyoma-when-hoist` |
| O8 | `--vyoma-parallel-sweep` |
| Step skipping | `--vyoma-step-skip` |
| Visibility pruning | `--vyoma-visibility-prune` |
| All | `--vyoma-pipeline` |

Lowering flags: `--convert-vyoma-sweep-to-loops`, `--convert-vyoma-to-std`.

The full pipeline also takes options: `--vyoma-pipeline=enable-parallel=true` (O8), `--vyoma-pipeline=enable-domain-opts=false` (V0 baseline), `--vyoma-pipeline=opt-level=0`. The driver forwards `--parallel`, `--no-domain-opts` and `-O0/-O1/-O2`. `--dump-passes` prints the selected pipeline to stderr.

The backend target verifies native code generation, numerical reference values, mutation regressions, predictive skipping, optimization effects, and all paper demos.

---

### Running the Compiler with Optimization Levels

Unoptimized MLIR:
```bash
./build-backend/vyoma --emit-mlir program.vy
```
Optimized MLIR (runs the full O1-O8 pipeline):
```bash
./build-backend/vyoma --emit-opt-mlir program.vy
```
`-O2` is the default. `-O0` and `--no-domain-opts` run canonicalization only; `-O1` runs only O3, O1, O4, O2, O5 and O7: no slot promotion (O6), standard MLIR cleanups, visibility pruning or predictive skipping. `--parallel` enables O8 for eligible sweeps and disables predictive skipping. Stage 3 accepts `--emit-llvm` to write LLVM IR to standard output and `-o program` to lower, translate and link a native executable with the C runtime. Both require the backend build, `mlir-translate` and Clang.

```bash
./build-backend/vyoma --emit-llvm program.vy > program.ll
./build-backend/vyoma -o program program.vy
./program
```

---

### Viewing Before-and-After MLIR

```bash
f=tests/semantic/pass/vy/05_sweep_when.vy
./build-backend/vyoma --emit-mlir $f > before.mlir
./build-backend/vyoma --emit-opt-mlir $f > after.mlir
diff -u before.mlir after.mlir
```

---

### Running Benchmarks

`bench/run.sh` compiles the same Vyoma workload into V0–V3 binaries, plus direct
`vyoma -O0` and `vyoma -O2` builds. It checks identical output, measures repeated
native execution, and isolates predictive skipping with an additional V3+skip
configuration. Separate instrumented binaries count elevation predicates.

```bash
bash bench/run.sh --compiler build-backend/vyoma
bash bench/run.sh --satellites 8 --stations 8 --steps 8641 --repetitions 7
```

See [bench/results.md](bench/results.md) for measurements, exact configurations,
and limitations, and `bench/results.json` for raw samples. The original handwritten
C++ microbenchmark remains available as `bash bench/run.sh --kernels 72 16 500`.
Its numbers are separate from compiler speedups.

### Paper examples and predictive skipping

Run `bash demos/run.sh build-backend/vyoma` to verify the executable examples for
sections 3.1–3.5 against saved output at four compiler settings. See
[demos/README.md](demos/README.md) for input adaptations and output descriptions.

Serial `-O2` runs `--vyoma-step-skip` after O4 and before tabulation/lowering.
It matches a single visibility guard with no observable work outside the guard,
constant Keplerian elements (0 ≤ e ≤ 0.7), a positive constant time step, and
literal stationary ground assets. Mutable domain state, external loaders,
unresolved orbits, extra predicates, invalid altitude bounds and `--parallel`
fall back to ordinary iteration.

The pass annotates eligible sweeps with `skip_min_el` and `skip_rate`. Time lowers
to `scf.while`; invisible samples advance by a conservative number of grid steps.
The rate includes station altitude and rotation of both the station and its local
vertical. O4 dot products can supply a conservative sine gap. With inner station
loops, the increment is the minimum over all stations and any visible station
forces one step. Declared print order is preserved; when stations precede time,
each pair skips independently. Propagation is shared when the schedule places
time before stations. Full tabulation tables are still constructed.

---

### Verifying Optimization Execution

To verify that each optimization actually executed on generated IR:
- **O1:** Check that invariant operations (`vyoma.frame_matrix`, `vyoma.station_position`) appear before `vyoma.sweep`.
- **O2:** Check that `vyoma.tabulate` appears before the sweep and `vyoma.lookup` is used in the sweep body.
- **O3:** Check that `vyoma.sat_position` has been replaced by `vyoma.orbit_prep` and `vyoma.orbit_eval`.
- **O4:** Check that constant elevation comparisons become sign-aware quadratic dot-product predicates.
- **O5:** Check that `vyoma.orbit_eval` has attribute `solver_mode` (`circular`, `low_e`, `moderate_e`, `high_e` or `unrolled_fixed8`). Programs compiled by the driver currently always get `unrolled_fixed8`.
- **O6:** Check that non-escaping `memref.alloca` slots and intermediate stores/loads have been eliminated.
- **O7:** Check that invariant `scf.if` conditions are hoisted above `vyoma.sweep`.
- **O8:** Check that parallel-safe sweeps carry `parallelized` and `parallel_runtime = "openmp"` attributes.

Use `tests/optimizations/` for O1–O8 pass-effect checks and
`python3 tests/run_regression_tests.py -b build-backend/vyoma` for native equivalence
of mutations and step skipping, including one-day sweeps at 10-second resolution.

---

### Command Reference (every test and check)

All commands run from the repo root after the backend build (see "Backend Tests and Checks"), binaries in `build-backend/`.

```bash
# Front-end suites use the front-end build and `build/vyoma`
cmake --build build --target test-frontend

# Backend suites (single-pass, codegen, optimization effects, regression, demos)
cmake --build build-backend --target test-backend
bash tests/run_pass_tests.sh         -b ./build-backend/vyoma-opt   # tests/passes/pass
bash tests/run_codegen_tests.sh      -b ./build-backend/vyoma       # goldens, flags, ecc_class, round-trip
bash tests/run_optimization_tests.sh -b ./build-backend/vyoma       # tests/optimizations/O*/{pass,fail}

# Compiler benchmarks and paper demos
bash bench/run.sh --compiler build-backend/vyoma
bash demos/run.sh build-backend/vyoma

# MLIR emission on every positive fixture (what CI does)
for f in tests/semantic/pass/vy/*.vy tests/optimized-ast/pass/vy/*.vy; do
  ./build-backend/vyoma --emit-mlir "$f" >/dev/null && ./build-backend/vyoma --emit-opt-mlir "$f" >/dev/null || echo "FAIL $f"
done

# Same under AddressSanitizer (CI job 3)
cmake -S . -B build-asan -G Ninja -DVYOMA_BUILD_BACKEND=ON \
      -DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm \
      -DCMAKE_CXX_FLAGS="-fsanitize=address -fno-omit-frame-pointer -g" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address"
cmake --build build-asan
# then run the loop above with ./build-asan/vyoma and look for "AddressSanitizer" on stderr

# Round trip of emitted MLIR through vyoma-opt
./build-backend/vyoma --emit-mlir f.vy > a.mlir && ./build-backend/vyoma-opt a.mlir > b.mlir && ./build-backend/vyoma-opt b.mlir | cmp - b.mlir

# One pass at a time, and the pipeline options
./build-backend/vyoma-opt --vyoma-tabulate a.mlir
./build-backend/vyoma-opt --vyoma-pipeline=enable-parallel=true a.mlir
./build-backend/vyoma-opt --vyoma-pipeline=enable-domain-opts=false a.mlir   # V0 baseline
./build-backend/vyoma-opt --vyoma-pipeline=opt-level=0 a.mlir
./build-backend/vyoma-opt --convert-vyoma-sweep-to-loops a.mlir
./build-backend/vyoma-opt --convert-vyoma-sweep-to-loops --convert-vyoma-to-std a.mlir   # a module with a sweep needs the sweep lowering first

# Before/after of the pipeline from a .vy file
./build-backend/vyoma --no-ast-opt --emit-mlir f.vy > before.mlir
./build-backend/vyoma --no-ast-opt --emit-opt-mlir f.vy > after.mlir && diff -u before.mlir after.mlir
```

Test-file formats: `tests/optimizations` and `tests/passes` use `NAME.check` with `+regex` (must match), `-regex` (must not), `<A|B` (first A before first B).

## Clean Build

To validate the current source (including uncommitted files) in a fresh clone:

```bash
python3 scripts/check-clean-clone.py --jobs 3
```

This creates a temporary source snapshot and a second, clean clone under `/tmp`,
then performs fresh CMake builds, root `make test`, CTest runtime checks and
`test-backend`. It leaves the working repository's Git state untouched and
retains the clone and validation log. Use `--llvm-prefix /path/to/llvm-21` for a
toolchain outside the system installation.

To remove the CMake build directory completely:

```bash
rm -rf build
```

Then configure and build again:

```bash
cmake -S . -B build -G "Unix Makefiles"
cmake --build build
```

## Complete Build + Test Workflow

From a fresh checkout:

```bash
cmake -S . -B build -G "Unix Makefiles"
cmake --build build
cmake --build build --target test-frontend
```

Or, equivalently, after configuring:

```bash
cd build
make
make test
```
