# Vyoma Compiler

## Prerequisites

Make sure the following are installed:

- C++17 compiler (`g++`)
- Flex
- CMake 3.16+

Check the installed versions:

```bash
g++ --version
flex --version
cmake --version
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

This runs the complete lexer test suite.

Expected result:

```text
------------------------------------------
passed 20 / 20
all tests passed
```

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