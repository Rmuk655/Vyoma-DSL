#pragma once

#include "mlir/Pass/Pass.h"

namespace vyoma::lowering {

// Lowers vyoma.sweep to scf.for / scf.parallel loops
std::unique_ptr<mlir::Pass> createSweepToLoopsPass();

} // namespace vyoma::lowering
