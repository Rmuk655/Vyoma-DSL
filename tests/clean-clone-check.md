# Clean-clone validation — 12 November 2026

Passed using LLVM/MLIR/Clang 21.1.8 and GCC 13.3 on Ubuntu 24.04.

A temporary commit captured the current source, including new files, on top of
`2d74dd1`. A second clone of that snapshot started with an empty build tree and a
clean Git status. The original repository's index and commits were not changed.
Every tracked source file in the validated clone was compared byte for byte with
the working source afterward; the clone remained clean. This record was added
after validation.

Snapshot: `5fff6ad8daa49f7a319f4b5d1f301365c98daab4`.

| Check | Result |
|---|---|
| Fresh frontend CMake configure/build | Passed |
| Root `make test` | 203/203 across six frontend suites |
| Fresh backend CMake configure/build | Passed |
| CTest runtime tests | 2/2 |
| Backend single-pass tests | 43 passed, 0 failures, 0 known gaps |
| Backend codegen/driver/reference tests | 81/81 |
| Optimization-effect tests | 13 passed, 0 failures, 0 known gaps |
| Native regression checks | All 15 passed |
| Paper demos | All five match at -O0, -O1, -O2 and --no-domain-opts |

Reproduce with `python3 scripts/check-clean-clone.py --jobs 3` after installing
the prerequisites. This run used the locally extracted LLVM toolchain:

```bash
export LD_LIBRARY_PATH=/tmp/vyoma-llvm21/usr/lib/x86_64-linux-gnu
python3 scripts/check-clean-clone.py --jobs 3 \
  --llvm-prefix /tmp/vyoma-llvm21/usr/lib/llvm-21 \
  --work-dir /tmp/vyoma-clean-final
```

The completed snapshot, clone and full log are retained in
`/tmp/vyoma-clean-final/`; choose a new `--work-dir` when rerunning.
Validation log SHA-256: `d7027f045b538e6e4e5de2bd08b133336f9091300878993687493ee6acf26ecc`.
