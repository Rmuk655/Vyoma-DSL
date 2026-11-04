#pragma once

#include "mlir/IR/Dialect.h"
#include "mlir/Bytecode/BytecodeOpInterface.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/OpImplementation.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

namespace vyoma::dialect {

class VyomaDialect final : public mlir::Dialect {
public:
    explicit VyomaDialect(mlir::MLIRContext* context);

    static llvm::StringRef getDialectNamespace() { return "vyoma"; }

    mlir::Type parseType(mlir::DialectAsmParser &parser) const override;
    void printType(mlir::Type type, mlir::DialectAsmPrinter &printer) const override;
};

}  // namespace vyoma::dialect

#define GET_OP_CLASSES
#include "VyomaOps.h.inc"