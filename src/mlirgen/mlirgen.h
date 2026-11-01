#pragma once

#include "llvm/ADT/StringRef.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/Support/LogicalResult.h"

namespace mlir {
class MLIRContext;
class RewritePatternSet;
}  // namespace mlir

class ProgramNode;

namespace vyoma {
namespace mlirgen {
void prepareContext(mlir::MLIRContext& ctx);
mlir::OwningOpRef<mlir::ModuleOp> generate(mlir::MLIRContext& ctx,
                                           ProgramNode* root,
                                           llvm::StringRef sourceName = "<vyoma>");

void registerDomainOptimizations(mlir::RewritePatternSet& patterns);

mlir::LogicalResult runDomainOptimizations(mlir::ModuleOp module);

}  // namespace mlirgen
}  // namespace vyoma
