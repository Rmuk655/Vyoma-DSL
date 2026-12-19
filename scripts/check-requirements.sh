#!/usr/bin/env bash
# Prints which build tools are present. Exit status 1 if a required one is missing.
# Usage: scripts/check-requirements.sh [--backend] [--llvm-prefix DIR]   (--backend also requires the MLIR 21 toolchain)
#   --llvm-prefix DIR  LLVM/MLIR 21 under DIR with unsuffixed tool names (conda environment, setup.sh --conda)
LLVM=/usr/lib/llvm-21
sfx=-21
need=0; filecheck=1
while [ $# -gt 0 ]; do
  case "$1" in
    --backend) need=1 ;;
    # conda-forge has no FileCheck package; no test suite uses it.
    --llvm-prefix) shift; LLVM="${1:?--llvm-prefix needs a directory}"; sfx=; filecheck=0 ;;
  esac
  shift
done
missing=0
check() {  # name, command, required(1/0)
  if command -v "$2" >/dev/null 2>&1; then printf "  ok       %s\n" "$1"
  elif [ "$3" = 1 ]; then printf "  MISSING  %s\n" "$1"; missing=1
  else printf "  optional %s (not installed)\n" "$1"; fi
}
echo "front end:"
check "g++" g++ 1; check "flex" flex 1; check "bison" bison 1; check "cmake" cmake 1; check "make" make 1
echo "backend (MLIR 21):"
check "mlir-opt$sfx" "mlir-opt$sfx" $need; check "mlir-translate$sfx" "mlir-translate$sfx" $need
check "mlir-tblgen$sfx" "mlir-tblgen$sfx" $need; check "clang$sfx" "clang$sfx" $need
check "FileCheck$sfx" "FileCheck$sfx" $((need * filecheck))
if [ -f $LLVM/lib/cmake/mlir/MLIRConfig.cmake ]; then echo "  ok       MLIRConfig.cmake"
elif [ $need = 1 ]; then echo "  MISSING  MLIRConfig.cmake (libmlir-21-dev)"; missing=1
else echo "  optional MLIRConfig.cmake (libmlir-21-dev)"; fi
echo "optional:"
check "ninja" ninja 0
if echo '#include <omp.h>' | "clang$sfx" -fopenmp -x c -E - >/dev/null 2>&1; then echo "  ok       OpenMP (libomp-21-dev)"
else echo "  optional OpenMP (libomp-21-dev) (not installed)"; fi
[ $missing = 0 ] && echo "all required tools present" || echo "install the missing packages: see requirements.txt"
exit $missing
