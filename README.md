## Build

Build the lexer and driver using:

```bash
make
```

The executable will be generated at:

```text
build/vyoma
```

## Run Lexer Tests

After building, run all lexer tests with:

```bash
./tests/run_lexer_tests.sh
```

To run only tests matching a name:

```bash
./tests/run_lexer_tests.sh units
```

For quiet output, showing only failures:

```bash
./tests/run_lexer_tests.sh -q
```

To specify a different `vyoma` executable:

```bash
./tests/run_lexer_tests.sh -b path/to/vyoma
```
