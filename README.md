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

When the backend is enabled, `--emit-mlir` runs parsing, semantic analysis, AST
optimization, and MLIR generation, then prints the verified MLIR module:

```bash
cmake -S . -B build -DVYOMA_BUILD_BACKEND=ON
cmake --build build
./build/vyoma --emit-mlir tests/<example>.vy
```

The backend currently emits MLIR only; lowering to LLVM and native executable
generation are separate planned stages.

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
cmake --build build --target test
```

Or from inside `build/`:

```bash
make test
```

This runs five suites: the lexer suite (`tests/lexer`, 20 tests), the parser smoke suite
(`tests/parser`, 17), the parser requirement suite (`tests/vyoma_parser_tests`, 65), the
AST golden suite (`tests/ast`, 35), and the initial semantic suite (`tests/semantic`, 14).
Each prints `passed N / N`; all suites must end with `all tests passed`.

To run one suite: `tests/run_lexer_tests.sh`, `tests/run_parser_tests.sh`,
`tests/run_vyoma_parser_tests.sh`, `tests/run_ast_tests.sh`, or
`tests/run_semantic_tests.sh` (all take `-b build/vyoma` and a name filter).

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
cmake --build build --target test
```

Or, equivalently, after configuring:

```bash
cd build
make
make test
```