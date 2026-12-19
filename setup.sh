#!/usr/bin/env bash
# Installs the build tools (Ubuntu 24.04 / WSL2) and builds the Vyoma compiler.
#
# Usage: ./setup.sh [--no-install] [--frontend-only] [--jobs N] [--conda]
#   --no-install     skip apt; only check the tools and build
#   --frontend-only  build only the front end (lexer, parser, semantic analysis) in build/
#   --jobs N         parallel build jobs (default 4)
#   --conda          no sudo: get the compilers and LLVM/MLIR 21 from conda-forge into a micromamba
#                    environment ($VYOMA_CONDA_PREFIX, default ~/.vyoma-env) instead of apt
#
# Result: build/vyoma (front end) and, unless --frontend-only, build-backend/vyoma and
# build-backend/vyoma-opt (full compiler with the MLIR backend). VYOMA_BUILD_DIR and VYOMA_BACKEND_DIR
# choose other directory names.
set -euo pipefail

cd "$(dirname "$0")"

install=1
backend=1
jobs=4
conda=0
while [ $# -gt 0 ]; do
  case "$1" in
    --no-install) install=0 ;;
    --frontend-only) backend=0 ;;
    --jobs) shift; jobs="${1:?--jobs needs a number}" ;;
    --conda) conda=1 ;;
    -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
  shift
done

LLVM=/usr/lib/llvm-21
build="${VYOMA_BUILD_DIR:-build}"
build_backend="${VYOMA_BACKEND_DIR:-build-backend}"
check_args=()
backend_args=()

if [ "$conda" = 1 ]; then
  # Everything from conda-forge into one environment; no apt, no sudo. micromamba (one static
  # binary) is downloaded to ~/.local/bin if it is not on PATH.
  LLVM="${VYOMA_CONDA_PREFIX:-$HOME/.vyoma-env}"
  if [ "$install" = 1 ] && [ ! -x "$LLVM/bin/mlir-opt" ]; then
    mamba=$(command -v micromamba || echo "$HOME/.local/bin/micromamba")
    if [ ! -x "$mamba" ]; then
      echo "downloading micromamba to $mamba"
      mkdir -p "$(dirname "$mamba")"
      if command -v wget >/dev/null 2>&1; then fetch="wget -qO-"; else fetch="curl -fsSL"; fi
      $fetch https://micro.mamba.pm/api/micromamba/linux-64/latest | tar -xj -O bin/micromamba > "$mamba"
      chmod +x "$mamba"
    fi
    "$mamba" create -y -p "$LLVM" -c conda-forge --override-channels \
      cxx-compiler c-compiler flex bison cmake ninja make \
      llvmdev=21.1.8 libmlir=21.1.8 mlir=21.1.8 clang=21.1.8 llvm-tools=21.1.8
  fi
  export PATH="$LLVM/bin:$PATH"
  check_args=(--llvm-prefix "$LLVM")
  backend_args=(-DVYOMA_CLANG_EXECUTABLE="$LLVM/bin/clang" -DVYOMA_MLIR_TRANSLATE_EXECUTABLE="$LLVM/bin/mlir-translate")
  if [ "$install" = 1 ] && [ "$backend" = 1 ]; then
    # GMAT ("run:" lines in requirements.txt) needs no sudo either.
    grep -vE '^\s*#' requirements.txt | sed -n 's/.*run:[[:space:]]*\([^[:space:]]*\).*/\1/p' | while read -r script; do
      bash "$script"
    done
  fi
  install=0
fi

if [ "$install" = 1 ]; then
  # Package names come from requirements.txt (one per line, comments after '#'); "run:" lines are scripts, not packages.
  packages=$(grep -vE '^\s*#|^\s*$|run:' requirements.txt | awk '{print $1}')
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
  if [ "$backend" = 1 ]; then
    # Non-apt requirements: lines with "run: <script>" in requirements.txt (GMAT: scripts/get-gmat.sh).
    grep -vE '^\s*#' requirements.txt | sed -n 's/.*run:[[:space:]]*\([^[:space:]]*\).*/\1/p' | while read -r script; do
      bash "$script"
    done
  fi
fi

if [ "$backend" = 1 ]; then
  bash scripts/check-requirements.sh --backend "${check_args[@]}"
else
  bash scripts/check-requirements.sh "${check_args[@]}"
fi

# Use Ninja for a new build directory when it is installed; an existing directory keeps its generator.
generator_for() {
  if [ ! -f "$1/CMakeCache.txt" ] && command -v ninja >/dev/null 2>&1; then echo "-GNinja"; fi
}

echo "building the front end in $build/"
# shellcheck disable=SC2046
cmake -S . -B "$build" $(generator_for "$build")
cmake --build "$build" -j "$jobs"

if [ "$backend" = 1 ]; then
  echo "building the full compiler in $build_backend/"
  # shellcheck disable=SC2046
  cmake -S . -B "$build_backend" $(generator_for "$build_backend") -DVYOMA_BUILD_BACKEND=ON \
        -DMLIR_DIR="$LLVM/lib/cmake/mlir" -DLLVM_DIR="$LLVM/lib/cmake/llvm" "${backend_args[@]}"
  cmake --build "$build_backend" -j "$jobs"
  echo "done: ./$build_backend/vyoma -o ground_access examples/01_ground_access.vy && ./ground_access"
else
  echo "done: ./$build/vyoma --check examples/01_ground_access.vy"
fi
