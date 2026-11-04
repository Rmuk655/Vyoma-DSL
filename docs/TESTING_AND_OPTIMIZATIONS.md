# Vyoma-DSL: Testing and Optimizations Guide

This document describes how to build, test, optimize, and benchmark the Vyoma-DSL compiler, dialect, and optimization pipeline (O1–O8).

---

## 1. Prerequisites and Installation

### Frontend & Runtime Dependencies (Ubuntu 24.04):
```bash
sudo apt-get update
sudo apt-get install -y g++ flex bison cmake make python3 libomp-dev
```

### MLIR Backend Dependencies (LLVM/MLIR 21):
Per `.github/workflows/ci.yml`:
```bash
wget -q https://apt.llvm.org/llvm.sh
chmod +x llvm.sh
sudo ./llvm.sh 21
sudo apt-get update
sudo apt-get install -y llvm-21-dev libmlir-21-dev mlir-21-tools clang-21 llvm-21-tools
```

---

## 2. Configuring and Building

### Standard Build (Frontend, Runtime, Numerical Kernels, and Optimization Harness):
```bash
cmake -S . -B build -G "Unix Makefiles"
cmake --build build --parallel
```

### Backend Build (with MLIR 21 enabled):
```bash
cmake -S . -B build-backend -G "Unix Makefiles" \
      -DVYOMA_BUILD_BACKEND=ON \
      -DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir \
      -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build-backend --parallel
```

---

## 3. Running All Tests

Execute the complete regression test suite:
```bash
make -C build test
```
This automatically runs:
- Parser regression suite (73 tests): `bash tests/run_parser_tests.sh -b ./build/vyoma`
- AST validation suite (35 tests): `bash tests/run_ast_tests.sh -b ./build/vyoma`
- Semantic analysis suite (40 tests): `bash tests/run_semantic_tests.sh -b ./build/vyoma`
- Codegen suite (6 tests): `bash tests/run_codegen_tests.sh ./build/vyoma`
- Optimization & Numerical verification suite: `bash tests/run_optimization_tests.sh ./build/vyoma`

---

## 4. Running Individual O1–O8 Tests

The test suite is organized under `tests/optimizations/O<N>/`:
- `pass/`: valid MLIR test inputs.
- `fail/`: unsafe or non-optimizable test inputs (demonstrates safe rejection / fallback).
- `expected/`: expected transformed MLIR after pass execution.
- `vy/`: corresponding Vyoma DSL program.

### Running pass tests individually with `vyoma-opt`:
```bash
# O1: Sweep scheduling & loop-invariant hoisting
./build/vyoma-opt --vyoma-sweep-schedule tests/optimizations/O1/pass/01_sweep_hoist_pure.mlir

# O2: Per-axis tabulation and buffer lookup
./build/vyoma-opt --vyoma-tabulate tests/optimizations/O2/pass/01_tabulate_single_axis.mlir

# O3: Orbit preparation and evaluation split
./build/vyoma-opt --vyoma-orbit-split tests/optimizations/O3/pass/01_orbit_split.mlir

# O4: Elevation strength reduction
./build/vyoma-opt --vyoma-strength-reduce tests/optimizations/O4/pass/01_elevation_reduce.mlir

# O5: Kepler solver specialization
./build/vyoma-opt --vyoma-kepler-specialize tests/optimizations/O5/pass/01_kepler_specialize_circular.mlir

# O6: Mem2Reg Lite (slot promotion)
./build/vyoma-opt --vyoma-mem2reg-lite tests/optimizations/O6/pass/01_mem2reg_safe.mlir

# O7: When condition hoisting
./build/vyoma-opt --vyoma-when-hoist tests/optimizations/O7/pass/01_when_hoist_invariant.mlir

# O8: Parallel sweep lowering
./build/vyoma-opt --vyoma-parallel-sweep tests/optimizations/O8/pass/01_parallel_sweep_safe.mlir
```

### Running C++ Numerical & Equivalence Verification Suite:
```bash
./build/test_optimizations
```

---

## 5. Running the Compiler with Optimization Levels

### Emitting Unoptimized MLIR (Baseline -O0):
```bash
./build/vyoma --emit-mlir program.vy
```

### Emitting Optimized MLIR (Domain Optimizations O1–O8):
```bash
./build/vyoma --emit-opt-mlir -O2 program.vy
```

### Running the Full Pipeline via `vyoma-opt`:
```bash
./build/vyoma-opt --vyoma-pipeline program.mlir
```

---

## 6. Viewing Before-and-After MLIR

To inspect before-and-after transformations:
```bash
# 1. Generate unoptimized baseline MLIR
./build/vyoma --emit-mlir tests/optimizations/O4/vy/01_elevation_reduce.vy > before.mlir

# 2. Run domain optimizations and inspect transformed MLIR
./build/vyoma --emit-opt-mlir -O2 tests/optimizations/O4/vy/01_elevation_reduce.vy > after.mlir

# 3. View diff
diff -u before.mlir after.mlir
```

---

## 7. Running Benchmarks

Measure unoptimized baseline (V0) against incremental optimization levels (V1..V5):
```bash
./bench/run.sh
```
Or run with custom parameters `[satellites] [stations] [timesteps]`:
```bash
./build/bench_optimizations 72 16 500
```

---

## 8. Verifying Optimization Execution

To verify that each optimization actually executed on generated IR:
- **O1:** Check that invariant operations (`vyoma.frame_matrix`, `vyoma.station_position`) appear before `vyoma.sweep`.
- **O2:** Check that `vyoma.tabulate` appears before the sweep and `vyoma.lookup` is used in the sweep body.
- **O3:** Check that `vyoma.sat_position` has been replaced by `vyoma.orbit_prep` and `vyoma.orbit_eval`.
- **O4:** Check that `vyoma.elevation` comparisons are rewritten to `vyoma.sin_elevation` and constant sine thresholds.
- **O5:** Check that `vyoma.orbit_eval` has attribute `solver_mode = "circular" | "low_e" | "unrolled_fixed8"`.
- **O6:** Check that non-escaping `memref.alloca` slots and intermediate stores/loads have been eliminated.
- **O7:** Check that invariant `scf.if` conditions are hoisted above `vyoma.sweep`.
- **O8:** Check that parallel-safe sweeps carry `parallelized` and `parallel_runtime = "openmp"` attributes.
