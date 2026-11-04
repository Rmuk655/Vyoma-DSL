#include "VyomaDialect.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/OpImplementation.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

#define GET_OP_CLASSES
#include "VyomaOps.cpp.inc"

namespace vyoma::dialect {

VyomaDialect::VyomaDialect(mlir::MLIRContext* context)
    : Dialect(getDialectNamespace(), context, mlir::TypeID::get<VyomaDialect>()) {
    addOperations<
#define GET_OP_LIST
#include "VyomaOps.cpp.inc"
        >();
}

mlir::LogicalResult SweepOp::verify() {
    auto nAxes = getOperation()->getAttrOfType<mlir::IntegerAttr>("n_axes");
    if (!nAxes || nAxes.getInt() < 0)
        return emitOpError("requires a non-negative 'n_axes' attribute");

    mlir::Region& body = getOperation()->getRegion(0);
    if (body.empty())
        return emitOpError("requires a non-empty region");

    const unsigned expectedArgs =
        static_cast<unsigned>(nAxes.getInt()) +
        (getOperation()->hasAttr("has_time") ? 1u : 0u);
    if (body.front().getNumArguments() != expectedArgs)
        return emitOpError("region argument count must match sweep axes");

    return mlir::success();
}

mlir::LogicalResult TimeGridOp::verify() {
    if (getOperation()->getNumOperands() != 3)
        return emitOpError("requires 3 operands (start, end, step)");
    return mlir::success();
}

mlir::LogicalResult TabulateOp::verify() {
    if (getAxisIndex() < 0)
        return emitOpError("axis_index must be non-negative");
    if (getElementCount().has_value() && getElementCount().value() <= 0)
        return emitOpError("element_count must be positive");
    return mlir::success();
}

mlir::LogicalResult LookupOp::verify() {
    if (getOperation()->getNumOperands() != 2)
        return emitOpError("requires 2 operands (buffer, index)");
    if (getUpperBound().has_value() && getUpperBound().value() <= 0)
        return emitOpError("upper_bound must be positive");
    return mlir::success();
}

}  // namespace vyoma::dialect