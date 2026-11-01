#include "VyomaDialect.h"

#include "mlir/IR/OpDefinition.h"

#define GET_OP_CLASSES
#include "VyomaOps.h.inc"
#include "VyomaOps.cpp.inc"

namespace vyoma::dialect {

VyomaDialect::VyomaDialect(mlir::MLIRContext* context)
    : Dialect(getDialectNamespace(), context, mlir::TypeID::get<VyomaDialect>()) {
    addOperations<
#define GET_OP_LIST
#include "VyomaOps.cpp.inc"
        >();
}

}  // namespace vyoma::dialect