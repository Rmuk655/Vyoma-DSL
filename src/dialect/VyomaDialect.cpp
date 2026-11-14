// The vyoma MLIR dialect: registers the ops generated from Vyoma.td, parses
// and prints Vyoma types (kept as opaque type strings such as
// `!vyoma.Array<Satellite>`) and holds the hand-written op verifiers.

#include "VyomaDialect.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/DialectImplementation.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/OpImplementation.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "llvm/Support/raw_ostream.h"

#define GET_OP_CLASSES
#include "VyomaOps.cpp.inc"

namespace vyoma::dialect {

namespace {

// Read one type back into its text form: a keyword with optional nested
// `<...>` arguments, or any builtin MLIR type.
mlir::ParseResult parseVyomaTypeString(mlir::DialectAsmParser &parser, std::string &typeStr) {
    llvm::StringRef keyword;
    if (succeeded(parser.parseOptionalKeyword(&keyword))) {
        typeStr += keyword.str();
        if (succeeded(parser.parseOptionalLess())) {
            typeStr += "<";
            bool first = true;
            do {
                if (!first) typeStr += ", ";
                first = false;
                std::string inner;
                if (failed(parseVyomaTypeString(parser, inner)))
                    return mlir::failure();
                typeStr += inner;
            } while (succeeded(parser.parseOptionalComma()));
            if (failed(parser.parseGreater()))
                return mlir::failure();
            typeStr += ">";
        }
        return mlir::success();
    }

    mlir::Type mlirType;
    mlir::OptionalParseResult typeResult = parser.parseOptionalType(mlirType);
    if (typeResult.has_value()) {
        if (failed(*typeResult))
            return mlir::failure();
        if (auto opq = mlir::dyn_cast<mlir::OpaqueType>(mlirType)) {
            typeStr += opq.getTypeData().str();
        } else {
            llvm::raw_string_ostream os(typeStr);
            os << mlirType;
        }
        return mlir::success();
    }

    return parser.emitError(parser.getCurrentLocation(), "expected Vyoma type or keyword");
}

}  // namespace

VyomaDialect::VyomaDialect(mlir::MLIRContext* context)
    : Dialect(getDialectNamespace(), context, mlir::TypeID::get<VyomaDialect>()) {
    addOperations<
#define GET_OP_LIST
#include "VyomaOps.cpp.inc"
        >();
    allowUnknownTypes();
}

mlir::Type VyomaDialect::parseType(mlir::DialectAsmParser &parser) const {
    std::string typeStr;
    if (failed(parseVyomaTypeString(parser, typeStr)))
        return mlir::Type();
    return mlir::OpaqueType::get(mlir::StringAttr::get(parser.getContext(), getDialectNamespace()), typeStr);
}

void VyomaDialect::printType(mlir::Type type, mlir::DialectAsmPrinter &printer) const {
    if (auto o = mlir::dyn_cast<mlir::OpaqueType>(type)) {
        printer << o.getTypeData();
    } else {
        printer << "unknown";
    }
}

// One block argument per axis, plus one for time when the sweep has a time grid.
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

// Operands: axis collection, optional dynamic count, then captured values.
// Body arguments: the axis element, then one per capture.
mlir::LogicalResult TabulateOp::verify() {
    if (getAxisIndex() < 0)
        return emitOpError("axis_index must be non-negative");
    if (getOperation()->getNumOperands() == 0)
        return emitOpError("requires an axis collection operand");
    if (getElementCount().has_value() && getElementCount().value() <= 0)
        return emitOpError("element_count must be positive");
    if (getOperation()->getNumRegions() != 1 || getBody().empty())
        return emitOpError("requires a tabulation body");
    mlir::Block& body = getBody().front();
    if (body.getNumArguments() == 0 || !body.getTerminator() ||
        !mlir::isa<TabulateYieldOp>(body.getTerminator()))
        return emitOpError("requires an axis argument and a tabulation yield");
    if (getOperation()->hasAttr("has_dynamic_count") &&
        (getOperation()->getNumOperands() < 2 ||
         !getOperation()->getOperand(1).getType().isIndex()))
        return emitOpError("dynamic element count must be an index operand");
    unsigned countOperand = 1 + getOperation()->hasAttr("has_dynamic_count");
    if (body.getNumArguments() !=
        1 + getOperation()->getNumOperands() - countOperand)
        return emitOpError("region arguments must match the axis value and captures");
    if (body.getTerminator()->getNumOperands() != 1)
        return emitOpError("tabulation yield requires one value");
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
