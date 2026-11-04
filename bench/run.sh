#!/usr/bin/env bash
# run.sh -- build and run the Vyoma optimization benchmark suite
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
BUILD_DIR="$ROOT/build"

mkdir -p "$BUILD_DIR"

echo "Compiling Vyoma benchmark suite..."
g++ -O3 -march=native -fopenmp -std=c++17 \
    "$HERE/bench_optimizations.cpp" \
    "$ROOT/src/lowering/kernels.cpp" \
    "$ROOT/runtime/vyoma_rt.c" \
    -I"$ROOT/runtime" -I"$ROOT/src" -lm \
    -o "$BUILD_DIR/bench_optimizations"

echo "Running benchmark (72 satellites, 16 stations, 500 time steps)..."
"$BUILD_DIR/bench_optimizations" "${1:-72}" "${2:-16}" "${3:-500}"
