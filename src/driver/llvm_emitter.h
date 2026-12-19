#pragma once

#include <string>

#include "mlir/IR/BuiltinOps.h"

namespace vyoma::driver {

bool emitLLVM(mlir::ModuleOp module, const char *driverPath,
              const std::string &outputPath, bool compileNative,
              const std::string &eopPath, std::string &error);

}
