#!/usr/bin/env bash
# Compiler-produced V0-V3 binaries, driver -O0/-O2, and isolated step skipping.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
if [[ ${1:-} == --kernels ]]; then
    shift
    exec bash "$ROOT/bench/run_kernels.sh" "$@"
fi
exec python3 "$ROOT/bench/run.py" "$@"
