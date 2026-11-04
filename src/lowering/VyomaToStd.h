#pragma once

#include "mlir/Pass/Pass.h"

namespace vyoma::lowering {

// Lowers remaining domain operations to arith/math/vector/func
std::unique_ptr<mlir::Pass> createVyomaToStdPass();

} // namespace vyoma::lowering
