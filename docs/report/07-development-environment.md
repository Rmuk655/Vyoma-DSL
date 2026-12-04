# 7. Development Environment
Author: Praneeth Kodavati

## 7.1 Summary

| Item | Status | Note |
|---|---|---|
| Implementation language | Done | C++17, flex, bison (default C skeleton, compiled as C++), plus a small C runtime |
| Build system | Done | CMake (3.16+); a root `Makefile` builds the front end only |
| Backend toolchain | Done | MLIR, LLVM and Clang 21, enabled with `-DVYOMA_BUILD_BACKEND=ON` |
| Build directories | Done | `build/` (front end only), `build-backend/` (full compiler), `build-asan/` (AddressSanitizer) |
| Continuous integration | Done | `.github/workflows/ci.yml`; runs only on manual `workflow_dispatch` |
| Version control | Done | GitHub, one repository; work on branch `feature/vyoma-mlir-codegen`, to be merged into `main` |
| Clean-clone check | Done on 12 Nov 2026 | `scripts/check-clean-clone.py`, record in `tests/clean-clone-check.md`; to be repeated on the final commit |

Two binaries exist, and the difference matters:

| Binary | Built in | Contents |
|---|---|---|
| `build/vyoma` | `build/` | Front end only: lexer, parser, AST, semantic checker, AST optimizer (`--dump-*`, `--parse`, `--check`) |
| `build-backend/vyoma` | `build-backend/` | The full compiler: adds MLIR generation, domain passes, lowering, `--emit-mlir`, `--emit-opt-mlir`, `--emit-llvm` and `-o` |
| `build-backend/vyoma-opt` | `build-backend/` | The MLIR optimizer driver: one flag per domain pass, `--vyoma-pipeline`, lowering passes |

## 7.2 Prerequisites

The platform is Ubuntu 24.04 (WSL2 was used for development). The complete package list is in `requirements.txt`:

```bash
sudo apt install $(grep -vE '^\s*#|^\s*$' requirements.txt | awk '{print $1}')
make check-tools              # g++, flex, bison, cmake, make
make check-tools BACKEND=1    # also the MLIR 21 toolchain (mlir-opt-21, clang-21, ...)
```

The front end needs only g++ (C++17), flex 2.6+, bison 3.8+, cmake and make. The backend additionally needs `llvm-21-dev`, `libmlir-21-dev`, `mlir-21-tools`, `clang-21` and `llvm-21-tools`. CMake refuses to configure the backend unless LLVM and MLIR are major version 21. Ninja and `libomp-21-dev` are optional.

Build the backend from a checkout on the Linux filesystem: ODS and MLIR builds on a Windows-mounted path (`/mnt/c`) are very slow.

## 7.3 Building

Front end only (no MLIR needed):

```bash
cmake -S . -B build -G "Unix Makefiles"
cmake --build build              # produces build/vyoma
```

The root `Makefile` offers the same front end with `make` (and `make test`). Generated lexer and parser sources go to `build/`.

Full compiler:

```bash
cmake -S . -B build-backend -G Ninja -DVYOMA_BUILD_BACKEND=ON \
      -DMLIR_DIR=/usr/lib/llvm-21/lib/cmake/mlir -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build-backend      # produces build-backend/vyoma and build-backend/vyoma-opt
```

The `Unix Makefiles` generator works the same way (CI uses it). With the backend built:

```bash
./build-backend/vyoma --emit-mlir program.vy              # verified MLIR module
./build-backend/vyoma --emit-opt-mlir program.vy          # after the domain passes
./build-backend/vyoma --emit-llvm program.vy > program.ll
./build-backend/vyoma -o program program.vy && ./program  # native executable
```

`--emit-llvm` and `-o` call `mlir-translate` and `clang`; CMake records their paths (override with `VYOMA_CLANG_EXECUTABLE` and `VYOMA_MLIR_TRANSLATE_EXECUTABLE`). A clean build is `rm -rf build build-backend` followed by the commands above.

An AddressSanitizer build uses the same backend configuration with `-DCMAKE_CXX_FLAGS="-fsanitize=address -fno-omit-frame-pointer -g"` and `-DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address"`; CI does this in `build-backend` and `build-asan/` is the local equivalent.

## 7.4 Running the tests

```bash
make test        # six front-end suites with build/vyoma
make test-all    # front end, pass tests, codegen, optimization effects, regression, numeric reference, demos
```

`make test-all` needs `build-backend/vyoma` and `build-backend/vyoma-opt` and exits non-zero if any suite fails. `cmake --build build --target test-frontend` and `cmake --build build-backend --target test-backend` run the same front-end and backend groups through CMake; CTest also runs the two C runtime tests. Section 8 lists the suites and their counts.

## 7.5 Continuous integration

`.github/workflows/ci.yml` defines three jobs, started manually (`workflow_dispatch`) because automatic runs were disabled:

| Job | What it does |
|---|---|
| Frontend | Builds `build/vyoma` and runs the six front-end suites (`test-frontend`) |
| MLIR dialect backend | Installs LLVM/MLIR 21 from apt.llvm.org, builds the backend and runs `test-backend` (pass tests, codegen, optimization effects, regression, demos) |
| MLIR end-to-end (ASan) | Builds the backend with AddressSanitizer and runs `--emit-mlir` over every positive semantic and optimized-AST fixture, checking that a module is produced |

## 7.6 Version control and process

The source is on GitHub (`Rmuk655/Vyoma-DSL`). Each member commits their own work under their own name, since per-member authorship and lines of code are graded. Development of the backend happened on the feature branch `feature/vyoma-mlir-codegen`; `main` holds the front end. `build/`, `build-backend/`, `build-asan/` and generated lexer output are git-ignored.

## 7.7 Clean-clone validation

`scripts/check-clean-clone.py` commits a temporary snapshot of the working tree (including new files), clones it into an empty directory, builds both the front end and the backend from scratch, and runs every suite. The run of 12 Nov 2026 (LLVM/MLIR/Clang 21.1.8, GCC 13.3, Ubuntu 24.04, snapshot `5fff6ad`) passed: front end 203/203, runtime tests 2/2, pass tests, codegen and driver tests, optimization effects, native regression checks, and the five paper demos at `-O0`, `-O1`, `-O2` and `--no-domain-opts`. The suite counts have changed since (section 8: the six front-end suites now total 201 tests, the single-pass suite has 48), so the check is repeated on the final commit.
