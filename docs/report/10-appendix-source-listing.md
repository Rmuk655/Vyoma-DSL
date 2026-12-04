# 10. Appendix: Complete Source Listing

The complete source listing is in `source-listing.pdf` next to this file (311 pages). It holds every compiler, runtime, build, test-script and benchmark source file, with a file header and line numbers on each line, and a table of contents.

| Item | Value |
|---|---|
| Commit | `0947745` (`feature/vyoma-mlir-codegen`) |
| Files | 71: `src/`, `runtime/`, `CMakeLists.txt`, `Makefile`, `Makefile.tests`, `scripts/`, `tests/*.sh`, `tests/*.py`, `tests/reference/*.py`, `bench/*.sh`, `bench/*.py`, `bench/*.cpp` |
| Lines | 18,042 |
| Not listed | Generated files (`lex.yy.c`, bison output, TableGen `.inc`), test inputs and expected-output files |

The listing is generated, never hand-copied. Only committed content is listed:

```sh
python3 docs/report/make-listing.py <commit>   # writes docs/report/source-listing.html
```

The HTML is then printed to `source-listing.pdf` from a browser.
