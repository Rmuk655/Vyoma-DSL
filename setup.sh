#!/usr/bin/env bash
# Installs the build tools (Ubuntu 24.04 / WSL2) and builds the Vyoma compiler.
#
# Usage: ./setup.sh [--no-install] [--frontend-only] [--jobs N]
#   --no-install     skip apt; only check the tools and build
#   --frontend-only  build only the front end (lexer, parser, semantic analysis) in build/
#   --jobs N         parallel build jobs (default 4)
#
# Result: build/vyoma (front end) and, unless --frontend-only, build-backend/vyoma and
# build-backend/vyoma-opt (full compiler with the MLIR backend).
set -euo pipefail

cd "$(dirname "$0")"

install=1
backend=1
jobs=4
while [ $# -gt 0 ]; do
  case "$1" in
    --no-install) install=0 ;;
    --frontend-only) backend=0 ;;
    --jobs) shift; jobs="${1:?--jobs needs a number}" ;;
    -h|--help) sed -n '2,10p' "$0"; exit 0 ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
  shift
done

LLVM=/usr/lib/llvm-21

if [ "$install" = 1 ]; then
  # Package names come from requirements.txt (one per line, comments after '#').
  packages=$(grep -vE '^\s*#|^\s*$' requirements.txt | awk '{print $1}')
  if [ "$backend" = 0 ]; then
    packages="g++ flex bison cmake make ninja-build"
  fi
  sudo apt-get update
  # shellcheck disable=SC2086
  sudo apt-get install -y $packages || {
    echo "apt could not install every package. LLVM/MLIR 21 may need the apt.llvm.org" >&2
    echo "repository: https://apt.llvm.org (llvm.sh 21), then run ./setup.sh again." >&2
    exit 1
  }
fi

if [ "$backend" = 1 ]; then
  bash scripts/check-requirements.sh --backend
else
  bash scripts/check-requirements.sh
fi

# Use Ninja for a new build directory when it is installed; an existing directory keeps its generator.
generator_for() {
  if [ ! -f "$1/CMakeCache.txt" ] && command -v ninja >/dev/null 2>&1; then echo "-GNinja"; fi
}

echo "building the front end in build/"
# shellcheck disable=SC2046
cmake -S . -B build $(generator_for build)
cmake --build build -j "$jobs"

if [ "$backend" = 1 ]; then
  echo "building the full compiler in build-backend/"
  # shellcheck disable=SC2046
  cmake -S . -B build-backend $(generator_for build-backend) -DVYOMA_BUILD_BACKEND=ON \
        -DMLIR_DIR="$LLVM/lib/cmake/mlir" -DLLVM_DIR="$LLVM/lib/cmake/llvm"
  cmake --build build-backend -j "$jobs"
  echo "done: ./build-backend/vyoma -o ground_access examples/01_ground_access.vy && ./ground_access"
else
  echo "done: ./build/vyoma --check examples/01_ground_access.vy"
fi
