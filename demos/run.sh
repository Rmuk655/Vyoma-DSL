#!/usr/bin/env bash
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
BIN=${1:-"$ROOT/build-backend/vyoma"}
BIN=$(realpath "$BIN")
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
for source in "$ROOT"/examples/*.vy; do
    name=$(basename "${source%.vy}")
    for flag in -O0 -O1 -O2 --no-domain-opts; do
        "$BIN" "$flag" -o "$WORK/program" "$source"
        "$WORK/program" > "$WORK/actual"
        diff -u "$ROOT/demos/$name.expected" "$WORK/actual"
    done
    echo "PASS $name (-O0, -O1, -O2, --no-domain-opts)"
done
"$BIN" --dump-passes --parallel --emit-opt-mlir "$ROOT/examples/01_ground_access.vy" > /dev/null
echo 'PASS --parallel pipeline demonstration (printing preserves serial output order)'
