#pragma once

#include "mlir/Pass/Pass.h"

namespace vyoma::lowering {

// Lowers the standard MLIR dialects used by Vyoma to the LLVM dialect.
std::unique_ptr<mlir::Pass> createConvertStandardToLLVMPass();

} // namespace vyoma::lowering
