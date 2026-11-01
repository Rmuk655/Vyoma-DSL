#pragma once

#include "mlir/IR/Dialect.h"

namespace vyoma::dialect {

class VyomaDialect final : public mlir::Dialect {
public:
    explicit VyomaDialect(mlir::MLIRContext* context);

    static llvm::StringRef getDialectNamespace() { return "vyoma"; }
};

}  // namespace vyoma::dialect