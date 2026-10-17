#!/usr/bin/env bash
# Prints which build tools are present. Exit status 1 if a required one is missing.
# Usage: scripts/check-requirements.sh [--backend]   (--backend also requires the MLIR 21 toolchain)
LLVM=/usr/lib/llvm-21
missing=0
check() {  # name, command, required(1/0)
  if command -v "$2" >/dev/null 2>&1; then printf "  ok       %s\n" "$1"
  elif [ "$3" = 1 ]; then printf "  MISSING  %s\n" "$1"; missing=1
  else printf "  optional %s (not installed)\n" "$1"; fi
}
echo "front end:"
check "g++" g++ 1; check "flex" flex 1; check "bison" bison 1; check "cmake" cmake 1; check "make" make 1
echo "backend (MLIR 21):"
need=0; [ "$1" = "--backend" ] && need=1
check "mlir-opt-21" mlir-opt-21 $need; check "mlir-translate-21" mlir-translate-21 $need
check "mlir-tblgen-21" mlir-tblgen-21 $need; check "clang-21" clang-21 $need; check "FileCheck-21" FileCheck-21 $need
if [ -f $LLVM/lib/cmake/mlir/MLIRConfig.cmake ]; then echo "  ok       MLIRConfig.cmake"
elif [ $need = 1 ]; then echo "  MISSING  MLIRConfig.cmake (libmlir-21-dev)"; missing=1
else echo "  optional MLIRConfig.cmake (libmlir-21-dev)"; fi
echo "optional:"
check "ninja" ninja 0
if echo '#include <omp.h>' | clang-21 -fopenmp -x c -E - >/dev/null 2>&1; then echo "  ok       OpenMP (libomp-21-dev)"
else echo "  optional OpenMP (libomp-21-dev) (not installed)"; fi
[ $missing = 0 ] && echo "all required tools present" || echo "install the missing packages: see requirements.txt"
exit $missing
