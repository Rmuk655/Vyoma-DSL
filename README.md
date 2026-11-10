# Vyoma Compiler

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
`N syntax error(s)`, and the exit status is 1. Lexical errors also give exit status 1. Plain `./build/vyoma <file.vy>` is the same as `--parse`.

## Run Tests

### Run All Lexer Tests

From the project root:

```bash
cmake --build build --target test-frontend
```

Or from inside `build/`:

```bash
make test
```

This runs six suites: the lexer suite (`tests/lexer`, 20 tests), the parser smoke suite
(`tests/parser`, 17), the parser requirement suite (`tests/vyoma_parser_tests`, 56), the
AST golden suite (`tests/ast`, 34), the semantic suite (`tests/semantic`, 40), and the
optimized-AST suite (`tests/optimized-ast`, 29).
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

cmake --build build-backend --target test-backend   # the three backend suites below

bash tests/run_pass_tests.sh         -b ./build-backend/vyoma-opt   # one pass at a time (tests/passes)
bash tests/run_codegen_tests.sh      -b ./build-backend/vyoma       # MLIR goldens, flags, round trip
bash tests/run_optimization_tests.sh -b ./build-backend/vyoma       # O1-O8 effects (tests/optimizations)
./bench/run.sh 72 16 500                                            # benchmark V0 to V5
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
| All | `--vyoma-pipeline` |

Lowering flags: `--convert-vyoma-sweep-to-loops`, `--convert-vyoma-to-std`.

The full pipeline also takes options: `--vyoma-pipeline=enable-parallel=true` (O8), `--vyoma-pipeline=enable-domain-opts=false` (V0 baseline), `--vyoma-pipeline=opt-level=0`. The `vyoma` driver does not forward `--parallel`, `--no-domain-opts` or `-O0/-O1/-O2` to them yet (Section 5).

**To do (not covered by tests yet):** `--convert-vyoma-sweep-to-loops` (stops with `cannot infer dynamic collection bound for sweep axis 0`) and `--convert-vyoma-to-std` (segmentation fault) are assigned to Jeshwanth. O4, O6, O7 and O8 do not fire through the driver yet, so they have no tests; add them with the fix.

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
`-O0`, `-O1` and `-O2` are accepted but currently ignored: the output is identical at every level. `--no-domain-opts` and `--parallel` are also accepted and ignored. Stage 3 accepts `--emit-llvm` to write LLVM IR to standard output and `-o program` to lower, translate and link a native executable with the C runtime. Both require the backend build, `mlir-translate` and Clang.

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

Measure unoptimized baseline (V0) against incremental optimization levels (V1..V5):
```bash
./bench/run.sh
```
`bench/run.sh` compiles `bench/bench_optimizations.cpp` with g++ (OpenMP) into `build/bench_optimizations` and runs it. Parameters are `[satellites] [stations] [timesteps]`:
```bash
./bench/run.sh 72 16 500
```
It benchmarks the C++ kernels in `src/lowering/kernels.cpp`, not the MLIR pipeline output. Reference run (72 satellites, 16 stations, 500 steps, 20 threads; all stages found the same 7284 contacts):

| Stage | Wall time (ms) | Speedup vs V0 |
|---|---:|---:|
| V0 baseline | 371.93 | 1.00x |
| V1 +O1/O3 | 280.56 | 1.33x |
| V2 +O2 | 43.64 | 8.52x |
| V3 +O4 | 5.75 | 64.69x |
| V4 +O5 | 3.29 | 112.90x |
| V5 +O8 (OpenMP) | 14.08 | 26.42x |

V5 is slower than V4 at this problem size (thread overhead outweighs the work).

---

### Verifying Optimization Execution

To verify that each optimization actually executed on generated IR:
- **O1:** Check that invariant operations (`vyoma.frame_matrix`, `vyoma.station_position`) appear before `vyoma.sweep`.
- **O2:** Check that `vyoma.tabulate` appears before the sweep and `vyoma.lookup` is used in the sweep body.
- **O3:** Check that `vyoma.sat_position` has been replaced by `vyoma.orbit_prep` and `vyoma.orbit_eval`.
- **O4:** Check that `vyoma.elevation` comparisons are rewritten to `vyoma.sin_elevation` and constant sine thresholds.
- **O5:** Check that `vyoma.orbit_eval` has attribute `solver_mode = "circular" | "low_e" | "unrolled_fixed8"`.
- **O6:** Check that non-escaping `memref.alloca` slots and intermediate stores/loads have been eliminated.
- **O7:** Check that invariant `scf.if` conditions are hoisted above `vyoma.sweep`.
- **O8:** Check that parallel-safe sweeps carry `parallelized` and `parallel_runtime = "openmp"` attributes.

#### Observed on the existing front-end fixtures
Over the 38 fixtures in `tests/semantic/pass/vy/` and `tests/optimized-ast/pass/vy/`, only O3 and O5 show up. Only 9 of the 38 have a sweep, and the AST optimizer trims the body in only 3 of those. The others have no station, elevation or frame code in the sweep body, so O1, O2, O4, O6 and O8 have nothing to act on. Use the fixtures in `tests/optimizations/` to check those.

#### Observed with the sweep fixtures in `tests/optimizations/`
With a ground-station visibility sweep that keeps its body alive (`--no-ast-opt`, since the AST optimizer deletes bodies with no effect):

| Opt | Observed |
|---|---|
| O1 | `vyoma.frame_matrix` leaves the sweep body (folded into the tabulation) |
| O2 | `vyoma.tabulate` appears before the sweep, `vyoma.lookup` inside it |
| O3 | `sat_position` becomes `orbit_prep` + `orbit_eval` |
| O4 (required, Tier 1) | Not implemented yet: `vyoma.elevation` stays, no `vyoma.sin_elevation`. To do before the Nov 14 freeze. |
| O5 | `solver_mode = "unrolled_fixed8"` on the orbit evaluation |
| O6 (optional) | Not implemented yet |
| O7 (optional) | Not implemented yet |
| O8 (optional) | Not firing through the driver (off by default); a sweep with `print` is correctly not parallelized |

---

### Command Reference (every test and check)

All commands run from the repo root after the backend build (Section 2), binaries in `build-backend/`.

```bash
# Front-end suites use the front-end build and `build/vyoma`
cmake --build build --target test-frontend

# Backend suites (single-pass, codegen, optimization effects)
cmake --build build-backend --target test-backend
bash tests/run_pass_tests.sh         -b ./build-backend/vyoma-opt   # tests/passes/pass
bash tests/run_codegen_tests.sh      -b ./build-backend/vyoma       # goldens, flags, ecc_class, round-trip
bash tests/run_optimization_tests.sh -b ./build-backend/vyoma       # tests/optimizations/O*/{pass,fail}

# Benchmark (builds and runs bench/bench_optimizations.cpp)
./bench/run.sh 72 16 500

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
./build-backend/vyoma-opt --convert-vyoma-to-std a.mlir

# Before/after of the pipeline from a .vy file
./build-backend/vyoma --no-ast-opt --emit-mlir f.vy > before.mlir
./build-backend/vyoma --no-ast-opt --emit-opt-mlir f.vy > after.mlir && diff -u before.mlir after.mlir
```

Test-file formats: `tests/optimizations` and `tests/passes` use `NAME.check` with `+regex` (must match), `-regex` (must not), `<A|B` (first A before first B).

## Clean Build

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
