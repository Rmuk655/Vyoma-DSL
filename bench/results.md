# Compiler benchmark results

Measured 2026-11-12T22:01:12+05:30 on AMD Ryzen 7 7840HS w/ Radeon 780M Graphics.
Ubuntu clang version 21.1.8 (++20251221032922+2078da43e25a-1~exp1~20251221153059.70); MLIR/LLVM 21. Baseline commit `2d74dd1` plus this working tree.

8 satellites × 8 stations × 8641 epochs at 10 seconds. All configurations compile the same generated Vyoma source. Every warmup and timed run produced identical stdout (32076 lines; SHA-256 `e8912c091ae4e6a01c21ee61793309462bc0b96db371c8632653cf3160a1d6c2`).

Two warmups, then 7 runs per configuration in shuffled order. Wall times include process startup and captured output, exclude compilation, and use Clang -O2 throughout. Reported times use uninstrumented executables.

| Configuration | Median ms | Min ms | Max ms | Speedup vs V0 |
|---|---:|---:|---:|---:|
| V0 | 151.444 | 148.143 | 160.298 | 1.00× |
| V1 | 149.777 | 148.099 | 159.028 | 1.01× |
| V2 | 143.241 | 141.450 | 152.230 | 1.06× |
| V3 | 139.171 | 137.991 | 148.218 | 1.09× |
| V3+skip | 42.853 | 42.378 | 46.023 | 3.53× |
| driver-O0 | 150.651 | 148.214 | 158.840 | 1.01× |
| driver-O2 | 37.138 | 36.583 | 38.715 | 4.08× |

V0: canonicalization baseline. V1: orbit split (O3), slot promotion, canonicalization/CSE, sweep scheduling (O1). V2: V1 plus per-axis tabulation (O2). V3: V2 plus elevation strength reduction (O4, applied before tabulation). V3+skip adds only predictive step skipping before tabulation. Driver rows use the actual `vyoma -O0` / `vyoma -O2` pipelines; their -O2 pipeline also enables O5–O7.

Direct driver -O2 speedup over driver -O0: **4.06×**. Isolated skip speedup over V3: **3.25×**.

Separate instrumented binaries counted **553,024** elevation predicates without skipping and **137,090** with skipping (**75.2% fewer**). Instrumentation is inserted after loop construction and also checks identical stdout.

Reproduce with `bash bench/run.sh --compiler build-backend/vyoma`. Use `--satellites`, `--stations`, `--steps` and `--repetitions` to change the workload. Generated source, MLIR, LLVM IR and binaries remain in `build/bench-compiler/`; raw samples, toolchain details and command arrays are in [results.json](results.json). Tool paths can be supplied through `VYOMA_CLANG_EXECUTABLE` and `VYOMA_MLIR_TRANSLATE_EXECUTABLE`.

These measurements apply to this machine and workload. Print I/O and process startup limit speedups; short runs are noisy. Per-axis tabulation still computes full tables even when time steps are skipped. The handwritten C++ kernels remain separately available through `bash bench/run.sh --kernels`.
