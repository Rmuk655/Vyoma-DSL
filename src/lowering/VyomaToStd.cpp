// convert-vyoma-to-std: lowers every remaining vyoma op and type to standard
// dialects (arith, math, memref, vector, scf, func) and calls into the C
// runtime. Domain values get fixed layouts: an orbit is a vector<7xf64>
// (a, e, i, raan, argp, mean anomaly, epoch) and ground assets and satellites
// are f64 rows (see the *FieldIndex helpers).

#include "VyomaToStd.h"
#include "TypeConverter.h"
#include "dialect/VyomaDialect.h"
#include "kernels.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/Math/IR/Math.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/IRMapping.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/DialectConversion.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/SmallVector.h"

#include <algorithm>
#include <cstdint>
#include <string>

namespace vyoma::lowering {

namespace {

mlir::Value f64Constant(mlir::Location loc, double value, mlir::PatternRewriter& rewriter);
mlir::Value indexConstant(mlir::Location loc, int64_t value, mlir::PatternRewriter& rewriter);
mlir::Value makeVector(mlir::Location loc, llvm::ArrayRef<mlir::Value> values,
                       mlir::PatternRewriter& rewriter);

// Lowers vyoma.distance to Euclidean distance: sqrt(sum((a - b)^2))
struct DistanceOpLowering : public mlir::OpRewritePattern<vyoma::dialect::DistanceOp> {
    explicit DistanceOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::DistanceOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::DistanceOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value a = op.getLhs();
        mlir::Value b = op.getRhs();
        auto aType = mlir::dyn_cast<mlir::VectorType>(a.getType());
        auto bType = mlir::dyn_cast<mlir::VectorType>(b.getType());
        if (!aType || !bType || aType.getNumElements() != 3 ||
            bType.getNumElements() != 3 || !aType.getElementType().isF64() ||
            !bType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected three-element vectors");

        // Vector sub
        mlir::Value diff = rewriter.create<mlir::arith::SubFOp>(loc, a, b);

        // Dot product / squared magnitude: sum(diff * diff)
        mlir::Value diffSq = rewriter.create<mlir::arith::MulFOp>(loc, diff, diff);

        // Extract and sum components
        mlir::Value c0 = rewriter.create<mlir::vector::ExtractOp>(loc, diffSq, 0);
        mlir::Value c1 = rewriter.create<mlir::vector::ExtractOp>(loc, diffSq, 1);
        mlir::Value c2 = rewriter.create<mlir::vector::ExtractOp>(loc, diffSq, 2);

        mlir::Value sum01 = rewriter.create<mlir::arith::AddFOp>(loc, c0, c1);
        mlir::Value sum = rewriter.create<mlir::arith::AddFOp>(loc, sum01, c2);

        mlir::Value dist = rewriter.create<mlir::math::SqrtOp>(loc, sum);
        rewriter.replaceOp(op, dist);
        return mlir::success();
    }
};

mlir::LogicalResult lowerStringPrint(mlir::Operation* op, mlir::Value value,
                                     mlir::PatternRewriter& rewriter) {
    auto stringType = mlir::dyn_cast<mlir::LLVM::LLVMStructType>(value.getType());
    if (!stringType || stringType.getBody().size() != 2 ||
        !mlir::isa<mlir::LLVM::LLVMPointerType>(stringType.getBody()[0]) ||
        !stringType.getBody()[1].isInteger(64))
        return mlir::failure();

    auto module = op->getParentOfType<mlir::ModuleOp>();
    auto callee = module.lookupSymbol<mlir::func::FuncOp>("vy_print_str");
    if (!callee) return mlir::failure();

    mlir::Location loc = op->getLoc();
    mlir::Value pointer = rewriter.create<mlir::LLVM::ExtractValueOp>(loc, value, 0);
    mlir::Value length = rewriter.create<mlir::LLVM::ExtractValueOp>(loc, value, 1);
    rewriter.replaceOpWithNewOp<mlir::func::CallOp>(
        op, callee, mlir::ValueRange{pointer, length});
    return mlir::success();
}

// Lowers vyoma.print to runtime call @vy_print_*
struct PrintOpLowering : public mlir::OpRewritePattern<vyoma::dialect::PrintOp> {
    explicit PrintOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::PrintOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::PrintOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value val = op.getValue();
        mlir::Type ty = val.getType();

        if (mlir::isa<mlir::LLVM::LLVMStructType>(ty))
            return lowerStringPrint(op, val, rewriter);
        if (auto opaque = mlir::dyn_cast<mlir::OpaqueType>(ty)) {
            if (opaque.getDialectNamespace() == "vyoma" &&
                opaque.getTypeData() == "string")
                return rewriter.notifyMatchFailure(op, "string literal must be lowered before printing");
        }

        llvm::StringRef funcName = "vy_print_f64";
        if (ty.isInteger(1)) {
            funcName = "vy_print_bool";
        } else if (ty.isInteger(64) || ty.isIndex()) {
            funcName = "vy_print_i64";
        }

        // Lookup runtime function pre-declared in runOnOperation
        mlir::ModuleOp module = op->getParentOfType<mlir::ModuleOp>();
        auto callee = module.lookupSymbol<mlir::func::FuncOp>(funcName);
        if (!callee) return mlir::failure(); 

        rewriter.replaceOpWithNewOp<mlir::func::CallOp>(op, callee, mlir::ValueRange{val});
        return mlir::success();
    }
};

// Lowers vyoma.print_str to runtime call @vy_print_str
struct PrintStrOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::PrintStrOp> {
    explicit PrintStrOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::PrintStrOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Value value = op.getValue();
        if (auto opaque = mlir::dyn_cast<mlir::OpaqueType>(value.getType())) {
            if (opaque.getDialectNamespace() == "vyoma" &&
                opaque.getTypeData() == "string")
                return rewriter.notifyMatchFailure(op, "string literal must be lowered before printing");
        }
        return lowerStringPrint(op, value, rewriter);
    }
};

template <typename OpTy>
struct TypedPrintOpLowering : public mlir::OpRewritePattern<OpTy> {
    TypedPrintOpLowering(mlir::MLIRContext* context, llvm::StringRef runtimeName,
                         mlir::Type valueType)
        : mlir::OpRewritePattern<OpTy>(context, /*benefit=*/1),
          runtimeName(runtimeName), valueType(valueType) {}

    mlir::LogicalResult matchAndRewrite(OpTy op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Value value = op.getValue();
        if (value.getType() != valueType || op->getNumResults() != 0)
            return rewriter.notifyMatchFailure(op, "print value does not match its typed operation");

        auto callee = op->template getParentOfType<mlir::ModuleOp>()
                          .template lookupSymbol<mlir::func::FuncOp>(runtimeName);
        if (!callee) return mlir::failure();

        auto call = rewriter.create<mlir::func::CallOp>(
            op.getLoc(), callee, mlir::ValueRange{value});
        rewriter.replaceOp(op, call.getResults());
        return mlir::success();
    }

private:
    llvm::StringRef runtimeName;
    mlir::Type valueType;
};

// Lowers Epoch construction to the runtime parser
struct EpochConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    explicit EpochConstructOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (op->getNumOperands() != 1 || op->getNumResults() != 1 ||
            !op.getResult().getType().isF64() || !names || names.size() != 1)
            return mlir::failure();
        auto name = mlir::dyn_cast<mlir::StringAttr>(names[0]);
        if (!name || !name.getValue().empty()) return mlir::failure();

        mlir::Value string = op->getOperand(0);
        auto stringType = mlir::dyn_cast<mlir::LLVM::LLVMStructType>(string.getType());
        if (!stringType || stringType.getBody().size() != 2 ||
            !mlir::isa<mlir::LLVM::LLVMPointerType>(stringType.getBody()[0]) ||
            !stringType.getBody()[1].isInteger(64))
            return rewriter.notifyMatchFailure(op, "expected a lowered pointer-length string");

        auto module = op->getParentOfType<mlir::ModuleOp>();
        auto callee = module.lookupSymbol<mlir::func::FuncOp>("vy_epoch_parse");
        if (!callee) return mlir::failure();

        mlir::Value pointer = rewriter.create<mlir::LLVM::ExtractValueOp>(
            op.getLoc(), string, 0);
        rewriter.replaceOpWithNewOp<mlir::func::CallOp>(
            op, callee, mlir::ValueRange{pointer});
        return mlir::success();
    }
};

mlir::Value stringPointer(mlir::Location loc, mlir::Value value,
                          mlir::PatternRewriter& rewriter) {
    auto stringType = mlir::dyn_cast<mlir::LLVM::LLVMStructType>(value.getType());
    if (!stringType || stringType.getBody().size() != 2 ||
        !mlir::isa<mlir::LLVM::LLVMPointerType>(stringType.getBody()[0]) ||
        !stringType.getBody()[1].isInteger(64))
        return {};
    return rewriter.create<mlir::LLVM::ExtractValueOp>(loc, value, 0);
}

// i32 line and column constants for a runtime error message.
std::pair<mlir::Value, mlir::Value> lineColumn(mlir::Location loc,
                                               mlir::PatternRewriter& rewriter) {
    int32_t line = 0, column = 0;
    if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
        line = static_cast<int32_t>(fileLoc.getLine());
        column = static_cast<int32_t>(fileLoc.getColumn());
    }
    return {rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32),
            rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32)};
}

// Label id (f64) of an asset label given as a vyoma.const_string: the text
// becomes a private global and vy_label_intern returns its id.
mlir::Value assetLabelId(mlir::Location loc, mlir::Operation* labelDef,
                         mlir::PatternRewriter& rewriter) {
    auto value = labelDef ? labelDef->getAttrOfType<mlir::StringAttr>("value") : nullptr;
    mlir::ModuleOp module = labelDef ? labelDef->getParentOfType<mlir::ModuleOp>() : nullptr;
    auto intern = module ? module.lookupSymbol<mlir::func::FuncOp>("vy_label_intern") : nullptr;
    if (!value || !intern) return {};
    std::string globalName;
    for (uint64_t index = 0;; ++index) {
        globalName = "__vyoma_label_" + std::to_string(index);
        if (!module.lookupSymbol(globalName)) break;
    }
    std::string storage = value.getValue().str();
    storage.push_back('\0');
    mlir::Value pointer = mlir::LLVM::createGlobalString(
        loc, rewriter, globalName, llvm::StringRef(storage.data(), storage.size()),
        mlir::LLVM::Linkage::Private);
    mlir::Value length = rewriter.create<mlir::arith::ConstantIntOp>(
        loc, static_cast<int64_t>(value.getValue().size()), 64);
    return rewriter.create<mlir::func::CallOp>(loc, intern, mlir::ValueRange{pointer, length})
        .getResult(0);
}

// Reads an asset's label as a pointer-length string from its row field.
mlir::LogicalResult lowerLabelRead(mlir::Operation* op, mlir::Value row, int64_t field,
                                   const mlir::TypeConverter& typeConverter,
                                   mlir::PatternRewriter& rewriter) {
    auto stringType = mlir::dyn_cast_or_null<mlir::LLVM::LLVMStructType>(
        typeConverter.convertType(op->getResult(0).getType()));
    auto module = op->getParentOfType<mlir::ModuleOp>();
    auto pointerOf = module.lookupSymbol<mlir::func::FuncOp>("vy_label_ptr");
    auto lengthOf = module.lookupSymbol<mlir::func::FuncOp>("vy_label_len");
    if (!stringType || stringType.getBody().size() != 2 || !pointerOf || !lengthOf)
        return rewriter.notifyMatchFailure(op, "expected the pointer-length string representation");
    mlir::Location loc = op->getLoc();
    mlir::Value id = rewriter.create<mlir::memref::LoadOp>(
        loc, row, mlir::ValueRange{indexConstant(loc, field, rewriter)});
    mlir::Value pointer = rewriter.create<mlir::func::CallOp>(
        loc, pointerOf, mlir::ValueRange{id}).getResult(0);
    mlir::Value length = rewriter.create<mlir::func::CallOp>(
        loc, lengthOf, mlir::ValueRange{id}).getResult(0);
    mlir::Value string = rewriter.create<mlir::LLVM::UndefOp>(loc, stringType);
    string = rewriter.create<mlir::LLVM::InsertValueOp>(loc, string, pointer, 0);
    string = rewriter.create<mlir::LLVM::InsertValueOp>(loc, string, length, 1);
    rewriter.replaceOp(op, string);
    return mlir::success();
}

// Stops the program when a latitude, longitude or min_elevation known only at
// run time is out of range; constants are checked by sema.
void groundAngleCheck(mlir::Operation* op, int64_t field, mlir::Value radians,
                      mlir::PatternRewriter& rewriter) {
    if (field != 0 && field != 1 && field != 3) return;
    if (radians.getDefiningOp<mlir::arith::ConstantOp>()) return;
    auto check = op->getParentOfType<mlir::ModuleOp>()
                     .lookupSymbol<mlir::func::FuncOp>("vy_ground_angle_check");
    if (!check) return;
    mlir::Location loc = op->getLoc();
    // |angle| > limit, or NaN, calls the runtime, which prints the error and exits.
    const double limitDegrees = field == 1 ? 360.0 : 90.0;
    mlir::Value magnitude = rewriter.create<mlir::math::AbsFOp>(loc, radians);
    mlir::Value bad = rewriter.create<mlir::arith::CmpFOp>(
        loc, mlir::arith::CmpFPredicate::UGT, magnitude,
        f64Constant(loc, (limitDegrees + 1e-9) * DEGREES_TO_RADIANS, rewriter));
    auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, bad, /*withElse=*/false);
    mlir::OpBuilder::InsertionGuard guard(rewriter);
    rewriter.setInsertionPointToStart(ifOp.thenBlock());
    auto [line, column] = lineColumn(loc, rewriter);
    rewriter.create<mlir::func::CallOp>(
        loc, check, mlir::ValueRange{
                        rewriter.create<mlir::arith::ConstantIntOp>(loc, field, 64), radians,
                        line, column});
}

mlir::Value collectionDataPointer(mlir::Location loc, mlir::Value collection,
                                  mlir::PatternRewriter& rewriter) {
    auto memrefType = mlir::dyn_cast<mlir::MemRefType>(collection.getType());
    if (!memrefType || memrefType.getRank() != 2 ||
        !memrefType.getElementType().isF64())
        return {};

    mlir::Value address = rewriter.create<mlir::memref::ExtractAlignedPointerAsIndexOp>(
        loc, collection);
    mlir::Value addressI64 = rewriter.create<mlir::arith::IndexCastOp>(
        loc, rewriter.getI64Type(), address);
    return rewriter.create<mlir::LLVM::IntToPtrOp>(
        loc, mlir::LLVM::LLVMPointerType::get(rewriter.getContext()), addressI64);
}

mlir::Value memrefDataPointer(mlir::Location loc, mlir::Value buffer,
                              mlir::PatternRewriter& rewriter) {
    auto memrefType = mlir::dyn_cast<mlir::MemRefType>(buffer.getType());
    if (!memrefType || memrefType.getRank() == 0 ||
        !memrefType.getElementType().isF64())
        return {};

    mlir::Value address = rewriter.create<mlir::memref::ExtractAlignedPointerAsIndexOp>(
        loc, buffer);
    mlir::Value addressI64 = rewriter.create<mlir::arith::IndexCastOp>(
        loc, rewriter.getI64Type(), address);
    return rewriter.create<mlir::LLVM::IntToPtrOp>(
        loc, mlir::LLVM::LLVMPointerType::get(rewriter.getContext()), addressI64);
}

mlir::Value collectionView(mlir::Location loc, mlir::Value collection,
                           mlir::Value count, mlir::MemRefType resultType,
                           mlir::PatternRewriter& rewriter) {
    mlir::Value countIndex = count;
    if (!countIndex.getType().isIndex())
        countIndex = rewriter.create<mlir::arith::IndexCastOp>(
            loc, rewriter.getIndexType(), countIndex);

    int64_t width = resultType.getDimSize(1);
    auto layout = mlir::StridedLayoutAttr::get(
        rewriter.getContext(), 0, {width, 1});
    auto viewType = mlir::MemRefType::get(
        {mlir::ShapedType::kDynamic, width}, resultType.getElementType(), layout,
        resultType.getMemorySpace());
    llvm::SmallVector<mlir::OpFoldResult, 2> offsets{
        rewriter.getIndexAttr(0), rewriter.getIndexAttr(0)};
    llvm::SmallVector<mlir::OpFoldResult, 2> sizes{
        countIndex, rewriter.getIndexAttr(width)};
    llvm::SmallVector<mlir::OpFoldResult, 2> strides{
        rewriter.getIndexAttr(1), rewriter.getIndexAttr(1)};
    mlir::Value view = rewriter.create<mlir::memref::SubViewOp>(
        loc, viewType, collection, offsets, sizes, strides);
    return rewriter.create<mlir::memref::CastOp>(loc, resultType, view);
}

// Lowers file-backed collection calls to the runtime
struct LoadCollectionCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    LoadCollectionCallOpLowering(mlir::MLIRContext* context,
                                 const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto calleeAttr = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!calleeAttr || (calleeAttr.getValue() != "LoadTLE" &&
                            calleeAttr.getValue() != "LoadGroundStations"))
            return mlir::failure();
        if (op->getNumOperands() != 1 || op->getNumResults() != 1)
            return rewriter.notifyMatchFailure(op, "expected one path and one collection result");

        mlir::Value path = stringPointer(op.getLoc(), op->getOperand(0), rewriter);
        if (!path)
            return rewriter.notifyMatchFailure(op, "expected a lowered string path");

        auto resultType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op->getResult(0).getType()));
        int64_t width = calleeAttr.getValue() == "LoadTLE" ? 16 : 5;
        if (!resultType || resultType.getRank() != 2 ||
            resultType.getDimSize(1) != width || !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "unexpected collection layout");

        mlir::ModuleOp module = op->getParentOfType<mlir::ModuleOp>();
        llvm::StringRef countName = calleeAttr.getValue() == "LoadTLE"
                                        ? "vy_load_tle"
                                        : "vy_load_ground_stations";
        llvm::StringRef fillName = calleeAttr.getValue() == "LoadTLE"
                                       ? "vy_load_tle_bounded"
                                       : "vy_load_ground_stations_bounded";
        auto countFunc = module.lookupSymbol<mlir::func::FuncOp>(countName);
        auto fillFunc = module.lookupSymbol<mlir::func::FuncOp>(fillName);
        if (!countFunc || !fillFunc) return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value nullPointer = rewriter.create<mlir::LLVM::ZeroOp>(
            loc, mlir::LLVM::LLVMPointerType::get(rewriter.getContext()));
        mlir::Value count = rewriter.create<mlir::func::CallOp>(
            loc, countFunc, mlir::ValueRange{path, nullPointer}).getResult(0);
        mlir::Value countIndex = rewriter.create<mlir::arith::IndexCastOp>(
            loc, rewriter.getIndexType(), count);
        mlir::Value collection = rewriter.create<mlir::memref::AllocOp>(
            loc, resultType, mlir::ValueRange{countIndex});
        mlir::Value data = collectionDataPointer(loc, collection, rewriter);
        if (!data) return rewriter.notifyMatchFailure(op, "could not get collection data pointer");

        mlir::Value actualCount = rewriter.create<mlir::func::CallOp>(
            loc, fillFunc, mlir::ValueRange{path, data, count}).getResult(0);
        mlir::Value result = collectionView(loc, collection, actualCount, resultType, rewriter);
        rewriter.replaceOp(op, result);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers WalkerDelta calls to the runtime
struct WalkerDeltaCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    WalkerDeltaCallOpLowering(mlir::MLIRContext* context,
                              const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto calleeAttr = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!calleeAttr || calleeAttr.getValue() != "WalkerDelta")
            return mlir::failure();
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (op->getNumOperands() != 4 || op->getNumResults() != 1 ||
            !names || names.size() != 4)
            return rewriter.notifyMatchFailure(op, "expected four WalkerDelta arguments");

        llvm::SmallVector<mlir::Value, 4> arguments(4);
        for (unsigned index = 0; index < names.size(); ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name) return mlir::failure();
            llvm::StringRef key = name.getValue();
            unsigned slot = key == "sats" ? 0 : key == "planes" ? 1 :
                            key == "inc" ? 2 : key == "alt" ? 3 : 4;
            if (slot == 4 || arguments[slot])
                return rewriter.notifyMatchFailure(op, "unexpected WalkerDelta argument name");
            arguments[slot] = op->getOperand(index);
        }
        for (mlir::Value argument : arguments)
            if (!argument) return rewriter.notifyMatchFailure(op, "missing WalkerDelta argument");

        mlir::Location loc = op.getLoc();
        mlir::Value sats = arguments[0];
        mlir::Value planes = arguments[1];
        if (!sats.getType().isInteger(64) || !planes.getType().isInteger(64))
            return rewriter.notifyMatchFailure(op, "expected 64-bit integer constellation sizes");

        auto resultType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op->getResult(0).getType()));
        if (!resultType || resultType.getRank() != 2 || resultType.getDimSize(1) != 16)
            return rewriter.notifyMatchFailure(op, "unexpected constellation layout");
        auto callee = op->getParentOfType<mlir::ModuleOp>()
                          .lookupSymbol<mlir::func::FuncOp>("vy_walker_delta_dsl");
        if (!callee) return mlir::failure();

        mlir::Value nullPointer = rewriter.create<mlir::LLVM::ZeroOp>(
            loc, mlir::LLVM::LLVMPointerType::get(rewriter.getContext()));
        llvm::SmallVector<mlir::Value, 6> inputs{
            sats, planes, arguments[3], arguments[2], nullPointer};
        mlir::Value count = rewriter.create<mlir::func::CallOp>(loc, callee, inputs).getResult(0);
        mlir::Value countIndex = rewriter.create<mlir::arith::IndexCastOp>(
            loc, rewriter.getIndexType(), count);
        mlir::Value collection = rewriter.create<mlir::memref::AllocOp>(
            loc, resultType, mlir::ValueRange{countIndex});
        mlir::Value data = collectionDataPointer(loc, collection, rewriter);
        if (!data) return rewriter.notifyMatchFailure(op, "could not get collection data pointer");
        llvm::SmallVector<mlir::Value, 5> fillArgs{
            sats, planes, arguments[3], arguments[2], data};
        mlir::Value actualCount = rewriter.create<mlir::func::CallOp>(
            loc, callee, fillArgs).getResult(0);
        mlir::Value result = collectionView(loc, collection, actualCount, resultType, rewriter);
        rewriter.replaceOp(op, result);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.lookup to memref.load
struct LookupOpLowering : public mlir::OpRewritePattern<vyoma::dialect::LookupOp> {
    LookupOpLowering(mlir::MLIRContext* context,
                     const mlir::TypeConverter& typeConverter)
        : OpRewritePattern<vyoma::dialect::LookupOp>(context, /*benefit=*/1),
          typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::LookupOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value buf = op.getBuffer();
        mlir::Value idx = op.getIndex();
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(buf.getType());
        auto resultType = typeConverter.convertType(op.getResult().getType());
        if (!memrefType || !resultType) return mlir::failure();

        if (!idx.getType().isIndex() && !mlir::isa<mlir::IntegerType>(idx.getType()))
            return rewriter.notifyMatchFailure(op, "lookup index must be an integer or index");

        if (auto vectorType = mlir::dyn_cast<mlir::VectorType>(resultType)) {
            if (memrefType.getRank() != vectorType.getRank() + 1 ||
                memrefType.getElementType() != vectorType.getElementType())
                return rewriter.notifyMatchFailure(op, "tabulation buffer shape does not match lookup result");
            for (int64_t i = 0; i < vectorType.getRank(); ++i) {
                int64_t bufferDim = memrefType.getDimSize(i + 1);
                if (bufferDim != mlir::ShapedType::kDynamic &&
                    bufferDim != vectorType.getDimSize(i))
                    return rewriter.notifyMatchFailure(op, "tabulation buffer shape does not match lookup result");
            }
        } else if (memrefType.getRank() != 1 || memrefType.getElementType() != resultType) {
            return rewriter.notifyMatchFailure(op, "tabulation buffer element type does not match lookup result");
        }

        if (!idx.getType().isIndex())
            idx = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getIndexType(), idx);
        // PerAxisTabulation asks for a checked lookup (bounds_check). The check
        // goes in an scf.if: lookups sit inside sweep loops (scf.for/while).
        if (op->hasAttr("bounds_check")) {
            if (auto fail = op->getParentOfType<mlir::ModuleOp>()
                                .lookupSymbol<mlir::func::FuncOp>("vy_bounds_check_fail")) {
                mlir::Value size = rewriter.create<mlir::memref::DimOp>(
                    loc, buf, indexConstant(loc, 0, rewriter));
                mlir::Value outOfBounds = rewriter.create<mlir::arith::CmpIOp>(
                    loc, mlir::arith::CmpIPredicate::uge, idx, size);
                auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, outOfBounds, /*withElse=*/false);
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(ifOp.thenBlock());
                int32_t line = 0, column = 0;
                if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
                    line = static_cast<int32_t>(fileLoc.getLine());
                    column = static_cast<int32_t>(fileLoc.getColumn());
                }
                rewriter.create<mlir::func::CallOp>(loc, fail, mlir::ValueRange{
                    rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), idx),
                    rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), size),
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32),
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32)});
            }
        }

        if (mlir::isa<mlir::VectorType>(resultType)) {
            mlir::OperationState state(loc, "vector.load");
            state.addOperands({buf, idx});
            mlir::Value zero = indexConstant(loc, 0, rewriter);
            for (int64_t i = 1; i < memrefType.getRank(); ++i)
                state.addOperands(mlir::ValueRange{zero});
            state.addTypes({resultType});
            rewriter.replaceOp(op, rewriter.create(state)->getResults());
            return mlir::success();
        }

        rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(op, buf, mlir::ValueRange{idx});
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Emits the runtime bounds check for an array access
mlir::LogicalResult emitArrayBoundsCheck(mlir::Operation* op, mlir::Value array,
                                         mlir::Value index,
                                         mlir::PatternRewriter& rewriter) {
    mlir::Location loc = op->getLoc();
    auto module = op->getParentOfType<mlir::ModuleOp>();
    auto callee = module.lookupSymbol<mlir::func::FuncOp>("vy_bounds_check_fail");
    if (!callee)
        return op->emitOpError("requires the vy_bounds_check_fail runtime declaration");

    // The failure call goes in an scf.if. A cf.cond_br split would also work at
    // function level, but buffer deallocation (run before LLVM lowering) does not
    // accept branches with several successors. The unsigned compare also
    // catches negative indices.
    mlir::Value zero = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
    mlir::Value size = rewriter.create<mlir::memref::DimOp>(loc, array, zero);
    if (!index.getType().isIndex())
        index = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getIndexType(), index);
    mlir::Value outOfBounds = rewriter.create<mlir::arith::CmpIOp>(
        loc, mlir::arith::CmpIPredicate::uge, index, size);
    mlir::Value indexI64 = rewriter.create<mlir::arith::IndexCastOp>(
        loc, rewriter.getI64Type(), index);
    mlir::Value sizeI64 = rewriter.create<mlir::arith::IndexCastOp>(
        loc, rewriter.getI64Type(), size);
    int32_t line = 0;
    int32_t column = 0;
    if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
        line = static_cast<int32_t>(fileLoc.getLine());
        column = static_cast<int32_t>(fileLoc.getColumn());
    }
    mlir::Value lineValue = rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32);
    mlir::Value columnValue = rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32);
    auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, outOfBounds, /*withElse=*/false);
    rewriter.setInsertionPointToStart(ifOp.thenBlock());
    rewriter.create<mlir::func::CallOp>(
        loc, callee, mlir::ValueRange{indexI64, sizeI64, lineValue, columnValue});
    rewriter.setInsertionPoint(op);
    return mlir::success();
}

// Strided view of row `index` of a 2-D collection (no copy).
mlir::Value collectionRowView(mlir::Location loc, mlir::Value collection,
                              mlir::Value index, mlir::MemRefType collectionType,
                              mlir::MemRefType rowType,
                              mlir::PatternRewriter& rewriter) {
    mlir::OpFoldResult width = rewriter.getIndexAttr(collectionType.getDimSize(1));
    if (collectionType.isDynamicDim(1)) {
        mlir::Value one = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 1);
        width = rewriter.create<mlir::memref::DimOp>(loc, collection, one).getResult();
    }
    llvm::SmallVector<mlir::OpFoldResult, 2> offsets{
        index, rewriter.getIndexAttr(0)};
    llvm::SmallVector<mlir::OpFoldResult, 2> sizes{
        rewriter.getIndexAttr(1), width};
    llvm::SmallVector<mlir::OpFoldResult, 2> strides{
        rewriter.getIndexAttr(1), rewriter.getIndexAttr(1)};
    auto layout = mlir::StridedLayoutAttr::get(
        rowType.getContext(), mlir::ShapedType::kDynamic, {1});
    auto viewType = mlir::MemRefType::get(
        rowType.getShape(), rowType.getElementType(), layout,
        rowType.getMemorySpace());
    return rewriter.create<mlir::memref::SubViewOp>(
        loc, viewType, collection, offsets, sizes, strides).getResult();
}

// Lowers array reads to memref operations
struct IndexOpLowering : public mlir::OpRewritePattern<vyoma::dialect::IndexOp> {
    IndexOpLowering(mlir::MLIRContext* context,
                    const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::IndexOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto arrayType = mlir::dyn_cast<mlir::MemRefType>(op.getArray().getType());
        mlir::Type resultType = typeConverter.convertType(op.getElement().getType());
        if (!arrayType || arrayType.getRank() < 1 || arrayType.getRank() > 2)
            return mlir::failure();

        mlir::Value index = op.getIndex();
        if (!index.getType().isIndex() && !mlir::isa<mlir::IntegerType>(index.getType()))
            return mlir::failure();

        if (arrayType.getRank() == 1) {
            if (arrayType.getElementType() != resultType)
                return mlir::failure();
            if (!op->hasAttr("no_bounds_check") &&
                mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
                return mlir::failure();
            if (!index.getType().isIndex())
                index = rewriter.create<mlir::arith::IndexCastOp>(
                    op.getLoc(), rewriter.getIndexType(), index);
            rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(
                op, op.getArray(), mlir::ValueRange{index});
            return mlir::success();
        }

        auto vectorType = mlir::dyn_cast<mlir::VectorType>(resultType);
        if (vectorType && vectorType.getNumElements() == 7 &&
            vectorType.getElementType().isF64() && arrayType.getDimSize(1) == 7) {
            if (!op->hasAttr("no_bounds_check") &&
                mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
                return mlir::failure();
            if (!index.getType().isIndex())
                index = rewriter.create<mlir::arith::IndexCastOp>(
                    op.getLoc(), rewriter.getIndexType(), index);
            mlir::MemRefType rowType = mlir::MemRefType::get({7}, rewriter.getF64Type());
            mlir::Value view = collectionRowView(
                op.getLoc(), op.getArray(), index, arrayType, rowType, rewriter);
            llvm::SmallVector<mlir::Value, 7> fields;
            for (int64_t field = 0; field < 7; ++field)
                fields.push_back(rewriter.create<mlir::memref::LoadOp>(
                    op.getLoc(), view, mlir::ValueRange{indexConstant(op.getLoc(), field, rewriter)}));
            rewriter.replaceOp(op, makeVector(op.getLoc(), fields, rewriter));
            return mlir::success();
        }

        auto rowType = mlir::dyn_cast<mlir::MemRefType>(resultType);
        if (!rowType || rowType.getRank() != 1 ||
            rowType.getElementType() != arrayType.getElementType() ||
            (rowType.getDimSize(0) != mlir::ShapedType::kDynamic &&
             arrayType.getDimSize(1) != mlir::ShapedType::kDynamic &&
             rowType.getDimSize(0) != arrayType.getDimSize(1)))
            return mlir::failure();
        if (!op->hasAttr("no_bounds_check") &&
            mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
            return mlir::failure();
        if (!index.getType().isIndex())
            index = rewriter.create<mlir::arith::IndexCastOp>(
                op.getLoc(), rewriter.getIndexType(), index);

        mlir::Value view = collectionRowView(
            op.getLoc(), op.getArray(), index, arrayType, rowType, rewriter);
        rewriter.replaceOp(op, view);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers array writes to memref operations
struct SetIndexOpLowering : public mlir::OpRewritePattern<vyoma::dialect::SetIndexOp> {
    explicit SetIndexOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SetIndexOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto arrayType = mlir::dyn_cast<mlir::MemRefType>(op.getArray().getType());
        if (!arrayType || arrayType.getRank() < 1 || arrayType.getRank() > 2)
            return mlir::failure();

        mlir::Value index = op.getIndex();
        if (!index.getType().isIndex() && !mlir::isa<mlir::IntegerType>(index.getType()))
            return mlir::failure();

        if (arrayType.getRank() == 1) {
            if (arrayType.getElementType() != op.getValue().getType())
                return mlir::failure();
            if (!op->hasAttr("no_bounds_check") &&
                mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
                return mlir::failure();
            if (!index.getType().isIndex())
                index = rewriter.create<mlir::arith::IndexCastOp>(
                    op.getLoc(), rewriter.getIndexType(), index);
            rewriter.create<mlir::memref::StoreOp>(
                op.getLoc(), op.getValue(), op.getArray(), mlir::ValueRange{index});
            rewriter.eraseOp(op);
            return mlir::success();
        }

        auto valueVector = mlir::dyn_cast<mlir::VectorType>(op.getValue().getType());
        if (valueVector && valueVector.getNumElements() == 7 &&
            valueVector.getElementType().isF64() && arrayType.getDimSize(1) == 7) {
            if (!op->hasAttr("no_bounds_check") &&
                mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
                return mlir::failure();
            if (!index.getType().isIndex())
                index = rewriter.create<mlir::arith::IndexCastOp>(
                    op.getLoc(), rewriter.getIndexType(), index);
            for (int64_t field = 0; field < 7; ++field) {
                mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(
                    op.getLoc(), op.getValue(), field);
                rewriter.create<mlir::memref::StoreOp>(
                    op.getLoc(), element, op.getArray(),
                    mlir::ValueRange{index, indexConstant(op.getLoc(), field, rewriter)});
            }
            rewriter.eraseOp(op);
            return mlir::success();
        }

        auto rowType = mlir::dyn_cast<mlir::MemRefType>(op.getValue().getType());
        if (!rowType || rowType.getRank() != 1 ||
            rowType.getElementType() != arrayType.getElementType() ||
            (rowType.getDimSize(0) != mlir::ShapedType::kDynamic &&
             arrayType.getDimSize(1) != mlir::ShapedType::kDynamic &&
             rowType.getDimSize(0) != arrayType.getDimSize(1)))
            return mlir::failure();
        if (!op->hasAttr("no_bounds_check") &&
            mlir::failed(emitArrayBoundsCheck(op, op.getArray(), index, rewriter)))
            return mlir::failure();
        if (!index.getType().isIndex())
            index = rewriter.create<mlir::arith::IndexCastOp>(
                op.getLoc(), rewriter.getIndexType(), index);

        // Row copy as an element loop: memref.copy would need the MLIR C
        // runner library (memrefCopy) at link time. A row of the wrong
        // length is a runtime error, as for matrix operations.
        mlir::Location loc = op.getLoc();
        mlir::Value one = indexConstant(loc, 1, rewriter);
        mlir::Value zero = indexConstant(loc, 0, rewriter);
        mlir::Value width = rewriter.create<mlir::memref::DimOp>(loc, op.getArray(), one);
        mlir::Value rowLength = rewriter.create<mlir::memref::DimOp>(loc, op.getValue(), zero);
        if (auto fail = op->getParentOfType<mlir::ModuleOp>()
                            .lookupSymbol<mlir::func::FuncOp>("vy_matrix_dimension_fail")) {
            mlir::Value mismatch = rewriter.create<mlir::arith::CmpIOp>(
                loc, mlir::arith::CmpIPredicate::ne, width, rowLength);
            auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, mismatch, /*withElse=*/false);
            mlir::OpBuilder::InsertionGuard guard(rewriter);
            rewriter.setInsertionPointToStart(ifOp.thenBlock());
            rewriter.create<mlir::func::CallOp>(loc, fail, mlir::ValueRange{
                rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), width),
                rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), rowLength)});
        }
        auto loop = rewriter.create<mlir::scf::ForOp>(loc, zero, width, one);
        {
            mlir::OpBuilder::InsertionGuard guard(rewriter);
            rewriter.setInsertionPointToStart(loop.getBody());
            mlir::Value column = loop.getInductionVar();
            mlir::Value element = rewriter.create<mlir::memref::LoadOp>(
                loc, op.getValue(), mlir::ValueRange{column});
            rewriter.create<mlir::memref::StoreOp>(
                loc, element, op.getArray(), mlir::ValueRange{index, column});
        }
        rewriter.eraseOp(op);
        return mlir::success();
    }

};

// Lowers vyoma.tabulate to a filled buffer
struct TabulateOpLowering : public mlir::OpRewritePattern<vyoma::dialect::TabulateOp> {
    TabulateOpLowering(mlir::MLIRContext* context,
                       const mlir::TypeConverter& typeConverter)
        : OpRewritePattern<vyoma::dialect::TabulateOp>(context, /*benefit=*/1),
          typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::TabulateOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        // One table entry per axis element; the count is static or an operand.
        auto countAttr = op->getAttrOfType<mlir::IntegerAttr>("element_count");
        bool hasDynamicCount = op->hasAttr("has_dynamic_count");
        mlir::Value count = hasDynamicCount ? op->getOperand(1) : mlir::Value();
        if (!countAttr && !count) return mlir::failure();
        if (countAttr && countAttr.getInt() <= 0) return mlir::failure();
        if (count && !count.getType().isIndex())
            return rewriter.notifyMatchFailure(op, "dynamic element count must be an index");

        mlir::Region& body = op.getBody();
        if (body.empty() || body.front().getNumArguments() == 0 ||
            !mlir::isa<vyoma::dialect::TabulateYieldOp>(body.front().getTerminator()))
            return mlir::failure();

        auto yield = mlir::cast<vyoma::dialect::TabulateYieldOp>(body.front().getTerminator());
        mlir::Type valueType = typeConverter.convertType(yield.getValue().getType());
        if (!valueType) return mlir::failure();

        auto vectorType = mlir::dyn_cast<mlir::VectorType>(valueType);
        if (vectorType) {
            if (!vectorType.getElementType().isIntOrFloat())
                return rewriter.notifyMatchFailure(op, "tabulation vector element must be numeric");
        } else if (!valueType.isIntOrIndexOrFloat()) {
            return rewriter.notifyMatchFailure(op, "tabulation requires a scalar or vector numeric result");
        }

        mlir::Value collection = op.getOperands().front();
        mlir::Value timeStart, timeStep;
        mlir::Type convertedCollectionType = typeConverter.convertType(collection.getType());
        if (!convertedCollectionType || convertedCollectionType != collection.getType())
            return rewriter.notifyMatchFailure(op, "axis collection must be lowered before tabulation");
        // The axis is a time grid (timegrid op or vector<3xf64> start, end, step)
        // or a collection (a memref, or a 1-D vector).
        auto collectionMemRef = mlir::dyn_cast<mlir::MemRefType>(convertedCollectionType);
        auto collectionVector = mlir::dyn_cast<mlir::VectorType>(convertedCollectionType);
        if (op->hasAttr("time_axis")) {
            if (mlir::Operation* def = collection.getDefiningOp()) {
                if (def->getName().getStringRef() == "vyoma.timegrid" &&
                    def->getNumOperands() == 3) {
                    timeStart = def->getOperand(0);
                    timeStep = def->getOperand(2);
                }
            }
            if ((!timeStart || !timeStep) &&
                (!collectionVector || collectionVector.getNumElements() != 3 ||
                 collectionVector.getElementType() != rewriter.getF64Type()))
                return rewriter.notifyMatchFailure(op, "time tabulation requires a three-value time grid");
            if ((timeStart && !timeStart.getType().isF64()) ||
                (timeStep && !timeStep.getType().isF64()))
                return rewriter.notifyMatchFailure(op, "time grid start and step must be f64");
        } else if ((collectionMemRef && collectionMemRef.getRank() == 0) ||
                   (!collectionMemRef && (!collectionVector || collectionVector.getRank() != 1))) {
            return rewriter.notifyMatchFailure(op, "spatial tabulation requires a one-dimensional collection");
        }

        // Buffer shape: [count] for scalars, [count, ...vector shape] for vectors.
        llvm::SmallVector<int64_t, 4> shape;
        llvm::SmallVector<mlir::Value, 2> dynamicSizes;
        mlir::Value loopUpper;
        if (countAttr) {
            shape.push_back(countAttr.getInt());
            loopUpper = indexConstant(loc, countAttr.getInt(), rewriter);
        } else {
            shape.push_back(mlir::ShapedType::kDynamic);
            dynamicSizes.push_back(count);
            loopUpper = count;
        }
        if (vectorType) {
            for (int64_t dimension : vectorType.getShape()) shape.push_back(dimension);
        }

        mlir::MemRefType bufferType = mlir::MemRefType::get(shape,
            vectorType ? vectorType.getElementType() : valueType);
        mlir::Value buffer = rewriter.create<mlir::memref::AllocOp>(
            loc, bufferType, dynamicSizes);
        mlir::Value zero = indexConstant(loc, 0, rewriter);
        mlir::Value one = indexConstant(loc, 1, rewriter);
        auto loop = rewriter.create<mlir::scf::ForOp>(loc, zero, loopUpper, one);
        rewriter.setInsertionPointToStart(loop.getBody());

        // Axis value for entry i: start + i * step for time, else element i.
        mlir::Value axisValue;
        if (op->hasAttr("time_axis")) {
            if (!timeStart || !timeStep) {
                timeStart = rewriter.create<mlir::vector::ExtractOp>(loc, collection, 0);
                timeStep = rewriter.create<mlir::vector::ExtractOp>(loc, collection, 2);
            }
            mlir::Value stepI64 = rewriter.create<mlir::arith::IndexCastOp>(
                loc, rewriter.getI64Type(), loop.getInductionVar());
            mlir::Value stepF64 = rewriter.create<mlir::arith::SIToFPOp>(
                loc, rewriter.getF64Type(), stepI64);
            mlir::Value offset = rewriter.create<mlir::arith::MulFOp>(loc, stepF64, timeStep);
            axisValue = rewriter.create<mlir::arith::AddFOp>(loc, timeStart, offset);
        } else if (collectionMemRef) {
            if (collectionMemRef.getRank() == 1) {
                axisValue = rewriter.create<mlir::memref::LoadOp>(
                    loc, collection, mlir::ValueRange{loop.getInductionVar()});
            } else {
                mlir::OperationState state(loc, "vyoma.index");
                state.addOperands({collection, loop.getInductionVar()});
                state.addTypes({body.front().getArgument(0).getType()});
                axisValue = rewriter.create(state)->getResult(0);
            }
        } else if (collectionVector) {
            axisValue = rewriter.create<mlir::vector::ExtractElementOp>(
                loc, collection, loop.getInductionVar());
        }

        // Inline the body for this entry: arg 0 is the axis value, the rest are
        // the captured operands.
        mlir::IRMapping mapping;
        mapping.map(body.front().getArgument(0), axisValue);
        unsigned captureStart = 1 + hasDynamicCount;
        for (unsigned i = 1; i < body.front().getNumArguments(); ++i)
            mapping.map(body.front().getArgument(i), op->getOperand(captureStart + i - 1));
        for (auto it = body.front().begin(); it != body.front().end(); ++it) {
            mlir::Operation& inner = *it;
            if (&inner == body.front().getTerminator()) break;
            rewriter.clone(inner, mapping);
        }
        mlir::Value value = mapping.lookup(yield.getValue());

        if (vectorType) {
            mlir::OperationState storeState(loc, "vector.store");
            storeState.addOperands({value, buffer, loop.getInductionVar()});
            for (int64_t i = 1; i < bufferType.getRank(); ++i)
                storeState.addOperands(mlir::ValueRange{zero});
            rewriter.create(storeState);
        } else {
            rewriter.create<mlir::memref::StoreOp>(
                loc, value, buffer, mlir::ValueRange{loop.getInductionVar()});
        }

        rewriter.setInsertionPointAfter(loop);
        rewriter.replaceOp(op, buffer);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers Array<T>(size, fill) to a memref and fill loop
struct ArrayConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    ArrayConstructOpLowering(mlir::MLIRContext* context,
                             const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto opaqueType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        auto resultType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getResult().getType()));
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!opaqueType || !opaqueType.getTypeData().starts_with("array<") ||
            !resultType || op->getNumOperands() != 2 || !names || names.size() != 2)
            return mlir::failure();

        for (mlir::Attribute attr : names) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(attr);
            if (!name || !name.getValue().empty())
                return mlir::failure();
        }

        mlir::Value size = op->getOperand(0);
        mlir::Value fill = op->getOperand(1);
        if (!mlir::isa<mlir::IntegerType>(size.getType()))
            return rewriter.notifyMatchFailure(op, "expected an integer array size");

        mlir::Location loc = op.getLoc();
        mlir::Value sizeI64 = size;
        if (!sizeI64.getType().isInteger(64)) {
            sizeI64 = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), size);
        }
        mlir::Value zeroI64 = rewriter.create<mlir::arith::ConstantIntOp>(loc, 0, 64);
        // Largest element count whose byte size still fits in a signed 64-bit
        // value: 8-byte elements times the static row width (7 for Orbit rows).
        int64_t rowWidth = 1;
        for (int64_t dim = 1; dim < resultType.getRank(); ++dim)
            if (!resultType.isDynamicDim(dim)) rowWidth *= resultType.getDimSize(dim);
        mlir::Value maxSize = rewriter.create<mlir::arith::ConstantIntOp>(
            loc, INT64_MAX / (8 * std::max<int64_t>(rowWidth, 1)), 64);
        mlir::Value isNeg = rewriter.create<mlir::arith::CmpIOp>(loc, mlir::arith::CmpIPredicate::slt, sizeI64, zeroI64);
        mlir::Value isTooBig = rewriter.create<mlir::arith::CmpIOp>(loc, mlir::arith::CmpIPredicate::sgt, sizeI64, maxSize);
        mlir::Value invalidSize = rewriter.create<mlir::arith::OrIOp>(loc, isNeg, isTooBig);

        auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, invalidSize, /*withElse=*/false);
        rewriter.setInsertionPointToStart(ifOp.thenBlock());
        int32_t line = 0, column = 0;
        if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
            line = static_cast<int32_t>(fileLoc.getLine());
            column = static_cast<int32_t>(fileLoc.getColumn());
        }
        auto fail = op->getParentOfType<mlir::ModuleOp>().lookupSymbol<mlir::func::FuncOp>("vy_array_size_fail");
        if (fail) {
            mlir::Value lineVal = rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32).getResult();
            mlir::Value colVal = rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32).getResult();
            rewriter.create<mlir::func::CallOp>(loc, fail, mlir::ValueRange{sizeI64, lineVal, colVal});
        }
        rewriter.setInsertionPointAfter(ifOp);

        auto fillVector = mlir::dyn_cast<mlir::VectorType>(fill.getType());
        if (resultType.getRank() == 2 && resultType.getDimSize(1) == 7 &&
            resultType.getElementType().isF64() && fillVector &&
            fillVector.getNumElements() == 7 && fillVector.getElementType().isF64()) {
            mlir::Location loc = op.getLoc();
            if (!size.getType().isIndex())
                size = rewriter.create<mlir::arith::IndexCastOp>(
                    loc, rewriter.getIndexType(), size);
            mlir::Value array = rewriter.create<mlir::memref::AllocOp>(
                loc, resultType, mlir::ValueRange{size});
            mlir::Value zero = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
            mlir::Value one = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 1);
            auto loop = rewriter.create<mlir::scf::ForOp>(loc, zero, size, one);
            {
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(loop.getBody());
                mlir::Value iv = loop.getInductionVar();
                for (int64_t field = 0; field < 7; ++field) {
                    mlir::Value value = rewriter.create<mlir::vector::ExtractOp>(
                        loc, fill, field);
                    mlir::Value col = rewriter.create<mlir::arith::ConstantIndexOp>(loc, field);
                    mlir::Value indices[] = {iv, col};
                    rewriter.create<mlir::memref::StoreOp>(
                        loc, value, array, indices);
                }
            }

            rewriter.replaceOp(op, array);
            return mlir::success();
        }

        auto fillRowType = mlir::dyn_cast<mlir::MemRefType>(fill.getType());
        if (resultType.getRank() == 2 &&
            (resultType.isDynamicDim(1) || resultType.getDimSize(1) > 0) &&
            resultType.getElementType().isF64() && fillRowType &&
            fillRowType.getRank() == 1 && fillRowType.getElementType().isF64()) {
            mlir::Location loc = op.getLoc();
            if (!size.getType().isIndex())
                size = rewriter.create<mlir::arith::IndexCastOp>(
                    loc, rewriter.getIndexType(), size);
            mlir::Value columns = fillRowType.isDynamicDim(0)
                                     ? rewriter.create<mlir::memref::DimOp>(
                                           loc, fill, indexConstant(loc, 0, rewriter)).getResult()
                                     : indexConstant(loc, fillRowType.getDimSize(0), rewriter);
            if (!resultType.isDynamicDim(1) && !fillRowType.isDynamicDim(0) &&
                resultType.getDimSize(1) != fillRowType.getDimSize(0))
                return rewriter.notifyMatchFailure(op, "matrix fill row has the wrong width");
            if (!resultType.isDynamicDim(1) && fillRowType.isDynamicDim(0)) {
                mlir::Value expected = indexConstant(loc, resultType.getDimSize(1), rewriter);
                mlir::Value matches = rewriter.create<mlir::arith::CmpIOp>(
                    loc, mlir::arith::CmpIPredicate::eq, expected, columns);
                mlir::Value mismatch = rewriter.create<mlir::arith::XOrIOp>(
                    loc, matches, rewriter.create<mlir::arith::ConstantIntOp>(loc, 1, 1));
                auto check = rewriter.create<mlir::scf::IfOp>(loc, mismatch, false);
                rewriter.setInsertionPointToStart(check.thenBlock());
                auto fail = op->getParentOfType<mlir::ModuleOp>()
                                .lookupSymbol<mlir::func::FuncOp>("vy_matrix_dimension_fail");
                if (!fail) return mlir::failure();
                rewriter.create<mlir::func::CallOp>(
                    loc, fail, mlir::ValueRange{
                                 rewriter.create<mlir::arith::IndexCastOp>(
                                     loc, rewriter.getI64Type(), expected),
                                 rewriter.create<mlir::arith::IndexCastOp>(
                                     loc, rewriter.getI64Type(), columns)});
                rewriter.setInsertionPoint(op);
            }
            llvm::SmallVector<mlir::Value, 2> dynamicSizes{size};
            if (resultType.isDynamicDim(1)) dynamicSizes.push_back(columns);
            mlir::Value array = rewriter.create<mlir::memref::AllocOp>(
                loc, resultType, dynamicSizes);
            mlir::Value zero = indexConstant(loc, 0, rewriter);
            mlir::Value one = indexConstant(loc, 1, rewriter);
            auto outer = rewriter.create<mlir::scf::ForOp>(loc, zero, size, one);
            {
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(outer.getBody());
                auto inner = rewriter.create<mlir::scf::ForOp>(loc, zero, columns, one);
                rewriter.setInsertionPointToStart(inner.getBody());
                mlir::Value value = rewriter.create<mlir::memref::LoadOp>(
                    loc, fill, mlir::ValueRange{inner.getInductionVar()});
                rewriter.create<mlir::memref::StoreOp>(
                    loc, value, array,
                    mlir::ValueRange{outer.getInductionVar(), inner.getInductionVar()});
            }
            rewriter.replaceOp(op, array);
            return mlir::success();
        }

        if (resultType.getRank() != 1 || !resultType.getElementType().isIntOrFloat())
            return mlir::failure();

        mlir::Type elementType = resultType.getElementType();
        if (fill.getType() != elementType) {
            if (!fill.getType().isInteger(64) || !elementType.isF64())
                return rewriter.notifyMatchFailure(op, "array fill type does not match its element type");
            fill = rewriter.create<mlir::arith::SIToFPOp>(loc, elementType, fill);
        }

        if (!size.getType().isIndex())
            size = rewriter.create<mlir::arith::IndexCastOp>(
                loc, rewriter.getIndexType(), size);
        mlir::Value array = rewriter.create<mlir::memref::AllocOp>(
            loc, resultType, mlir::ValueRange{size});
        mlir::Value zero = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
        mlir::Value one = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 1);
        auto loop = rewriter.create<mlir::scf::ForOp>(loc, zero, size, one);
        {
            mlir::OpBuilder::InsertionGuard guard(rewriter);
            rewriter.setInsertionPointToStart(loop.getBody());
            rewriter.create<mlir::memref::StoreOp>(
                loc, fill, array, mlir::ValueRange{loop.getInductionVar()});
        }

        rewriter.replaceOp(op, array);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers SpatialVector construction to a three-element vector
struct SpatialVectorConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    SpatialVectorConstructOpLowering(mlir::MLIRContext* context,
                                     const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto opaqueType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult().getType()));
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!opaqueType || !opaqueType.getTypeData().starts_with("vector<") ||
            !resultType || resultType.getNumElements() != 3 ||
            !resultType.getElementType().isF64() || op->getNumOperands() != 3 ||
            !names || names.size() != 3)
            return mlir::failure();

        llvm::StringRef componentNames[] = {"x", "y", "z"};
        llvm::SmallVector<mlir::Value, 3> components(3);
        for (unsigned index = 0; index < 3; ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name) return mlir::failure();
            unsigned component = 0;
            while (component < 3 && componentNames[component] != name.getValue())
                ++component;
            mlir::Value value = op->getOperand(index);
            if (component == 3 || components[component] ||
                (!value.getType().isF64() && !value.getType().isInteger(64)))
                return rewriter.notifyMatchFailure(
                    op, "expected one numeric value for each SpatialVector component");
            components[component] = value;
        }

        mlir::Location loc = op.getLoc();
        for (mlir::Value& component : components) {
            if (component.getType().isInteger(64))
                component = rewriter.create<mlir::arith::SIToFPOp>(
                    loc, rewriter.getF64Type(), component);
        }

        rewriter.replaceOp(op, makeVector(loc, components, rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers frame symbols to their enum values
struct FrameSymbolOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SymbolOp> {
    explicit FrameSymbolOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SymbolOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto opaqueType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        auto name = op->getAttrOfType<mlir::StringAttr>("name");
        if (!opaqueType || opaqueType.getTypeData() != "frame" || !name)
            return mlir::failure();

        int64_t value;
        if (name.getValue() == "Frame::ECI") value = 0;
        else if (name.getValue() == "Frame::ECEF") value = 1;
        else if (name.getValue() == "Frame::ENU") value = 2;
        else if (name.getValue() == "Frame::Body") value = 3;
        else return rewriter.notifyMatchFailure(op, "unsupported frame symbol");

        auto constant = rewriter.create<mlir::arith::ConstantIntOp>(
            op.getLoc(), value, 32);
        rewriter.replaceOp(op, constant.getResult());
        return mlir::success();
    }
};

// Lowers Sensor::None symbol to an all-zero sensor row
struct SensorSymbolOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SymbolOp> {
    SensorSymbolOpLowering(mlir::MLIRContext* context,
                           const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SymbolOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto name = op->getAttrOfType<mlir::StringAttr>("name");
        if (!name || name.getValue() != "Sensor::None")
            return mlir::failure();

        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getResult().getType()));
        if (!memrefType || memrefType.getRank() != 1 || memrefType.getDimSize(0) != 8)
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value row = rewriter.create<mlir::memref::AllocaOp>(loc, memrefType);
        mlir::Value zero = f64Constant(loc, 0.0, rewriter);
        for (int64_t field = 0; field < 8; ++field) {
            mlir::Value idx = indexConstant(loc, field, rewriter);
            rewriter.create<mlir::memref::StoreOp>(loc, zero, row, mlir::ValueRange{idx});
        }
        rewriter.replaceOp(op, row);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers attitude law symbols to their vector representation
struct AttitudeLawSymbolOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SymbolOp> {
    AttitudeLawSymbolOpLowering(mlir::MLIRContext* context,
                                const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SymbolOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto name = op->getAttrOfType<mlir::StringAttr>("name");
        if (!name) return mlir::failure();

        double kind = -1.0;
        if (name.getValue() == "AttitudeLaw::NadirPointing") kind = 0.0;
        else if (name.getValue() == "AttitudeLaw::SunPointing") kind = 1.0;
        else return mlir::failure();

        auto vecType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult().getType()));
        if (!vecType || vecType.getNumElements() != 2 || !vecType.getElementType().isF64())
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value kindVal = f64Constant(loc, kind, rewriter);
        mlir::Value targetVal = f64Constant(loc, 0.0, rewriter);
        mlir::Value result = rewriter.create<mlir::vector::FromElementsOp>(
            loc, vecType, mlir::ValueRange{kindVal, targetVal});
        rewriter.replaceOp(op, result);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers AttitudeLaw::TargetTracking(target) to the attitude pair with kind 2.
// The target slot stays 0: only Body-frame pointing would read it, and the
// Body frame is out of scope (decision I12).
struct TargetTrackingCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    TargetTrackingCallOpLowering(mlir::MLIRContext* context,
                                 const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || callee.getValue() != "AttitudeLaw::TargetTracking" ||
            op->getNumOperands() != 1 || op->getNumResults() != 1)
            return mlir::failure();

        auto vecType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult(0).getType()));
        if (!vecType || vecType.getNumElements() != 2 || !vecType.getElementType().isF64())
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value kindVal = f64Constant(loc, 2.0, rewriter);
        mlir::Value targetVal = f64Constant(loc, 0.0, rewriter);
        rewriter.replaceOpWithNewOp<mlir::vector::FromElementsOp>(
            op, vecType, mlir::ValueRange{kindVal, targetVal});
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers string literals to a global and a pointer-length pair
struct ConstStringOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstStringOp> {
    ConstStringOpLowering(mlir::MLIRContext* context,
                          const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstStringOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto value = op->getAttrOfType<mlir::StringAttr>("value");
        auto stringType = mlir::dyn_cast<mlir::LLVM::LLVMStructType>(
            typeConverter.convertType(op.getResult().getType()));
        if (!value || !stringType ||
            stringType.getBody().size() != 2 ||
            !mlir::isa<mlir::LLVM::LLVMPointerType>(stringType.getBody()[0]) ||
            !stringType.getBody()[1].isInteger(64))
            return rewriter.notifyMatchFailure(op, "expected the pointer-length string representation");

        for (mlir::OpOperand& use : op.getResult().getUses()) {
            mlir::Operation* user = use.getOwner();
            if (user->getName().getStringRef() != "vyoma.construct") continue;
            auto names = user->getAttrOfType<mlir::ArrayAttr>("arg_names");
            unsigned operand = use.getOperandNumber();
            if (!names || operand >= names.size()) continue;
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[operand]);
            if (name && name.getValue() == "label")
                return rewriter.notifyMatchFailure(op, "asset labels are consumed by their constructor");
        }

        mlir::ModuleOp module = op->getParentOfType<mlir::ModuleOp>();
        if (!module)
            return rewriter.notifyMatchFailure(op, "expected a module for the string global");

        std::string globalName;
        for (uint64_t index = 0;; ++index) {
            globalName = "__vyoma_string_" + std::to_string(index);
            if (!module.lookupSymbol(globalName)) break;
        }

        std::string storage = value.getValue().str();
        storage.push_back('\0');
        mlir::Value pointer = mlir::LLVM::createGlobalString(
            op.getLoc(), rewriter, globalName,
            llvm::StringRef(storage.data(), storage.size()),
            mlir::LLVM::Linkage::Private);
        mlir::Value length = rewriter.create<mlir::arith::ConstantIntOp>(
            op.getLoc(), static_cast<int64_t>(value.getValue().size()), 64);
        mlir::Value string = rewriter.create<mlir::LLVM::UndefOp>(
            op.getLoc(), stringType);
        string = rewriter.create<mlir::LLVM::InsertValueOp>(
            op.getLoc(), string, pointer, 0);
        string = rewriter.create<mlir::LLVM::InsertValueOp>(
            op.getLoc(), string, length, 1);
        rewriter.replaceOp(op, string);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers scalar array literals to a memref and element stores
struct ScalarArrayLiteralOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::MakeArrayOp> {
    ScalarArrayLiteralOpLowering(mlir::MLIRContext* context,
                                 const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::MakeArrayOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto opaqueType = mlir::dyn_cast<mlir::OpaqueType>(op.getArray().getType());
        auto resultType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getArray().getType()));
        if (!opaqueType || !opaqueType.getTypeData().starts_with("array<") ||
            !resultType || resultType.getRank() != 1 ||
            !resultType.getElementType().isIntOrFloat())
            return mlir::failure();

        for (mlir::Value element : op.getElements()) {
            if (element.getType() != resultType.getElementType())
                return rewriter.notifyMatchFailure(
                    op, "array element type does not match its element type");
        }

        mlir::Location loc = op.getLoc();
        mlir::Value count = rewriter.create<mlir::arith::ConstantIndexOp>(
            loc, static_cast<int64_t>(op.getElements().size()));
        mlir::Value array = rewriter.create<mlir::memref::AllocOp>(
            loc, resultType, mlir::ValueRange{count});
        for (unsigned index = 0; index < op.getElements().size(); ++index) {
            mlir::Value offset = rewriter.create<mlir::arith::ConstantIndexOp>(
                loc, static_cast<int64_t>(index));
            rewriter.create<mlir::memref::StoreOp>(
                loc, op.getElements()[index], array, mlir::ValueRange{offset});
        }

        rewriter.replaceOp(op, array);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers fixed aggregate arrays to contiguous row storage
struct AggregateArrayOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::MakeArrayOp> {
    AggregateArrayOpLowering(mlir::MLIRContext* context,
                             const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::MakeArrayOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op->getResult(0).getType()));
        if (!resultType || resultType.getRank() != 2 ||
            !resultType.isDynamicDim(0) ||
            (!resultType.isDynamicDim(1) && resultType.getDimSize(1) <= 0) ||
            !resultType.getElementType().isF64())
            return mlir::failure();

        if (op->getNumOperands() == 0 && resultType.isDynamicDim(1))
            return rewriter.notifyMatchFailure(op, "cannot infer the width of an empty matrix literal");

        mlir::Location loc = op.getLoc();
        mlir::Value columns;
        if (resultType.isDynamicDim(1)) {
            mlir::Value first = op->getOperand(0);
            if (auto vectorType = mlir::dyn_cast<mlir::VectorType>(first.getType())) {
                if (vectorType.getNumElements() != 7 || !vectorType.getElementType().isF64())
                    return rewriter.notifyMatchFailure(op, "expected a seven-field orbit row");
                columns = indexConstant(loc, 7, rewriter);
            } else {
                auto firstType = mlir::dyn_cast<mlir::MemRefType>(first.getType());
                if (!firstType || firstType.getRank() != 1 ||
                    !firstType.getElementType().isF64())
                    return rewriter.notifyMatchFailure(op, "expected one-dimensional f64 matrix rows");
                columns = firstType.isDynamicDim(0)
                              ? rewriter.create<mlir::memref::DimOp>(
                                    loc, first, indexConstant(loc, 0, rewriter)).getResult()
                              : indexConstant(loc, firstType.getDimSize(0), rewriter);
            }
        } else {
            columns = indexConstant(loc, resultType.getDimSize(1), rewriter);
        }

        for (mlir::Value element : op->getOperands()) {
            auto vectorType = mlir::dyn_cast<mlir::VectorType>(element.getType());
            if (vectorType &&
                vectorType.getNumElements() == 7 && vectorType.getElementType().isF64())
                if (resultType.isDynamicDim(1) || resultType.getDimSize(1) == 7)
                    continue;
            auto elementType = mlir::dyn_cast<mlir::MemRefType>(element.getType());
            if (!elementType || elementType.getRank() != 1 ||
                !elementType.getElementType().isF64())
                return mlir::failure();
            if (!resultType.isDynamicDim(1) && !elementType.isDynamicDim(0) &&
                elementType.getDimSize(0) != resultType.getDimSize(1))
                return rewriter.notifyMatchFailure(op, "matrix literal rows have different widths");
        }

        mlir::Value count = rewriter.create<mlir::arith::ConstantIndexOp>(
            loc, static_cast<int64_t>(op->getNumOperands()));
        llvm::SmallVector<mlir::Value, 2> dynamicSizes{count};
        if (resultType.isDynamicDim(1)) dynamicSizes.push_back(columns);
        mlir::Value collection = rewriter.create<mlir::memref::AllocOp>(
            loc, resultType, dynamicSizes);
        for (unsigned row = 0; row < op->getNumOperands(); ++row) {
            mlir::Value rowIndex = rewriter.create<mlir::arith::ConstantIndexOp>(
                loc, static_cast<int64_t>(row));
            mlir::Value element = op->getOperand(row);
            if (auto vectorType = mlir::dyn_cast<mlir::VectorType>(element.getType())) {
                for (int64_t field = 0; field < 7; ++field) {
                    mlir::Value fieldIndex = indexConstant(loc, field, rewriter);
                    mlir::Value value = rewriter.create<mlir::vector::ExtractOp>(
                        loc, element, field);
                    rewriter.create<mlir::memref::StoreOp>(
                        loc, value, collection, mlir::ValueRange{rowIndex, fieldIndex});
                }
                continue;
            }

            auto elementType = mlir::cast<mlir::MemRefType>(element.getType());
            mlir::Value rowColumns = elementType.isDynamicDim(0)
                                         ? rewriter.create<mlir::memref::DimOp>(
                                               loc, element, indexConstant(loc, 0, rewriter)).getResult()
                                         : indexConstant(loc, elementType.getDimSize(0), rewriter);
            if (elementType.isDynamicDim(0) || resultType.isDynamicDim(1)) {
                mlir::Value matches = rewriter.create<mlir::arith::CmpIOp>(
                    loc, mlir::arith::CmpIPredicate::eq, columns, rowColumns);
                mlir::Value mismatch = rewriter.create<mlir::arith::XOrIOp>(
                    loc, matches, rewriter.create<mlir::arith::ConstantIntOp>(loc, 1, 1));
                auto check = rewriter.create<mlir::scf::IfOp>(loc, mismatch, false);
                rewriter.setInsertionPointToStart(check.thenBlock());
                auto fail = op->getParentOfType<mlir::ModuleOp>()
                                .lookupSymbol<mlir::func::FuncOp>("vy_matrix_dimension_fail");
                if (!fail)
                    return rewriter.notifyMatchFailure(op, "requires the matrix dimension failure runtime");
                auto asI64 = [&](mlir::Value value) {
                    return rewriter.create<mlir::arith::IndexCastOp>(
                        loc, rewriter.getI64Type(), value);
                };
                rewriter.create<mlir::func::CallOp>(
                    loc, fail, mlir::ValueRange{asI64(columns), asI64(rowColumns)});
                rewriter.setInsertionPoint(op);
            }
            mlir::Value zero = indexConstant(loc, 0, rewriter);
            mlir::Value one = indexConstant(loc, 1, rewriter);
            auto loop = rewriter.create<mlir::scf::ForOp>(loc, zero, rowColumns, one);
            {
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(loop.getBody());
                mlir::Value value = rewriter.create<mlir::memref::LoadOp>(
                    loc, element, mlir::ValueRange{loop.getInductionVar()});
                rewriter.create<mlir::memref::StoreOp>(
                    loc, value, collection,
                    mlir::ValueRange{rowIndex, loop.getInductionVar()});
            }
        }

        rewriter.replaceOp(op, collection);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers compatible aggregate casts to their shared memref representation
struct AggregateCastOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CastOp> {
    AggregateCastOpLowering(mlir::MLIRContext* context,
                            const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CastOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Value input = op->getOperand(0);
        mlir::Type inputType = typeConverter.convertType(input.getType());
        mlir::Type resultType = typeConverter.convertType(op->getResult(0).getType());
        if (!mlir::isa<mlir::MemRefType>(inputType) || inputType != resultType)
            return mlir::failure();

        rewriter.replaceOp(op, input);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers generic calls to declared standard functions
struct FunctionCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    FunctionCallOpLowering(mlir::MLIRContext* context,
                          const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context, /*benefit=*/0), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto calleeName = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!calleeName) return mlir::failure();

        auto module = op->getParentOfType<mlir::ModuleOp>();
        auto callee = module.lookupSymbol<mlir::func::FuncOp>(calleeName.getValue());
        if (!callee) return mlir::failure();

        mlir::FunctionType functionType = callee.getFunctionType();
        if (functionType.getNumInputs() != op->getNumOperands() ||
            functionType.getNumResults() != op->getNumResults())
            return rewriter.notifyMatchFailure(op, "call signature does not match its function declaration");

        for (unsigned i = 0; i < op->getNumOperands(); ++i) {
            if (op->getOperand(i).getType() != functionType.getInput(i))
                return rewriter.notifyMatchFailure(op, "call operand type does not match its function declaration");
        }
        for (unsigned i = 0; i < op->getNumResults(); ++i) {
            if (typeConverter.convertType(op->getResult(i).getType()) !=
                functionType.getResult(i))
                return rewriter.notifyMatchFailure(op, "call result type does not match its function declaration");
        }

        auto call = rewriter.create<mlir::func::CallOp>(
            op.getLoc(), callee, op->getOperands());
        rewriter.replaceOp(op, call.getResults());
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

struct CollectionLengthCallOpLowering
    : public mlir::OpRewritePattern<mlir::func::CallOp> {
    explicit CollectionLengthCallOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(mlir::func::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::FlatSymbolRefAttr>("callee");
        if (!callee || !callee.getValue().starts_with("vyoma_rt_collection_len_"))
            return mlir::failure();
        if (op->getNumOperands() != 1 || op->getNumResults() != 1 ||
            !op->getResult(0).getType().isIndex())
            return rewriter.notifyMatchFailure(op, "invalid collection length marker");

        auto collection = mlir::dyn_cast<mlir::MemRefType>(op->getOperand(0).getType());
        if (!collection || collection.getRank() == 0)
            return rewriter.notifyMatchFailure(op, "collection must be lowered to a memref first");

        mlir::Location loc = op.getLoc();
        mlir::Value zero = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
        mlir::Value size = rewriter.create<mlir::memref::DimOp>(
            loc, op->getOperand(0), zero);
        rewriter.replaceOp(op, size);
        return mlir::success();
    }
};

// Lowers == and != on Frame values (i32 codes) and Strings (pointer, length).
struct DomainEqCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    explicit DomainEqCallOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || (callee.getValue() != "domain_eq" && callee.getValue() != "domain_neq") ||
            op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();
        const bool equal = callee.getValue() == "domain_eq";
        mlir::Location loc = op.getLoc();
        mlir::Value lhs = op->getOperand(0);
        mlir::Value rhs = op->getOperand(1);

        if (mlir::isa<mlir::IntegerType>(lhs.getType()) && lhs.getType() == rhs.getType()) {
            rewriter.replaceOpWithNewOp<mlir::arith::CmpIOp>(
                op, equal ? mlir::arith::CmpIPredicate::eq : mlir::arith::CmpIPredicate::ne, lhs, rhs);
            return mlir::success();
        }

        mlir::Value lhsPointer = stringPointer(loc, lhs, rewriter);
        mlir::Value rhsPointer = lhsPointer ? stringPointer(loc, rhs, rewriter) : mlir::Value();
        if (!lhsPointer || !rhsPointer)
            return rewriter.notifyMatchFailure(op, "operands are not lowered frames or strings yet");
        auto function = op->getParentOfType<mlir::ModuleOp>()
                            .lookupSymbol<mlir::func::FuncOp>("vy_str_eq");
        if (!function)
            return op->emitOpError("requires the vy_str_eq runtime declaration");
        mlir::Value lhsLength = rewriter.create<mlir::LLVM::ExtractValueOp>(loc, lhs, 1);
        mlir::Value rhsLength = rewriter.create<mlir::LLVM::ExtractValueOp>(loc, rhs, 1);
        mlir::Value same = rewriter.create<mlir::func::CallOp>(
            loc, function, mlir::ValueRange{lhsPointer, lhsLength, rhsPointer, rhsLength}).getResult(0);
        mlir::Value zero = rewriter.create<mlir::arith::ConstantIntOp>(loc, 0, 32);
        rewriter.replaceOpWithNewOp<mlir::arith::CmpIOp>(
            op, equal ? mlir::arith::CmpIPredicate::ne : mlir::arith::CmpIPredicate::eq, same, zero);
        return mlir::success();
    }
};

// Lowers spatial vector calls to arithmetic and vector operations
struct VectorCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    VectorCallOpLowering(mlir::MLIRContext* context,
                         const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || !callee.getValue().starts_with("vec_") ||
            op->getNumResults() != 1)
            return mlir::failure();

        auto resultType = typeConverter.convertType(op.getResult(0).getType());
        if (!resultType) return mlir::failure();
        auto resultVectorType = mlir::dyn_cast<mlir::VectorType>(resultType);
        if (resultVectorType &&
            (resultVectorType.getNumElements() != 3 ||
             !resultVectorType.getElementType().isF64()))
            return mlir::failure();

        auto vectorType = [&](mlir::Value value) {
            auto type = mlir::dyn_cast<mlir::VectorType>(value.getType());
            return type && type.getNumElements() == 3 &&
                   type.getElementType().isF64();
        };
        auto components = [&](mlir::Value value) {
            llvm::SmallVector<mlir::Value, 3> values;
            for (int64_t index = 0; index < 3; ++index)
                values.push_back(rewriter.create<mlir::vector::ExtractOp>(
                    op.getLoc(), value, index));
            return values;
        };
        auto scalarResult = [&]() {
            return op->getNumResults() == 1 && resultType.isF64();
        };
        auto vectorResult = [&]() {
            return op->getNumResults() == 1 && resultVectorType &&
                   resultVectorType.getNumElements() == 3 &&
                   resultVectorType.getElementType().isF64();
        };
        // Shape checks: operands and results must be vector<3xf64> or f64.
        auto binaryVectors = [&]() {
            return op->getNumOperands() == 2 && vectorType(op->getOperand(0)) &&
                   vectorType(op->getOperand(1));
        };

        mlir::Location loc = op.getLoc();
        llvm::StringRef name = callee.getValue();
        // Componentwise add and subtract.
        if (name == "vec_add" || name == "vec_sub") {
            if (!binaryVectors() || !vectorResult()) return mlir::failure();
            auto lhs = components(op->getOperand(0));
            auto rhs = components(op->getOperand(1));
            llvm::SmallVector<mlir::Value, 3> values;
            for (unsigned index = 0; index < 3; ++index) {
                if (name == "vec_add") {
                    values.push_back(rewriter.create<mlir::arith::AddFOp>(
                        loc, lhs[index], rhs[index]));
                } else {
                    values.push_back(rewriter.create<mlir::arith::SubFOp>(
                        loc, lhs[index], rhs[index]));
                }
            }
            rewriter.replaceOp(op, makeVector(loc, values, rewriter));
            return mlir::success();
        }

        // Vector times or divided by a scalar.
        if (name == "vec_scale" || name == "vec_div") {
            if (op->getNumOperands() != 2 ||
                !vectorType(op->getOperand(0)) ||
                !op->getOperand(1).getType().isF64() || !vectorResult())
                return mlir::failure();
            auto lhs = components(op->getOperand(0));
            llvm::SmallVector<mlir::Value, 3> values;
            for (mlir::Value component : lhs) {
                if (name == "vec_scale") {
                    values.push_back(rewriter.create<mlir::arith::MulFOp>(
                        loc, component, op->getOperand(1)));
                } else {
                    values.push_back(rewriter.create<mlir::arith::DivFOp>(
                        loc, component, op->getOperand(1)));
                }
            }
            rewriter.replaceOp(op, makeVector(loc, values, rewriter));
            return mlir::success();
        }

        // One vector: negate, magnitude, unit vector.
        if (name == "vec_neg" || name == "vec_mag" || name == "vec_unit") {
            if (op->getNumOperands() != 1 || !vectorType(op->getOperand(0)))
                return mlir::failure();
            if ((name == "vec_neg" || name == "vec_unit") && !vectorResult())
                return mlir::failure();
            if (name == "vec_mag" && !scalarResult())
                return mlir::failure();
            auto input = components(op->getOperand(0));
            if (name == "vec_neg") {
                llvm::SmallVector<mlir::Value, 3> values;
                for (mlir::Value component : input)
                    values.push_back(rewriter.create<mlir::arith::NegFOp>(loc, component));
                rewriter.replaceOp(op, makeVector(loc, values, rewriter));
                return mlir::success();
            }

            mlir::Value sum = rewriter.create<mlir::arith::MulFOp>(
                loc, input[0], input[0]);
            for (unsigned index = 1; index < 3; ++index) {
                mlir::Value square = rewriter.create<mlir::arith::MulFOp>(
                    loc, input[index], input[index]);
                sum = rewriter.create<mlir::arith::AddFOp>(loc, sum, square);
            }
            mlir::Value magnitude = rewriter.create<mlir::math::SqrtOp>(loc, sum);
            if (name == "vec_mag") {
                rewriter.replaceOp(op, magnitude);
                return mlir::success();
            }
            // unit() of a zero vector has no direction: stop with a runtime error
            // instead of returning NaN components.
            if (auto fail = op->getParentOfType<mlir::ModuleOp>()
                                .lookupSymbol<mlir::func::FuncOp>("vy_zero_vector_fail")) {
                mlir::Value zero = rewriter.create<mlir::arith::ConstantFloatOp>(
                    loc, rewriter.getF64Type(), llvm::APFloat(0.0));
                mlir::Value isZero = rewriter.create<mlir::arith::CmpFOp>(
                    loc, mlir::arith::CmpFPredicate::OEQ, magnitude, zero);
                auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, isZero, /*withElse=*/false);
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(ifOp.thenBlock());
                int32_t line = 0, column = 0;
                if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
                    line = static_cast<int32_t>(fileLoc.getLine());
                    column = static_cast<int32_t>(fileLoc.getColumn());
                }
                rewriter.create<mlir::func::CallOp>(loc, fail, mlir::ValueRange{
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32),
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32)});
            }
            llvm::SmallVector<mlir::Value, 3> values;
            for (mlir::Value component : input)
                values.push_back(rewriter.create<mlir::arith::DivFOp>(
                    loc, component, magnitude));
            rewriter.replaceOp(op, makeVector(loc, values, rewriter));
            return mlir::success();
        }

        // Two vectors: dot, cross, and == / != (all / any component).
        if (name == "vec_dot" || name == "vec_cross" ||
            name == "vec_eq" || name == "vec_neq") {
            if (!binaryVectors()) return mlir::failure();
            if (name == "vec_dot" && !scalarResult()) return mlir::failure();
            if (name == "vec_cross" && !vectorResult()) return mlir::failure();
            if ((name == "vec_eq" || name == "vec_neq") &&
                !resultType.isInteger(1))
                return mlir::failure();
            auto lhs = components(op->getOperand(0));
            auto rhs = components(op->getOperand(1));
            if (name == "vec_dot") {
                mlir::Value sum = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[0], rhs[0]);
                for (unsigned index = 1; index < 3; ++index) {
                    mlir::Value product = rewriter.create<mlir::arith::MulFOp>(
                        loc, lhs[index], rhs[index]);
                    sum = rewriter.create<mlir::arith::AddFOp>(loc, sum, product);
                }
                rewriter.replaceOp(op, sum);
                return mlir::success();
            }
            if (name == "vec_cross") {
                mlir::Value p12 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[1], rhs[2]);
                mlir::Value p21 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[2], rhs[1]);
                mlir::Value p20 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[2], rhs[0]);
                mlir::Value p02 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[0], rhs[2]);
                mlir::Value p01 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[0], rhs[1]);
                mlir::Value p10 = rewriter.create<mlir::arith::MulFOp>(
                    loc, lhs[1], rhs[0]);
                mlir::Value x = rewriter.create<mlir::arith::SubFOp>(loc, p12, p21);
                mlir::Value y = rewriter.create<mlir::arith::SubFOp>(loc, p20, p02);
                mlir::Value z = rewriter.create<mlir::arith::SubFOp>(loc, p01, p10);
                llvm::SmallVector<mlir::Value, 3> values{x, y, z};
                rewriter.replaceOp(op, makeVector(loc, values, rewriter));
                return mlir::success();
            }
            mlir::Value comparison = rewriter.create<mlir::arith::CmpFOp>(
                loc, name == "vec_eq" ? mlir::arith::CmpFPredicate::OEQ
                                       : mlir::arith::CmpFPredicate::UNE,
                lhs[0], rhs[0]);
            for (unsigned index = 1; index < 3; ++index) {
                mlir::Value componentComparison = rewriter.create<mlir::arith::CmpFOp>(
                    loc, name == "vec_eq" ? mlir::arith::CmpFPredicate::OEQ
                                           : mlir::arith::CmpFPredicate::UNE,
                    lhs[index], rhs[index]);
                if (name == "vec_eq") {
                    comparison = rewriter.create<mlir::arith::AndIOp>(
                        loc, comparison, componentComparison);
                } else {
                    comparison = rewriter.create<mlir::arith::OrIOp>(
                        loc, comparison, componentComparison);
                }
            }
            rewriter.replaceOp(op, comparison);
            return mlir::success();
        }

        return mlir::failure();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Creates an f64 constant for the lowering patterns
mlir::Value f64Constant(mlir::Location loc, double value,
                        mlir::PatternRewriter& rewriter) {
    return rewriter.create<mlir::arith::ConstantFloatOp>(
        loc, rewriter.getF64Type(), llvm::APFloat(value));
}

// Creates an index constant for a station field
mlir::Value indexConstant(mlir::Location loc, int64_t value,
                          mlir::PatternRewriter& rewriter) {
    return rewriter.create<mlir::arith::ConstantIndexOp>(loc, value);
}

// Loads one value from a ground asset row
mlir::Value loadStationField(mlir::Location loc, mlir::Value station,
                             int64_t field, mlir::PatternRewriter& rewriter) {
    mlir::Value index = indexConstant(loc, field, rewriter);
    return rewriter.create<mlir::memref::LoadOp>(loc, station,
                                                 mlir::ValueRange{index});
}

// Maps numeric ground asset fields to their row offsets
int64_t groundAssetFieldIndex(llvm::StringRef field) {
    if (field == "latitude") return 0;
    if (field == "longitude") return 1;
    if (field == "altitude") return 2;
    if (field == "min_elevation") return 3;
    return -1;
}

// Maps numeric satellite fields to their row offsets
int64_t satelliteFieldIndex(llvm::StringRef field) {
    if (field == "mass") return 7;
    if (field == "drag_coefficient") return 8;
    return -1;
}

// Builds a fixed-size f64 vector from its elements
mlir::Value makeVector(mlir::Location loc, llvm::ArrayRef<mlir::Value> values,
                       mlir::PatternRewriter& rewriter) {
    auto type = mlir::VectorType::get({static_cast<int64_t>(values.size())},
                                      rewriter.getF64Type());
    return rewriter.create<mlir::vector::FromElementsOp>(loc, type, values);
}

// Lowers method calls on orbits (propagate) and matrices (transpose, inverse,
// det, mult) to loops and runtime calls.
struct DomainMethodCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    DomainMethodCallOpLowering(mlir::MLIRContext* context,
                               const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || !op->hasAttr("method") || op->getNumOperands() == 0 ||
            op->getNumResults() != 1)
            return mlir::failure();

        llvm::StringRef name = callee.getValue();
        mlir::Location loc = op.getLoc();
        mlir::ModuleOp module = op->getParentOfType<mlir::ModuleOp>();
        auto resultType = typeConverter.convertType(op.getResult(0).getType());
        auto dimension = [&](mlir::Value value, int64_t axis) {
            mlir::Value axisValue = indexConstant(loc, axis, rewriter);
            return rewriter.create<mlir::memref::DimOp>(loc, value, axisValue).getResult();
        };
        auto asI64 = [&](mlir::Value value) {
            return rewriter.create<mlir::arith::IndexCastOp>(
                loc, rewriter.getI64Type(), value).getResult();
        };
        // orbit.propagate(start:, duration:, step:) gives one 7-element orbit row
        // per step: elements 0-4 copied, 5 = mean anomaly advanced to that epoch,
        // 6 = the epoch.
        if (name == "propagate") {
            auto orbitType = mlir::dyn_cast<mlir::VectorType>(op->getOperand(0).getType());
            auto arrayType = mlir::dyn_cast<mlir::MemRefType>(resultType);
            auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
            if (!orbitType || orbitType.getNumElements() != 7 ||
                !orbitType.getElementType().isF64() || op->getNumOperands() != 4 ||
                !arrayType || arrayType.getRank() != 2 || arrayType.getDimSize(1) != 7 ||
                !names || names.size() != 3)
                return rewriter.notifyMatchFailure(op, "expected an orbit and named propagation bounds");

            // Named arguments may come in any order; map them to start/duration/step.
            llvm::SmallVector<mlir::Value, 3> bounds(3);
            for (unsigned index = 0; index < names.size(); ++index) {
                auto argumentName = mlir::dyn_cast<mlir::StringAttr>(names[index]);
                if (!argumentName) return mlir::failure();
                unsigned slot = argumentName.getValue() == "start" ? 0 :
                                argumentName.getValue() == "duration" ? 1 :
                                argumentName.getValue() == "step" ? 2 : 3;
                if (slot == 3 || bounds[slot])
                    return rewriter.notifyMatchFailure(op, "unexpected propagation argument");
                bounds[slot] = op->getOperand(index + 1);
            }
            if (!bounds[0] || !bounds[1] || !bounds[2] ||
                !bounds[0].getType().isF64() || !bounds[1].getType().isF64() ||
                !bounds[2].getType().isF64())
                return rewriter.notifyMatchFailure(op, "expected start, duration and step values");

            llvm::SmallVector<mlir::Value, 7> orbitElements;
            for (int64_t field = 0; field < 7; ++field) {
                mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(
                    loc, op->getOperand(0), field);
                orbitElements.push_back(element);
            }
            // The runtime computes the row count; an scf.for fills the rows.
            auto countFunction = module.lookupSymbol<mlir::func::FuncOp>(
                "vy_orbit_propagate_count");
            if (!countFunction)
                return rewriter.notifyMatchFailure(op, "requires the orbit propagation runtime declarations");

            mlir::Value count = rewriter.create<mlir::func::CallOp>(
                loc, countFunction,
                mlir::ValueRange{bounds[0], bounds[1], bounds[2],
                                 orbitElements[0], orbitElements[1]}).getResult(0);
            mlir::Value countIndex = rewriter.create<mlir::arith::IndexCastOp>(
                loc, rewriter.getIndexType(), count);
            mlir::Value output = rewriter.create<mlir::memref::AllocOp>(
                loc, arrayType, mlir::ValueRange{countIndex});
            mlir::Value aSquared = rewriter.create<mlir::arith::MulFOp>(
                loc, orbitElements[0], orbitElements[0]);
            mlir::Value aCubed = rewriter.create<mlir::arith::MulFOp>(
                loc, aSquared, orbitElements[0]);
            mlir::Value meanMotion = rewriter.create<mlir::math::SqrtOp>(
                loc, rewriter.create<mlir::arith::DivFOp>(
                    loc, f64Constant(loc, MU_EARTH, rewriter), aCubed));
            mlir::Value zero = indexConstant(loc, 0, rewriter);
            mlir::Value one = indexConstant(loc, 1, rewriter);
            auto loop = rewriter.create<mlir::scf::ForOp>(
                loc, zero, countIndex, one);
            rewriter.setInsertionPointToStart(loop.getBody());
            mlir::Value index = loop.getInductionVar();
            mlir::Value indexI64 = rewriter.create<mlir::arith::IndexCastOp>(
                loc, rewriter.getI64Type(), index);
            mlir::Value indexF64 = rewriter.create<mlir::arith::SIToFPOp>(
                loc, rewriter.getF64Type(), indexI64);
            mlir::Value epoch = rewriter.create<mlir::arith::AddFOp>(
                loc, bounds[0], rewriter.create<mlir::arith::MulFOp>(
                    loc, indexF64, bounds[2]));
            mlir::Value meanAnomaly = rewriter.create<mlir::arith::AddFOp>(
                loc, orbitElements[5], rewriter.create<mlir::arith::MulFOp>(
                    loc, meanMotion, rewriter.create<mlir::arith::SubFOp>(
                        loc, epoch, orbitElements[6])));
            for (int64_t field = 0; field < 5; ++field) {
                mlir::Value fieldIndex = indexConstant(loc, field, rewriter);
                rewriter.create<mlir::memref::StoreOp>(
                    loc, orbitElements[field], output,
                    mlir::ValueRange{index, fieldIndex});
            }
            mlir::Value meanIndex = indexConstant(loc, 5, rewriter);
            mlir::Value epochIndex = indexConstant(loc, 6, rewriter);
            rewriter.create<mlir::memref::StoreOp>(
                loc, meanAnomaly, output, mlir::ValueRange{index, meanIndex});
            rewriter.create<mlir::memref::StoreOp>(
                loc, epoch, output, mlir::ValueRange{index, epochIndex});
            rewriter.setInsertionPoint(op);
            rewriter.replaceOp(op, output);
            return mlir::success();
        }

        // Matrix methods: operate on the raw data pointer through runtime calls.
        if (name != "transpose" && name != "inverse" && name != "det" && name != "mult")
            return mlir::failure();
        if ((name == "mult" && op->getNumOperands() != 2) ||
            (name != "mult" && op->getNumOperands() != 1))
            return rewriter.notifyMatchFailure(op, "unexpected matrix method argument count");
        auto matrixType = mlir::dyn_cast<mlir::MemRefType>(op->getOperand(0).getType());
        if (!matrixType || matrixType.getRank() != 2 ||
            !matrixType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a two-dimensional f64 matrix");
        mlir::Value lhs = op->getOperand(0);
        mlir::Value rows = dimension(lhs, 0);
        mlir::Value columns = dimension(lhs, 1);
        mlir::Value inputPointer = collectionDataPointer(loc, lhs, rewriter);
        if (!inputPointer)
            return rewriter.notifyMatchFailure(op, "could not get matrix data pointer");

        if (name == "det") {
            auto function = module.lookupSymbol<mlir::func::FuncOp>("vy_matrix_determinant");
            if (!function || !resultType.isF64()) return mlir::failure();
            mlir::Value determinant = rewriter.create<mlir::func::CallOp>(
                loc, function, mlir::ValueRange{inputPointer, asI64(rows), asI64(columns)}).getResult(0);
            rewriter.replaceOp(op, determinant);
            return mlir::success();
        }

        if (name == "mult" && op->getNumOperands() == 2) {
            if (auto vectorType = mlir::dyn_cast<mlir::VectorType>(op->getOperand(1).getType())) {
                if (vectorType.getNumElements() != 3 ||
                    !vectorType.getElementType().isF64() ||
                    !mlir::isa<mlir::VectorType>(resultType))
                    return rewriter.notifyMatchFailure(op, "expected a three-element vector result");
                auto vectorBufferType = mlir::MemRefType::get({3}, rewriter.getF64Type());
                mlir::Value vectorBuffer = rewriter.create<mlir::memref::AllocaOp>(loc, vectorBufferType);
                mlir::Value outputBuffer = rewriter.create<mlir::memref::AllocaOp>(loc, vectorBufferType);
                for (int64_t index = 0; index < 3; ++index) {
                    mlir::Value component = rewriter.create<mlir::vector::ExtractOp>(
                        loc, op->getOperand(1), index);
                    mlir::Value elementIndex = indexConstant(loc, index, rewriter);
                    rewriter.create<mlir::memref::StoreOp>(
                        loc, component, vectorBuffer, mlir::ValueRange{elementIndex});
                }
                mlir::Value vectorPointer = memrefDataPointer(loc, vectorBuffer, rewriter);
                mlir::Value outputPointer = memrefDataPointer(loc, outputBuffer, rewriter);
                auto function = module.lookupSymbol<mlir::func::FuncOp>(
                    "vy_matrix_vector_multiply");
                if (!vectorPointer || !outputPointer || !function) return mlir::failure();
                rewriter.create<mlir::func::CallOp>(
                    loc, function, mlir::ValueRange{inputPointer, vectorPointer,
                                                    outputPointer, asI64(rows), asI64(columns)});
                llvm::SmallVector<mlir::Value, 3> components;
                for (int64_t index = 0; index < 3; ++index) {
                    mlir::Value elementIndex = indexConstant(loc, index, rewriter);
                    components.push_back(rewriter.create<mlir::memref::LoadOp>(
                        loc, outputBuffer, mlir::ValueRange{elementIndex}));
                }
                rewriter.replaceOp(op, makeVector(loc, components, rewriter));
                return mlir::success();
            }

            // Matrix times matrix.
            auto rhsType = mlir::dyn_cast<mlir::MemRefType>(op->getOperand(1).getType());
            auto outputType = mlir::dyn_cast<mlir::MemRefType>(resultType);
            if (!rhsType || rhsType.getRank() != 2 || !rhsType.getElementType().isF64() ||
                !outputType || outputType.getRank() != 2 ||
                !outputType.getElementType().isF64())
                return rewriter.notifyMatchFailure(op, "expected a matrix result");
            mlir::Value rhsRows = dimension(op->getOperand(1), 0);
            mlir::Value rhsColumns = dimension(op->getOperand(1), 1);
            mlir::Value rhsPointer = collectionDataPointer(loc, op->getOperand(1), rewriter);
            if (!rhsPointer) return mlir::failure();
            mlir::Value output = rewriter.create<mlir::memref::AllocOp>(
                loc, outputType, mlir::ValueRange{rows, rhsColumns});
            mlir::Value outputPointer = collectionDataPointer(loc, output, rewriter);
            auto function = module.lookupSymbol<mlir::func::FuncOp>("vy_matrix_multiply");
            if (!outputPointer || !function) return mlir::failure();
            rewriter.create<mlir::func::CallOp>(
                loc, function, mlir::ValueRange{inputPointer, rhsPointer, outputPointer,
                                                asI64(rows), asI64(columns),
                                                asI64(rhsRows), asI64(rhsColumns)});
            rewriter.replaceOp(op, output);
            return mlir::success();
        }

        // transpose and inverse.
        auto outputType = mlir::dyn_cast<mlir::MemRefType>(resultType);
        if (!outputType || outputType.getRank() != 2 ||
            !outputType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a matrix result");
        auto function = module.lookupSymbol<mlir::func::FuncOp>(
            name == "transpose" ? "vy_matrix_transpose" : "vy_matrix_inverse");
        if (!function) return mlir::failure();
        mlir::Value outputRows = name == "transpose" ? columns : rows;
        mlir::Value outputColumns = name == "transpose" ? rows : columns;
        mlir::Value output = rewriter.create<mlir::memref::AllocOp>(
            loc, outputType, mlir::ValueRange{outputRows, outputColumns});
        mlir::Value outputPointer = collectionDataPointer(loc, output, rewriter);
        if (!outputPointer) return mlir::failure();
        llvm::SmallVector<mlir::Value, 4> arguments{
            inputPointer, outputPointer, asI64(rows), asI64(columns)};
        rewriter.create<mlir::func::CallOp>(loc, function, arguments);
        rewriter.replaceOp(op, output);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Computes the ECEF position from the ground asset fields
mlir::Value stationPosition(mlir::Location loc, mlir::Value station,
                            mlir::PatternRewriter& rewriter) {
    mlir::Value lat = loadStationField(loc, station, 0, rewriter);
    mlir::Value lon = loadStationField(loc, station, 1, rewriter);
    mlir::Value alt = loadStationField(loc, station, 2, rewriter);
    mlir::Value sinLat = rewriter.create<mlir::math::SinOp>(loc, lat);
    mlir::Value cosLat = rewriter.create<mlir::math::CosOp>(loc, lat);
    mlir::Value sinLon = rewriter.create<mlir::math::SinOp>(loc, lon);
    mlir::Value cosLon = rewriter.create<mlir::math::CosOp>(loc, lon);

    // Uses the shared WGS84 constants for the station position
    mlir::Value one = f64Constant(loc, 1.0, rewriter);
    mlir::Value oneMinusE2 = f64Constant(loc, 1.0 - WGS84_E2, rewriter);
    mlir::Value e2Value = f64Constant(loc, WGS84_E2, rewriter);
    mlir::Value axis = f64Constant(loc, WGS84_A, rewriter);

    mlir::Value sinLatSq = rewriter.create<mlir::arith::MulFOp>(loc, sinLat, sinLat);
    mlir::Value e2SinLatSq = rewriter.create<mlir::arith::MulFOp>(loc, e2Value, sinLatSq);
    mlir::Value denominator = rewriter.create<mlir::arith::SubFOp>(loc, one, e2SinLatSq);
    mlir::Value radius = rewriter.create<mlir::arith::DivFOp>(
        loc, axis, rewriter.create<mlir::math::SqrtOp>(loc, denominator));
    mlir::Value radiusPlusAlt = rewriter.create<mlir::arith::AddFOp>(loc, radius, alt);
    mlir::Value cosLatCosLon = rewriter.create<mlir::arith::MulFOp>(loc, cosLat, cosLon);
    mlir::Value cosLatSinLon = rewriter.create<mlir::arith::MulFOp>(loc, cosLat, sinLon);
    mlir::Value x = rewriter.create<mlir::arith::MulFOp>(
        loc, radiusPlusAlt, cosLatCosLon);
    mlir::Value y = rewriter.create<mlir::arith::MulFOp>(
        loc, radiusPlusAlt, cosLatSinLon);
    mlir::Value radiusOneMinusE2 = rewriter.create<mlir::arith::MulFOp>(
        loc, radius, oneMinusE2);
    mlir::Value zRadius = rewriter.create<mlir::arith::AddFOp>(
        loc, radiusOneMinusE2, alt);
    mlir::Value z = rewriter.create<mlir::arith::MulFOp>(loc, zRadius, sinLat);
    return makeVector(loc, {x, y, z}, rewriter);
}

// Computes the local up vector from the ground asset coordinates
mlir::Value stationUpVector(mlir::Location loc, mlir::Value station,
                            mlir::PatternRewriter& rewriter) {
    mlir::Value lat = loadStationField(loc, station, 0, rewriter);
    mlir::Value lon = loadStationField(loc, station, 1, rewriter);
    mlir::Value sinLat = rewriter.create<mlir::math::SinOp>(loc, lat);
    mlir::Value cosLat = rewriter.create<mlir::math::CosOp>(loc, lat);
    mlir::Value sinLon = rewriter.create<mlir::math::SinOp>(loc, lon);
    mlir::Value cosLon = rewriter.create<mlir::math::CosOp>(loc, lon);
    mlir::Value x = rewriter.create<mlir::arith::MulFOp>(loc, cosLat, cosLon);
    mlir::Value y = rewriter.create<mlir::arith::MulFOp>(loc, cosLat, sinLon);
    return makeVector(loc, {x, y, sinLat}, rewriter);
}

// Computes the sine of elevation from the ECEF position and ground asset
mlir::Value sineElevation(mlir::Location loc, mlir::Value position,
                          mlir::Value station, mlir::PatternRewriter& rewriter) {
    mlir::Value stationPos = stationPosition(loc, station, rewriter);
    mlir::Value up = stationUpVector(loc, station, rewriter);
    mlir::Value dx = rewriter.create<mlir::arith::SubFOp>(
        loc, rewriter.create<mlir::vector::ExtractOp>(loc, position, 0),
        rewriter.create<mlir::vector::ExtractOp>(loc, stationPos, 0));
    mlir::Value dy = rewriter.create<mlir::arith::SubFOp>(
        loc, rewriter.create<mlir::vector::ExtractOp>(loc, position, 1),
        rewriter.create<mlir::vector::ExtractOp>(loc, stationPos, 1));
    mlir::Value dz = rewriter.create<mlir::arith::SubFOp>(
        loc, rewriter.create<mlir::vector::ExtractOp>(loc, position, 2),
        rewriter.create<mlir::vector::ExtractOp>(loc, stationPos, 2));
    mlir::Value ux = rewriter.create<mlir::vector::ExtractOp>(loc, up, 0);
    mlir::Value uy = rewriter.create<mlir::vector::ExtractOp>(loc, up, 1);
    mlir::Value uz = rewriter.create<mlir::vector::ExtractOp>(loc, up, 2);
    mlir::Value xTerm = rewriter.create<mlir::arith::MulFOp>(loc, dx, ux);
    mlir::Value yTerm = rewriter.create<mlir::arith::MulFOp>(loc, dy, uy);
    mlir::Value zTerm = rewriter.create<mlir::arith::MulFOp>(loc, dz, uz);
    mlir::Value dotXY = rewriter.create<mlir::arith::AddFOp>(loc, xTerm, yTerm);
    mlir::Value dot = rewriter.create<mlir::arith::AddFOp>(loc, dotXY, zTerm);
    mlir::Value dxSq = rewriter.create<mlir::arith::MulFOp>(loc, dx, dx);
    mlir::Value dySq = rewriter.create<mlir::arith::MulFOp>(loc, dy, dy);
    mlir::Value dzSq = rewriter.create<mlir::arith::MulFOp>(loc, dz, dz);
    mlir::Value normXY = rewriter.create<mlir::arith::AddFOp>(loc, dxSq, dySq);
    mlir::Value normSq = rewriter.create<mlir::arith::AddFOp>(loc, normXY, dzSq);
    mlir::Value norm = rewriter.create<mlir::math::SqrtOp>(loc, normSq);
    mlir::Value result = rewriter.create<mlir::arith::DivFOp>(loc, dot, norm);
    mlir::Value one = f64Constant(loc, 1.0, rewriter);
    mlir::Value negOne = f64Constant(loc, -1.0, rewriter);
    mlir::Value above = rewriter.create<mlir::arith::CmpFOp>(loc, mlir::arith::CmpFPredicate::OGT, result, one);
    mlir::Value below = rewriter.create<mlir::arith::CmpFOp>(loc, mlir::arith::CmpFPredicate::OLT, result, negOne);
    result = rewriter.create<mlir::arith::SelectOp>(loc, above, one, result);
    result = rewriter.create<mlir::arith::SelectOp>(loc, below, negOne, result);
    return result;
}

// Lowers v.in_frame(Frame::ENU, station): the ECEF offset from the station
// rotated into the local East-North-Up axes
struct EnuCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    explicit EnuCallOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || callee.getValue() != "to_enu" ||
            op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();

        mlir::Value position = op->getOperand(0);
        mlir::Value station = op->getOperand(1);
        auto positionType = mlir::dyn_cast<mlir::VectorType>(position.getType());
        auto stationType = mlir::dyn_cast<mlir::MemRefType>(station.getType());
        if (!positionType || positionType.getNumElements() != 3 ||
            !stationType || stationType.getRank() != 1)
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value stationPos = stationPosition(loc, station, rewriter);
        auto offset = [&](int64_t axis) -> mlir::Value {
            return rewriter.create<mlir::arith::SubFOp>(
                loc, rewriter.create<mlir::vector::ExtractOp>(loc, position, axis),
                rewriter.create<mlir::vector::ExtractOp>(loc, stationPos, axis));
        };
        mlir::Value dx = offset(0);
        mlir::Value dy = offset(1);
        mlir::Value dz = offset(2);

        mlir::Value lat = loadStationField(loc, station, 0, rewriter);
        mlir::Value lon = loadStationField(loc, station, 1, rewriter);
        mlir::Value sinLat = rewriter.create<mlir::math::SinOp>(loc, lat);
        mlir::Value cosLat = rewriter.create<mlir::math::CosOp>(loc, lat);
        mlir::Value sinLon = rewriter.create<mlir::math::SinOp>(loc, lon);
        mlir::Value cosLon = rewriter.create<mlir::math::CosOp>(loc, lon);
        auto mul = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::MulFOp>(loc, a, b);
        };
        auto add = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::AddFOp>(loc, a, b);
        };
        auto sub = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::SubFOp>(loc, a, b);
        };

        // e = -sin(lon) dx + cos(lon) dy
        mlir::Value east = sub(mul(cosLon, dy), mul(sinLon, dx));
        // n = -sin(lat) (cos(lon) dx + sin(lon) dy) + cos(lat) dz
        mlir::Value horizontal = add(mul(cosLon, dx), mul(sinLon, dy));
        mlir::Value north = sub(mul(cosLat, dz), mul(sinLat, horizontal));
        // u = cos(lat) (cos(lon) dx + sin(lon) dy) + sin(lat) dz
        mlir::Value up = add(mul(cosLat, horizontal), mul(sinLat, dz));

        rewriter.replaceOp(op, makeVector(loc, {east, north, up}, rewriter));
        return mlir::success();
    }
};

// Lowers v.in_frame(Frame::ECEF, station) for an ENU vector: the ENU axes
// rotated back to ECEF, plus the station position (inverse of to_enu)
struct FromEnuCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    explicit FromEnuCallOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || callee.getValue() != "from_enu" ||
            op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();

        mlir::Value enu = op->getOperand(0);
        mlir::Value station = op->getOperand(1);
        auto enuType = mlir::dyn_cast<mlir::VectorType>(enu.getType());
        auto stationType = mlir::dyn_cast<mlir::MemRefType>(station.getType());
        if (!enuType || enuType.getNumElements() != 3 ||
            !stationType || stationType.getRank() != 1)
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        auto mul = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::MulFOp>(loc, a, b);
        };
        auto add = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::AddFOp>(loc, a, b);
        };
        auto sub = [&](mlir::Value a, mlir::Value b) -> mlir::Value {
            return rewriter.create<mlir::arith::SubFOp>(loc, a, b);
        };
        mlir::Value east = rewriter.create<mlir::vector::ExtractOp>(loc, enu, 0);
        mlir::Value north = rewriter.create<mlir::vector::ExtractOp>(loc, enu, 1);
        mlir::Value up = rewriter.create<mlir::vector::ExtractOp>(loc, enu, 2);

        mlir::Value lat = loadStationField(loc, station, 0, rewriter);
        mlir::Value lon = loadStationField(loc, station, 1, rewriter);
        mlir::Value sinLat = rewriter.create<mlir::math::SinOp>(loc, lat);
        mlir::Value cosLat = rewriter.create<mlir::math::CosOp>(loc, lat);
        mlir::Value sinLon = rewriter.create<mlir::math::SinOp>(loc, lon);
        mlir::Value cosLon = rewriter.create<mlir::math::CosOp>(loc, lon);

        // h = cos(lat) u - sin(lat) n: the offset's length in the equatorial plane
        mlir::Value horizontal = sub(mul(cosLat, up), mul(sinLat, north));
        // dx = cos(lon) h - sin(lon) e, dy = sin(lon) h + cos(lon) e
        mlir::Value dx = sub(mul(cosLon, horizontal), mul(sinLon, east));
        mlir::Value dy = add(mul(sinLon, horizontal), mul(cosLon, east));
        // dz = cos(lat) n + sin(lat) u
        mlir::Value dz = add(mul(cosLat, north), mul(sinLat, up));

        mlir::Value stationPos = stationPosition(loc, station, rewriter);
        auto shifted = [&](mlir::Value offset, int64_t axis) -> mlir::Value {
            return add(rewriter.create<mlir::vector::ExtractOp>(loc, stationPos, axis), offset);
        };
        rewriter.replaceOp(op, makeVector(loc, {shifted(dx, 0), shifted(dy, 1), shifted(dz, 2)},
                                          rewriter));
        return mlir::success();
    }
};

// Lowers rotate_transpose(matrix, v) = matrix^T v. The frame matrix is a
// rotation, so its transpose is the ECEF -> ECI rotation.
struct RotateTransposeCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    explicit RotateTransposeCallOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        if (!callee || callee.getValue() != "rotate_transpose" ||
            op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();
        mlir::Value matrix = op->getOperand(0);
        mlir::Value vector = op->getOperand(1);
        auto matrixType = mlir::dyn_cast<mlir::VectorType>(matrix.getType());
        auto vectorType = mlir::dyn_cast<mlir::VectorType>(vector.getType());
        if (!matrixType || !vectorType || matrixType.getNumElements() != 9 ||
            vectorType.getNumElements() != 3)
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        llvm::SmallVector<mlir::Value, 3> results;
        for (int64_t column = 0; column < 3; ++column) {
            mlir::Value sum;
            for (int64_t row = 0; row < 3; ++row) {
                mlir::Value product = rewriter.create<mlir::arith::MulFOp>(
                    loc, rewriter.create<mlir::vector::ExtractOp>(loc, matrix, row * 3 + column),
                    rewriter.create<mlir::vector::ExtractOp>(loc, vector, row));
                sum = sum ? rewriter.create<mlir::arith::AddFOp>(loc, sum, product).getResult()
                          : product;
            }
            results.push_back(sum);
        }
        rewriter.replaceOp(op, makeVector(loc, results, rewriter));
        return mlir::success();
    }
};

// Lowers ground asset construction to its row representation
struct GroundAssetConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    GroundAssetConstructOpLowering(mlir::MLIRContext* context,
                                   const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        if (!resultType ||
            (resultType.getTypeData() != "ground_station" &&
             resultType.getTypeData() != "target"))
            return mlir::failure();

        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getResult().getType()));
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 5 || !names ||
            names.size() != op->getNumOperands())
            return rewriter.notifyMatchFailure(op, "expected a five-field ground asset row");

        mlir::Location loc = op.getLoc();
        mlir::Value row = rewriter.create<mlir::memref::AllocaOp>(loc, memrefType);
        double defaultElevation = resultType.getTypeData() == "target"
                                      ? DEFAULT_TARGET_MIN_ELEVATION_DEGREES
                                      : DEFAULT_GROUND_MIN_ELEVATION_DEGREES;
        llvm::SmallVector<mlir::Value, 5> defaults{
            f64Constant(loc, 0.0, rewriter),
            f64Constant(loc, 0.0, rewriter),
            f64Constant(loc, 0.0, rewriter),
            f64Constant(loc, defaultElevation * DEGREES_TO_RADIANS, rewriter),
            f64Constant(loc, 0.0, rewriter)
        };
        llvm::SmallVector<mlir::Operation*, 1> labels;
        // Field 4 is the label id (0 = no label until the label operand is stored).
        for (int64_t field = 0; field < static_cast<int64_t>(defaults.size()); ++field) {
            mlir::Value index = indexConstant(loc, field, rewriter);
            rewriter.create<mlir::memref::StoreOp>(
                loc, defaults[field], row, mlir::ValueRange{index});
        }

        for (unsigned index = 0; index < op->getNumOperands(); ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name)
                return rewriter.notifyMatchFailure(op, "expected named ground asset fields");
            if (name.getValue() == "label") {
                mlir::Operation* label = op->getOperand(index).getDefiningOp();
                // A non-constant label keeps id 0 (no label).
                if (!label || label->getName().getStringRef() != "vyoma.const_string")
                    continue;
                labels.push_back(label);
                mlir::Value id = assetLabelId(loc, label, rewriter);
                if (!id)
                    return rewriter.notifyMatchFailure(op, "requires the label runtime");
                rewriter.create<mlir::memref::StoreOp>(
                    loc, id, row, mlir::ValueRange{indexConstant(loc, 4, rewriter)});
                continue;
            }

            int64_t field = groundAssetFieldIndex(name.getValue());
            mlir::Value operand = op->getOperand(index);
            if (field < 0 || !operand.getType().isF64())
                return rewriter.notifyMatchFailure(op, "unsupported ground asset field");
            groundAngleCheck(op, field, operand, rewriter);
            mlir::Value fieldIndex = indexConstant(loc, field, rewriter);
            rewriter.create<mlir::memref::StoreOp>(
                loc, operand, row, mlir::ValueRange{fieldIndex});
        }

        rewriter.replaceOp(op, row);
        for (mlir::Operation* label : labels) {
            if (label->use_empty()) rewriter.eraseOp(label);
        }
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers numeric ground asset field reads to memref.load
struct GroundAssetGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    GroundAssetGetFieldOpLowering(mlir::MLIRContext* context,
                                  const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 5 ||
            !memrefType.getElementType().isF64() || !fieldAttr)
            return mlir::failure();

        if (fieldAttr.getValue() == "label")
            return lowerLabelRead(op, op.getObject(), 4, typeConverter, rewriter);

        int64_t field = groundAssetFieldIndex(fieldAttr.getValue());
        if (field < 0 || !op.getResult().getType().isF64())
            return mlir::failure();

        mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
        rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(
            op, op.getObject(), mlir::ValueRange{index});
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers numeric ground asset field writes to memref.store
struct GroundAssetSetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SetFieldOp> {
    explicit GroundAssetSetFieldOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 5 ||
            !memrefType.getElementType().isF64() || !fieldAttr ||
            !op.getValue().getType().isF64())
            return mlir::failure();

        int64_t field = groundAssetFieldIndex(fieldAttr.getValue());
        if (field < 0)
            return mlir::failure();

        groundAngleCheck(op, field, op.getValue(), rewriter);
        mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
        rewriter.create<mlir::memref::StoreOp>(
            op.getLoc(), op.getValue(), op.getObject(), mlir::ValueRange{index});
        rewriter.eraseOp(op);
        return mlir::success();
    }
};

// Lowers the default satellite construction to its row representation
struct SatelliteConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    SatelliteConstructOpLowering(mlir::MLIRContext* context,
                                 const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        if (!resultType || resultType.getTypeData() != "satellite")
            return mlir::failure();

        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getResult().getType()));
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 16 ||
            !memrefType.getElementType().isF64() || !names ||
            names.size() != op->getNumOperands())
            return rewriter.notifyMatchFailure(op, "expected a sixteen-field satellite row");

        mlir::Value orbit;
        mlir::Value label;
        mlir::Value mass;
        mlir::Value drag;
        mlir::Value sensor;
        mlir::Value attitude;
        for (unsigned index = 0; index < op->getNumOperands(); ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name)
                return rewriter.notifyMatchFailure(op, "expected named satellite fields");
            mlir::Value value = op->getOperand(index);
            if (name.getValue() == "orbit") orbit = value;
            else if (name.getValue() == "label") label = value;
            else if (name.getValue() == "mass") mass = value;
            else if (name.getValue() == "drag_coefficient") drag = value;
            else if (name.getValue() == "primary_sensor") sensor = value;
            else if (name.getValue() == "attitude") attitude = value;
            else return rewriter.notifyMatchFailure(op, "unsupported satellite field");
        }

        if (!orbit || !label || !mass || !drag || !sensor || !attitude)
            return rewriter.notifyMatchFailure(op, "expected all satellite fields");
        auto orbitType = mlir::dyn_cast<mlir::VectorType>(orbit.getType());
        mlir::Operation* labelDef = label.getDefiningOp();
        if (!orbitType || orbitType.getNumElements() != 7 ||
            !orbitType.getElementType().isF64() || !labelDef ||
            labelDef->getName().getStringRef() != "vyoma.const_string" ||
            !mass || !mass.getType().isF64() ||
            !drag.getType().isF64())
            return rewriter.notifyMatchFailure(op, "expected orbit, label, mass, drag, sensor and attitude fields");

        auto symbolName = [](mlir::Value value) -> llvm::StringRef {
            mlir::Operation* def = value.getDefiningOp();
            if (!def || def->getName().getStringRef() != "vyoma.symbol")
                return {};
            auto name = def->getAttrOfType<mlir::StringAttr>("name");
            return name ? name.getValue() : llvm::StringRef();
        };

        auto sensorMemref = mlir::dyn_cast<mlir::MemRefType>(sensor.getType());
        llvm::StringRef sensorSym = symbolName(sensor);
        if (!sensorMemref && sensorSym != "Sensor::None")
            return rewriter.notifyMatchFailure(op, "unsupported satellite sensor");

        auto attitudeVec = mlir::dyn_cast<mlir::VectorType>(attitude.getType());
        llvm::StringRef attitudeSym = symbolName(attitude);
        if (!attitudeVec && attitudeSym != "AttitudeLaw::NadirPointing" &&
            attitudeSym != "AttitudeLaw::SunPointing")
            return rewriter.notifyMatchFailure(op, "unsupported satellite attitude");

        mlir::Location loc = op.getLoc();
        mlir::Value row = rewriter.create<mlir::memref::AllocaOp>(loc, memrefType);
        for (int64_t field = 0; field < 16; ++field) {
            double initialValue = field == 7 ? DEFAULT_SATELLITE_MASS
                                 : field == 8 ? DEFAULT_SATELLITE_DRAG_COEFFICIENT
                                              : 0.0;
            mlir::Value index = indexConstant(loc, field, rewriter);
            rewriter.create<mlir::memref::StoreOp>(
                loc, f64Constant(loc, initialValue, rewriter), row,
                mlir::ValueRange{index});
        }

        for (int64_t field = 0; field < 7; ++field) {
            mlir::Value index = indexConstant(loc, field, rewriter);
            mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(
                loc, orbit, field);
            rewriter.create<mlir::memref::StoreOp>(
                loc, element, row, mlir::ValueRange{index});
        }
        mlir::Value massIndex = indexConstant(loc, 7, rewriter);
        rewriter.create<mlir::memref::StoreOp>(
            loc, mass, row, mlir::ValueRange{massIndex});
        mlir::Value dragIndex = indexConstant(loc, 8, rewriter);
        rewriter.create<mlir::memref::StoreOp>(
            loc, drag, row, mlir::ValueRange{dragIndex});
        mlir::Value labelId = assetLabelId(loc, labelDef, rewriter);
        if (!labelId)
            return rewriter.notifyMatchFailure(op, "requires the label runtime");
        rewriter.create<mlir::memref::StoreOp>(
            loc, labelId, row, mlir::ValueRange{indexConstant(loc, 15, rewriter)});

        if (attitudeVec) {
            mlir::Value kind = rewriter.create<mlir::vector::ExtractOp>(loc, attitude, 0);
            mlir::Value target = rewriter.create<mlir::vector::ExtractOp>(loc, attitude, 1);
            rewriter.create<mlir::memref::StoreOp>(
                loc, kind, row, mlir::ValueRange{indexConstant(loc, 9, rewriter)});
            rewriter.create<mlir::memref::StoreOp>(
                loc, target, row, mlir::ValueRange{indexConstant(loc, 10, rewriter)});
        } else if (attitudeSym == "AttitudeLaw::SunPointing") {
            rewriter.create<mlir::memref::StoreOp>(
                loc, f64Constant(loc, 1.0, rewriter), row,
                mlir::ValueRange{indexConstant(loc, 9, rewriter)});
        }

        if (sensorMemref && sensorMemref.getDimSize(0) == 8) {
            for (int64_t i = 0; i < 4; ++i) {
                mlir::Value val = rewriter.create<mlir::memref::LoadOp>(
                    loc, sensor, mlir::ValueRange{indexConstant(loc, i, rewriter)});
                rewriter.create<mlir::memref::StoreOp>(
                    loc, val, row, mlir::ValueRange{indexConstant(loc, 11 + i, rewriter)});
            }
        }

        mlir::Operation* sensorDef = sensor.getDefiningOp();
        mlir::Operation* attitudeDef = attitude.getDefiningOp();
        rewriter.replaceOp(op, row);
        if (sensorDef && sensorDef->use_empty()) rewriter.eraseOp(sensorDef);
        if (attitudeDef && attitudeDef->use_empty()) rewriter.eraseOp(attitudeDef);
        if (labelDef && labelDef->use_empty()) rewriter.eraseOp(labelDef);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers numeric satellite field reads to memref.load
struct SatelliteGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    SatelliteGetFieldOpLowering(mlir::MLIRContext* context,
                                const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 16 ||
            !memrefType.getElementType().isF64() || !fieldAttr)
            return mlir::failure();

        if (fieldAttr.getValue() == "orbit") {
            auto resultType = mlir::dyn_cast<mlir::VectorType>(
                typeConverter.convertType(op.getResult().getType()));
            if (!resultType || resultType.getNumElements() != 7 ||
                !resultType.getElementType().isF64())
                return mlir::failure();

            llvm::SmallVector<mlir::Value, 7> elements;
            for (int64_t field = 0; field < 7; ++field) {
                mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
                elements.push_back(rewriter.create<mlir::memref::LoadOp>(
                    op.getLoc(), op.getObject(), mlir::ValueRange{index}));
            }
            rewriter.replaceOp(op, makeVector(op.getLoc(), elements, rewriter));
            return mlir::success();
        }

        if (fieldAttr.getValue() == "attitude") {
            auto resultType = mlir::dyn_cast<mlir::VectorType>(
                typeConverter.convertType(op.getResult().getType()));
            if (!resultType || resultType.getNumElements() != 2 ||
                !resultType.getElementType().isF64())
                return mlir::failure();

            mlir::Location loc = op.getLoc();
            mlir::Value kind = rewriter.create<mlir::memref::LoadOp>(
                loc, op.getObject(), mlir::ValueRange{indexConstant(loc, 9, rewriter)});
            mlir::Value target = rewriter.create<mlir::memref::LoadOp>(
                loc, op.getObject(), mlir::ValueRange{indexConstant(loc, 10, rewriter)});
            rewriter.replaceOp(op, makeVector(loc, {kind, target}, rewriter));
            return mlir::success();
        }

        if (fieldAttr.getValue() == "primary_sensor") {
            auto resultType = mlir::dyn_cast<mlir::MemRefType>(
                typeConverter.convertType(op.getResult().getType()));
            if (!resultType || resultType.getRank() != 1 || resultType.getDimSize(0) != 8)
                return mlir::failure();

            mlir::Location loc = op.getLoc();
            mlir::Value sensor = rewriter.create<mlir::memref::AllocaOp>(loc, resultType);
            for (int64_t i = 0; i < 8; ++i) {
                mlir::Value zero = f64Constant(loc, 0.0, rewriter);
                rewriter.create<mlir::memref::StoreOp>(
                    loc, zero, sensor, mlir::ValueRange{indexConstant(loc, i, rewriter)});
            }
            for (int64_t i = 0; i < 4; ++i) {
                mlir::Value val = rewriter.create<mlir::memref::LoadOp>(
                    loc, op.getObject(), mlir::ValueRange{indexConstant(loc, 11 + i, rewriter)});
                rewriter.create<mlir::memref::StoreOp>(
                    loc, val, sensor, mlir::ValueRange{indexConstant(loc, i, rewriter)});
            }
            rewriter.replaceOp(op, sensor);
            return mlir::success();
        }

        if (fieldAttr.getValue() == "label")
            return lowerLabelRead(op, op.getObject(), 15, typeConverter, rewriter);

        int64_t field = satelliteFieldIndex(fieldAttr.getValue());
        if (field < 0 || !typeConverter.convertType(op.getResult().getType()).isF64())
            return mlir::failure();

        mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
        rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(
            op, op.getObject(), mlir::ValueRange{index});
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers numeric satellite field writes to memref.store
struct SatelliteSetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SetFieldOp> {
    SatelliteSetFieldOpLowering(mlir::MLIRContext* context,
                                const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 16 ||
            !memrefType.getElementType().isF64() || !fieldAttr)
            return mlir::failure();

        if (fieldAttr.getValue() == "orbit") {
            auto valueType = mlir::dyn_cast<mlir::VectorType>(op.getValue().getType());
            if (!valueType || valueType.getNumElements() != 7 ||
                !valueType.getElementType().isF64())
                return mlir::failure();

            for (int64_t field = 0; field < 7; ++field) {
                mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
                mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(
                    op.getLoc(), op.getValue(), field);
                rewriter.create<mlir::memref::StoreOp>(
                    op.getLoc(), element, op.getObject(), mlir::ValueRange{index});
            }
            rewriter.eraseOp(op);
            return mlir::success();
        }

        if (fieldAttr.getValue() == "attitude") {
            auto valueType = mlir::dyn_cast<mlir::VectorType>(op.getValue().getType());
            if (!valueType || valueType.getNumElements() != 2 ||
                !valueType.getElementType().isF64())
                return mlir::failure();

            mlir::Location loc = op.getLoc();
            mlir::Value kind = rewriter.create<mlir::vector::ExtractOp>(loc, op.getValue(), 0);
            mlir::Value target = rewriter.create<mlir::vector::ExtractOp>(loc, op.getValue(), 1);
            rewriter.create<mlir::memref::StoreOp>(
                loc, kind, op.getObject(), mlir::ValueRange{indexConstant(loc, 9, rewriter)});
            rewriter.create<mlir::memref::StoreOp>(
                loc, target, op.getObject(), mlir::ValueRange{indexConstant(loc, 10, rewriter)});
            rewriter.eraseOp(op);
            return mlir::success();
        }

        if (fieldAttr.getValue() == "primary_sensor") {
            auto valueType = mlir::dyn_cast<mlir::MemRefType>(op.getValue().getType());
            if (!valueType || valueType.getRank() != 1 || valueType.getDimSize(0) != 8)
                return mlir::failure();

            mlir::Location loc = op.getLoc();
            for (int64_t i = 0; i < 4; ++i) {
                mlir::Value val = rewriter.create<mlir::memref::LoadOp>(
                    loc, op.getValue(), mlir::ValueRange{indexConstant(loc, i, rewriter)});
                rewriter.create<mlir::memref::StoreOp>(
                    loc, val, op.getObject(), mlir::ValueRange{indexConstant(loc, 11 + i, rewriter)});
            }
            rewriter.eraseOp(op);
            return mlir::success();
        }

        int64_t field = satelliteFieldIndex(fieldAttr.getValue());
        if (field < 0 || !typeConverter.convertType(op.getValue().getType()).isF64())
            return mlir::failure();

        mlir::Value index = indexConstant(op.getLoc(), field, rewriter);
        rewriter.create<mlir::memref::StoreOp>(
            op.getLoc(), op.getValue(), op.getObject(), mlir::ValueRange{index});
        rewriter.eraseOp(op);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers sensor construction to its row representation
struct SensorConstructOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::ConstructOp> {
    SensorConstructOpLowering(mlir::MLIRContext* context,
                              const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ConstructOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::OpaqueType>(op.getResult().getType());
        if (!resultType || resultType.getTypeData() != "sensor")
            return mlir::failure();

        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(
            typeConverter.convertType(op.getResult().getType()));
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 8 || !names)
            return mlir::failure();

        mlir::Value fov;
        mlir::Value rangeLimit;
        mlir::Value boresight;
        for (unsigned index = 0; index < op->getNumOperands(); ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name) return mlir::failure();
            mlir::Value value = op->getOperand(index);
            if (name.getValue() == "fov") fov = value;
            else if (name.getValue() == "range_limit") rangeLimit = value;
            else if (name.getValue() == "boresight") boresight = value;
        }

        if (!fov) return mlir::failure();
        auto fovType = mlir::dyn_cast<mlir::VectorType>(fov.getType());
        if (!fovType || fovType.getNumElements() != 3)
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        if (!rangeLimit)
            rangeLimit = f64Constant(loc, 10000000.0, rewriter);

        mlir::Value row = rewriter.create<mlir::memref::AllocaOp>(loc, memrefType);
        mlir::Value present = f64Constant(loc, 1.0, rewriter);
        mlir::Value zero = f64Constant(loc, 0.0, rewriter);
        mlir::Value one = f64Constant(loc, 1.0, rewriter);

        auto store = [&](int64_t field, mlir::Value val) {
            mlir::Value idx = indexConstant(loc, field, rewriter);
            rewriter.create<mlir::memref::StoreOp>(loc, val, row, mlir::ValueRange{idx});
        };

        store(0, present);
        store(1, rangeLimit);
        store(2, rewriter.create<mlir::vector::ExtractOp>(loc, fov, 0));
        store(3, rewriter.create<mlir::vector::ExtractOp>(loc, fov, 1));
        store(4, rewriter.create<mlir::vector::ExtractOp>(loc, fov, 2));
        auto boresightType = boresight
            ? mlir::dyn_cast<mlir::VectorType>(boresight.getType())
            : mlir::VectorType();
        if (boresightType && boresightType.getNumElements() == 3) {
            store(5, rewriter.create<mlir::vector::ExtractOp>(loc, boresight, 0));
            store(6, rewriter.create<mlir::vector::ExtractOp>(loc, boresight, 1));
            store(7, rewriter.create<mlir::vector::ExtractOp>(loc, boresight, 2));
        } else {
            store(5, zero);
            store(6, zero);
            store(7, one);
        }

        rewriter.replaceOp(op, row);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers sensor field reads to memref operations
struct SensorGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    explicit SensorGetFieldOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() != 1 ||
            memrefType.getDimSize(0) != 8 || !fieldAttr)
            return mlir::failure();

        llvm::StringRef field = fieldAttr.getValue();
        mlir::Location loc = op.getLoc();
        if (field == "range_limit") {
            mlir::Value index = indexConstant(loc, 1, rewriter);
            rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(
                op, op.getObject(), mlir::ValueRange{index});
            return mlir::success();
        }

        if (field == "fov") {
            llvm::SmallVector<mlir::Value, 3> elements;
            for (int64_t idx = 2; idx <= 4; ++idx) {
                mlir::Value indexVal = indexConstant(loc, idx, rewriter);
                elements.push_back(rewriter.create<mlir::memref::LoadOp>(
                    loc, op.getObject(), mlir::ValueRange{indexVal}));
            }
            rewriter.replaceOp(op, makeVector(loc, elements, rewriter));
            return mlir::success();
        }

        if (field == "boresight") {
            llvm::SmallVector<mlir::Value, 3> elements;
            for (int64_t idx = 5; idx <= 7; ++idx) {
                mlir::Value indexVal = indexConstant(loc, idx, rewriter);
                elements.push_back(rewriter.create<mlir::memref::LoadOp>(
                    loc, op.getObject(), mlir::ValueRange{indexVal}));
            }
            rewriter.replaceOp(op, makeVector(loc, elements, rewriter));
            return mlir::success();
        }

        return mlir::failure();
    }
};

// Inline Newton solve of Kepler's equation E - e sin E = M. The starter is
// M + e sin M for e <= 0.8 and Danby's M + 0.85 e sign(sin M) above that,
// which keeps Newton convergent up to e close to 1. A step below 1e-15 rad is
// not applied, so once converged E stays fixed and solvers with different
// iteration counts (O5 modes, -O0) give bit-identical results.
static mlir::Value solveKeplerInline(mlir::Location loc, mlir::Value e, mlir::Value M,
                                     unsigned iterations, mlir::PatternRewriter& rewriter) {
    mlir::Value one = f64Constant(loc, 1.0, rewriter);
    mlir::Value tolerance = f64Constant(loc, 1e-15, rewriter);
    mlir::Value sinM = rewriter.create<mlir::math::SinOp>(loc, M);
    mlir::Value lowStart = rewriter.create<mlir::arith::AddFOp>(
        loc, M, rewriter.create<mlir::arith::MulFOp>(loc, e, sinM));
    mlir::Value sign = rewriter.create<mlir::math::CopySignOp>(loc, one, sinM);
    mlir::Value highStart = rewriter.create<mlir::arith::AddFOp>(
        loc, M, rewriter.create<mlir::arith::MulFOp>(loc,
            rewriter.create<mlir::arith::MulFOp>(loc, f64Constant(loc, 0.85, rewriter), e), sign));
    mlir::Value isHighEcc = rewriter.create<mlir::arith::CmpFOp>(
        loc, mlir::arith::CmpFPredicate::OGT, e, f64Constant(loc, 0.8, rewriter));
    mlir::Value E = rewriter.create<mlir::arith::SelectOp>(loc, isHighEcc, highStart, lowStart);
    for (unsigned iteration = 0; iteration < iterations; ++iteration) {
        mlir::Value sinE = rewriter.create<mlir::math::SinOp>(loc, E);
        mlir::Value cosE = rewriter.create<mlir::math::CosOp>(loc, E);
        mlir::Value residual = rewriter.create<mlir::arith::SubFOp>(
            loc, rewriter.create<mlir::arith::SubFOp>(
                loc, E, rewriter.create<mlir::arith::MulFOp>(loc, e, sinE)), M);
        mlir::Value slope = rewriter.create<mlir::arith::SubFOp>(
            loc, one, rewriter.create<mlir::arith::MulFOp>(loc, e, cosE));
        mlir::Value step = rewriter.create<mlir::arith::DivFOp>(loc, residual, slope);
        mlir::Value converged = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OLE,
            rewriter.create<mlir::math::AbsFOp>(loc, step), tolerance);
        E = rewriter.create<mlir::arith::SelectOp>(
            loc, converged, E, rewriter.create<mlir::arith::SubFOp>(loc, E, step));
    }
    return E;
}

// Lowers orbit field reads to vector operations
struct OrbitGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    explicit OrbitGetFieldOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto vecType = mlir::dyn_cast<mlir::VectorType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!vecType || vecType.getNumElements() != 7 || !vecType.getElementType().isF64() || !fieldAttr)
            return mlir::failure();

        llvm::StringRef field = fieldAttr.getValue();
        int64_t index = -1;
        if (field == "a") index = 0;
        else if (field == "e") index = 1;
        else if (field == "i") index = 2;
        else if (field == "raan") index = 3;
        else if (field == "argp") index = 4;
        else if (field == "epoch" || field == "t0") index = 6;

        mlir::Location loc = op.getLoc();
        if (index >= 0) {
            mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(loc, op.getObject(), index);
            rewriter.replaceOp(op, element);
            return mlir::success();
        }

        if (field == "nu") {
            mlir::Value e = rewriter.create<mlir::vector::ExtractOp>(loc, op.getObject(), 1);
            mlir::Value M = rewriter.create<mlir::vector::ExtractOp>(loc, op.getObject(), 5);
            mlir::Value E = solveKeplerInline(loc, e, M, 15, rewriter);
            mlir::Value sinE = rewriter.create<mlir::math::SinOp>(loc, E);
            mlir::Value cosE = rewriter.create<mlir::math::CosOp>(loc, E);
            mlir::Value e2 = rewriter.create<mlir::arith::MulFOp>(loc, e, e);
            mlir::Value one = f64Constant(loc, 1.0, rewriter);
            mlir::Value oneMinusE2 = rewriter.create<mlir::arith::SubFOp>(loc, one, e2);
            mlir::Value sqrt1MinusE2 = rewriter.create<mlir::math::SqrtOp>(loc, oneMinusE2);
            mlir::Value sinNuNum = rewriter.create<mlir::arith::MulFOp>(loc, sqrt1MinusE2, sinE);
            mlir::Value cosNuNum = rewriter.create<mlir::arith::SubFOp>(loc, cosE, e);
            mlir::Value nu = rewriter.create<mlir::math::Atan2Op>(loc, sinNuNum, cosNuNum);
            rewriter.replaceOp(op, nu);
            return mlir::success();
        }

                if (field == "pos" || field == "vel") {
            // ECI state at the orbit's own epoch (mean anomaly in slot 5)
            auto get = [&](int64_t index) {
                return rewriter.create<mlir::vector::ExtractOp>(loc, op.getObject(), index).getResult();
            };
            auto mul = [&](mlir::Value x, mlir::Value y) {
                return rewriter.create<mlir::arith::MulFOp>(loc, x, y).getResult();
            };
            auto sub = [&](mlir::Value x, mlir::Value y) {
                return rewriter.create<mlir::arith::SubFOp>(loc, x, y).getResult();
            };
            auto add = [&](mlir::Value x, mlir::Value y) {
                return rewriter.create<mlir::arith::AddFOp>(loc, x, y).getResult();
            };
            auto sin = [&](mlir::Value x) { return rewriter.create<mlir::math::SinOp>(loc, x).getResult(); };
            auto cos = [&](mlir::Value x) { return rewriter.create<mlir::math::CosOp>(loc, x).getResult(); };
            mlir::Value a = get(0), e = get(1), M = get(5);
            mlir::Value one = f64Constant(loc, 1.0, rewriter);
            mlir::Value E = solveKeplerInline(loc, e, M, 15, rewriter);
            mlir::Value sinE = sin(E), cosE = cos(E);
            mlir::Value root = rewriter.create<mlir::math::SqrtOp>(loc, sub(one, mul(e, e)));
            mlir::Value xp, yp;
            if (field == "pos") {
                xp = mul(a, sub(cosE, e));
                yp = mul(a, mul(root, sinE));
            } else {
                // speed factor n * a / (1 - e cos E), with n = sqrt(mu / a^3)
                mlir::Value n = rewriter.create<mlir::math::SqrtOp>(loc,
                    rewriter.create<mlir::arith::DivFOp>(loc,
                        f64Constant(loc, MU_EARTH, rewriter), mul(a, mul(a, a))));
                mlir::Value k = rewriter.create<mlir::arith::DivFOp>(loc,
                    mul(n, a), sub(one, mul(e, cosE)));
                xp = rewriter.create<mlir::arith::NegFOp>(loc, mul(k, sinE));
                yp = mul(k, mul(root, cosE));
            }
            mlir::Value ci = cos(get(2)), si = sin(get(2));
            mlir::Value cr = cos(get(3)), sr = sin(get(3));
            mlir::Value cw = cos(get(4)), sw = sin(get(4));
            llvm::SmallVector<mlir::Value, 3> p{
                sub(mul(cr, cw), mul(sr, mul(sw, ci))),
                add(mul(sr, cw), mul(cr, mul(sw, ci))),
                mul(sw, si)};
            llvm::SmallVector<mlir::Value, 3> q{
                sub(rewriter.create<mlir::arith::NegFOp>(loc, mul(cr, sw)), mul(sr, mul(cw, ci))),
                add(rewriter.create<mlir::arith::NegFOp>(loc, mul(sr, sw)), mul(cr, mul(cw, ci))),
                mul(cw, si)};
            llvm::SmallVector<mlir::Value, 3> state;
            for (unsigned axis = 0; axis < 3; ++axis)
                state.push_back(add(mul(xp, p[axis]), mul(yp, q[axis])));
            rewriter.replaceOp(op, makeVector(loc, state, rewriter));
            return mlir::success();
        }

        return mlir::failure();
    }
};

// Lowers collection size reads to memref.dim
struct CollectionSizeGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    explicit CollectionSizeGetFieldOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto memrefType = mlir::dyn_cast<mlir::MemRefType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!memrefType || memrefType.getRank() < 1 || !fieldAttr || fieldAttr.getValue() != "size")
            return mlir::failure();

        mlir::Location loc = op.getLoc();
        mlir::Value zero = indexConstant(loc, 0, rewriter);
        mlir::Value dim = rewriter.create<mlir::memref::DimOp>(
            loc, op.getObject(), zero);
        mlir::Value size = rewriter.create<mlir::arith::IndexCastOp>(
            loc, rewriter.getI64Type(), dim);
        rewriter.replaceOp(op, size);
        return mlir::success();
    }
};

// Lowers field-of-view angle reads to vector.extract
struct FovGetFieldOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::GetFieldOp> {
    explicit FovGetFieldOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::GetFieldOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto vecType = mlir::dyn_cast<mlir::VectorType>(op.getObject().getType());
        auto fieldAttr = op->getAttrOfType<mlir::StringAttr>("field");
        if (!vecType || vecType.getNumElements() != 3 || !vecType.getElementType().isF64() || !fieldAttr)
            return mlir::failure();

        llvm::StringRef field = fieldAttr.getValue();
        int64_t index = -1;
        if (field == "half_angle" || field == "azimuth") index = 1;
        else if (field == "elevation") index = 2;
        // SpatialVector components share the vector<3xf64> layout
        else if (field == "x") index = 0;
        else if (field == "y") index = 1;
        else if (field == "z") index = 2;

        if (index < 0) return mlir::failure();

        mlir::Value element = rewriter.create<mlir::vector::ExtractOp>(
            op.getLoc(), op.getObject(), index);
        rewriter.replaceOp(op, element);
        return mlir::success();
    }
};

// Lowers Keplerian calls to the canonical orbit vector
struct KeplerianCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    KeplerianCallOpLowering(mlir::MLIRContext* context,
                            const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!callee || callee.getValue() != "Keplerian" ||
            op->getNumOperands() != 6 || op->getNumResults() != 1 ||
            !names || names.size() != 6)
            return mlir::failure();

        auto orbitType = mlir::dyn_cast<mlir::OpaqueType>(op->getResult(0).getType());
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op->getResult(0).getType()));
        if (!orbitType || orbitType.getTypeData() != "orbit" ||
            !resultType || resultType.getNumElements() != 7)
            return rewriter.notifyMatchFailure(op, "expected the canonical seven-field orbit type");

        llvm::StringRef fields[] = {"a", "e", "i", "raan", "argp", "nu"};
        llvm::SmallVector<mlir::Value, 6> orbitArgs(6);
        bool hasNamedArgs = false;
        bool hasPositionalArgs = false;
        for (unsigned index = 0; index < 6; ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name || !op->getOperand(index).getType().isF64())
                return rewriter.notifyMatchFailure(op, "expected six f64 Keplerian arguments");

            if (name.getValue().empty()) {
                hasPositionalArgs = true;
                orbitArgs[index] = op->getOperand(index);
                continue;
            }

            hasNamedArgs = true;
            unsigned fieldIndex = 0;
            while (fieldIndex < 6 && fields[fieldIndex] != name.getValue())
                ++fieldIndex;
            if (fieldIndex == 6 || hasPositionalArgs)
                return rewriter.notifyMatchFailure(op, "expected named or positional Keplerian arguments");
            if (orbitArgs[fieldIndex])
                return rewriter.notifyMatchFailure(op, "duplicate Keplerian argument");
            orbitArgs[fieldIndex] = op->getOperand(index);
        }

        if (hasNamedArgs && hasPositionalArgs)
            return rewriter.notifyMatchFailure(op, "expected named or positional Keplerian arguments");
        for (mlir::Value value : orbitArgs) {
            if (!value)
                return rewriter.notifyMatchFailure(op, "missing Keplerian argument");
        }

        mlir::Location loc = op.getLoc();
        // A run-time eccentricity outside [0, 1) (or NaN) stops the program;
        // constant values were already checked by sema.
        if (!orbitArgs[1].getDefiningOp<mlir::arith::ConstantOp>()) {
            if (auto fail = op->getParentOfType<mlir::ModuleOp>()
                                .lookupSymbol<mlir::func::FuncOp>("vy_eccentricity_fail")) {
                mlir::Value below = rewriter.create<mlir::arith::CmpFOp>(
                    loc, mlir::arith::CmpFPredicate::ULT, orbitArgs[1], f64Constant(loc, 0.0, rewriter));
                mlir::Value above = rewriter.create<mlir::arith::CmpFOp>(
                    loc, mlir::arith::CmpFPredicate::UGE, orbitArgs[1], f64Constant(loc, 1.0, rewriter));
                mlir::Value bad = rewriter.create<mlir::arith::OrIOp>(loc, below, above);
                auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, bad, /*withElse=*/false);
                mlir::OpBuilder::InsertionGuard guard(rewriter);
                rewriter.setInsertionPointToStart(ifOp.thenBlock());
                int32_t line = 0, column = 0;
                if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
                    line = static_cast<int32_t>(fileLoc.getLine());
                    column = static_cast<int32_t>(fileLoc.getColumn());
                }
                rewriter.create<mlir::func::CallOp>(loc, fail, mlir::ValueRange{
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32),
                    rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32)});
            }
        }
        mlir::Value eccentricitySquared = rewriter.create<mlir::arith::MulFOp>(
            loc, orbitArgs[1], orbitArgs[1]);
        mlir::Value oneMinusEccentricitySquared = rewriter.create<mlir::arith::SubFOp>(
            loc, f64Constant(loc, 1.0, rewriter), eccentricitySquared);
        mlir::Value sqrtOneMinusEccentricitySquared = rewriter.create<mlir::math::SqrtOp>(
            loc, oneMinusEccentricitySquared);
        mlir::Value sinNu = rewriter.create<mlir::math::SinOp>(loc, orbitArgs[5]);
        mlir::Value cosNu = rewriter.create<mlir::math::CosOp>(loc, orbitArgs[5]);
        mlir::Value eccentricAnomalyNumerator = rewriter.create<mlir::arith::MulFOp>(
            loc, sqrtOneMinusEccentricitySquared, sinNu);
        mlir::Value eccentricAnomalyDenominator = rewriter.create<mlir::arith::AddFOp>(
            loc, orbitArgs[1], cosNu);
        mlir::Value eccentricAnomaly = rewriter.create<mlir::math::Atan2Op>(
            loc, eccentricAnomalyNumerator, eccentricAnomalyDenominator);
        mlir::Value eSinE = rewriter.create<mlir::arith::MulFOp>(
            loc, orbitArgs[1], rewriter.create<mlir::math::SinOp>(loc, eccentricAnomaly));
        mlir::Value meanAnomaly = rewriter.create<mlir::arith::SubFOp>(
            loc, eccentricAnomaly, eSinE);
        mlir::Value epoch = f64Constant(loc, 0.0, rewriter);
        mlir::Value orbit = makeVector(
            loc, {orbitArgs[0], orbitArgs[1], orbitArgs[2], orbitArgs[3],
                  orbitArgs[4], meanAnomaly, epoch}, rewriter);
        rewriter.replaceOp(op, orbit);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers CartesianState to the canonical seven-field orbit vector
struct CartesianStateCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    CartesianStateCallOpLowering(mlir::MLIRContext* context,
                                 const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!callee || callee.getValue() != "CartesianState")
            return mlir::failure();
        if (op->getNumOperands() != 2 || op->getNumResults() != 1 ||
            !names || names.size() != 2)
            return rewriter.notifyMatchFailure(op, "expected pos and vel arguments");

        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult(0).getType()));
        if (!resultType || resultType.getNumElements() != 7 ||
            !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected the canonical seven-field orbit type");

        mlir::Value position;
        mlir::Value velocity;
        for (unsigned index = 0; index < names.size(); ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            if (!name) return mlir::failure();
            if (name.getValue() == "pos") position = op->getOperand(index);
            else if (name.getValue() == "vel") velocity = op->getOperand(index);
            else return rewriter.notifyMatchFailure(op, "unexpected CartesianState argument name");
        }

        auto isVector3 = [](mlir::Value value) {
            auto type = mlir::dyn_cast<mlir::VectorType>(value.getType());
            return type && type.getNumElements() == 3 &&
                   type.getElementType().isF64();
        };
        if (!position || !velocity || !isVector3(position) || !isVector3(velocity))
            return rewriter.notifyMatchFailure(op, "expected three-element f64 position and velocity vectors");

        mlir::Location loc = op.getLoc();
        auto component = [&](mlir::Value vector, int64_t index) {
            return rewriter.create<mlir::vector::ExtractOp>(loc, vector, index).getResult();
        };
        llvm::SmallVector<mlir::Value, 3> r{
            component(position, 0), component(position, 1), component(position, 2)};
        llvm::SmallVector<mlir::Value, 3> v{
            component(velocity, 0), component(velocity, 1), component(velocity, 2)};
        auto check = op->getParentOfType<mlir::ModuleOp>()
                         .lookupSymbol<mlir::func::FuncOp>("vy_cartesian_state_check");
        if (!check) return mlir::failure();
        rewriter.create<mlir::func::CallOp>(
            // The runtime stops on non-finite, radial or unbound (non-elliptic) states.
            loc, check, mlir::ValueRange{r[0], r[1], r[2], v[0], v[1], v[2]});
        auto add = [&](mlir::Value lhs, mlir::Value rhs) {
            return rewriter.create<mlir::arith::AddFOp>(loc, lhs, rhs).getResult();
        };
        auto sub = [&](mlir::Value lhs, mlir::Value rhs) {
            return rewriter.create<mlir::arith::SubFOp>(loc, lhs, rhs).getResult();
        };
        auto mul = [&](mlir::Value lhs, mlir::Value rhs) {
            return rewriter.create<mlir::arith::MulFOp>(loc, lhs, rhs).getResult();
        };
        auto div = [&](mlir::Value lhs, mlir::Value rhs) {
            return rewriter.create<mlir::arith::DivFOp>(loc, lhs, rhs).getResult();
        };
        auto dot = [&](llvm::ArrayRef<mlir::Value> lhs,
                       llvm::ArrayRef<mlir::Value> rhs) {
            return add(add(mul(lhs[0], rhs[0]), mul(lhs[1], rhs[1])),
                       mul(lhs[2], rhs[2]));
        };
        auto cross = [&](llvm::ArrayRef<mlir::Value> lhs,
                         llvm::ArrayRef<mlir::Value> rhs) {
            return llvm::SmallVector<mlir::Value, 3>{
                sub(mul(lhs[1], rhs[2]), mul(lhs[2], rhs[1])),
                sub(mul(lhs[2], rhs[0]), mul(lhs[0], rhs[2])),
                sub(mul(lhs[0], rhs[1]), mul(lhs[1], rhs[0]))};
        };
        auto norm = [&](llvm::ArrayRef<mlir::Value> values) {
            return rewriter.create<mlir::math::SqrtOp>(
                loc, dot(values, values)).getResult();
        };
        auto normalizeAngle = [&](mlir::Value angle) {
            mlir::Value twoPi = f64Constant(loc, 2.0 * PI, rewriter);
            angle = rewriter.create<mlir::arith::RemFOp>(loc, angle, twoPi);
            mlir::Value negative = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OLT, angle,
                f64Constant(loc, 0.0, rewriter));
            return rewriter.create<mlir::arith::SelectOp>(
                loc, negative, add(angle, twoPi), angle).getResult();
        };
        auto select = [&](mlir::Value condition, mlir::Value yes, mlir::Value no) {
            return rewriter.create<mlir::arith::SelectOp>(
                loc, condition, yes, no).getResult();
        };
        auto greaterThanEpsilon = [&](mlir::Value value) {
            return rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OGT, value,
                f64Constant(loc, ORBIT_SINGULAR_EPSILON, rewriter)).getResult();
        };

        // State vector to classical elements. h = r x v is the angular momentum
        // and node = z x h points to the ascending node.
        mlir::Value radius = norm(r);
        llvm::SmallVector<mlir::Value, 3> h = cross(r, v);
        mlir::Value angularMomentum = norm(h);
        llvm::SmallVector<mlir::Value, 3> node{
            rewriter.create<mlir::arith::NegFOp>(loc, h[1]), h[0],
            f64Constant(loc, 0.0, rewriter)};
        mlir::Value nodeMagnitude = norm(node);

        // Eccentricity vector e = (v x h) / mu - r / |r|.
        llvm::SmallVector<mlir::Value, 3> velocityCrossMomentum = cross(v, h);
        llvm::SmallVector<mlir::Value, 3> eccentricityVector;
        for (unsigned axis = 0; axis < 3; ++axis) {
            eccentricityVector.push_back(sub(
                div(velocityCrossMomentum[axis], f64Constant(loc, MU_EARTH, rewriter)),
                div(r[axis], radius)));
        }
        mlir::Value eccentricity = norm(eccentricityVector);
        mlir::Value eccentric = greaterThanEpsilon(eccentricity);
        mlir::Value nonEquatorial = greaterThanEpsilon(
            div(nodeMagnitude, angularMomentum));

        // Inclination; clamp the cosine to [-1, 1] against rounding.
        mlir::Value inclinationCosine = div(h[2], angularMomentum);
        mlir::Value aboveUnit = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OGT, inclinationCosine,
            f64Constant(loc, 1.0, rewriter));
        mlir::Value belowUnit = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OLT, inclinationCosine,
            f64Constant(loc, -1.0, rewriter));
        inclinationCosine = select(aboveUnit, f64Constant(loc, 1.0, rewriter), inclinationCosine);
        inclinationCosine = select(belowUnit, f64Constant(loc, -1.0, rewriter), inclinationCosine);
        mlir::Value inclination = rewriter.create<mlir::math::AcosOp>(
            loc, inclinationCosine);

        mlir::Value raanRaw = rewriter.create<mlir::math::Atan2Op>(
            loc, node[1], node[0]);
        mlir::Value raan = normalizeAngle(select(
            nonEquatorial, raanRaw, f64Constant(loc, 0.0, rewriter)));

        // Argument of perigee: angle from node to e. Equatorial orbits measure from
        // the x axis; circular orbits use 0.
        llvm::SmallVector<mlir::Value, 3> nodeCrossEccentricity =
            cross(node, eccentricityVector);
        mlir::Value argpY = div(dot(nodeCrossEccentricity, h), angularMomentum);
        mlir::Value argpX = dot(node, eccentricityVector);
        mlir::Value argpGeneral = rewriter.create<mlir::math::Atan2Op>(
            loc, argpY, argpX);
        mlir::Value retrograde = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OLT, h[2],
            f64Constant(loc, 0.0, rewriter));
        mlir::Value signedEccentricityY = select(
            retrograde,
            rewriter.create<mlir::arith::NegFOp>(loc, eccentricityVector[1]),
            eccentricityVector[1]);
        mlir::Value argpEquatorial = rewriter.create<mlir::math::Atan2Op>(
            loc, signedEccentricityY, eccentricityVector[0]);
        mlir::Value argp = normalizeAngle(select(
            eccentric,
            select(nonEquatorial, argpGeneral, argpEquatorial),
            f64Constant(loc, 0.0, rewriter)));

        // True anomaly: from e to r; circular orbits use the argument of latitude
        // (or the true longitude when also equatorial).
        llvm::SmallVector<mlir::Value, 3> eccentricityCrossPosition =
            cross(eccentricityVector, r);
        mlir::Value anomalyY = div(dot(eccentricityCrossPosition, h), angularMomentum);
        mlir::Value anomalyX = dot(eccentricityVector, r);
        mlir::Value anomalyGeneral = rewriter.create<mlir::math::Atan2Op>(
            loc, anomalyY, anomalyX);
        llvm::SmallVector<mlir::Value, 3> nodeCrossPosition = cross(node, r);
        mlir::Value argumentLatitudeY = div(dot(nodeCrossPosition, h), angularMomentum);
        mlir::Value argumentLatitudeX = dot(node, r);
        mlir::Value argumentLatitude = rewriter.create<mlir::math::Atan2Op>(
            loc, argumentLatitudeY, argumentLatitudeX);
        mlir::Value signedPositionY = select(
            retrograde, rewriter.create<mlir::arith::NegFOp>(loc, r[1]), r[1]);
        mlir::Value trueLongitude = rewriter.create<mlir::math::Atan2Op>(
            loc, signedPositionY, r[0]);
        mlir::Value trueAnomaly = select(
            eccentric, anomalyGeneral,
            select(nonEquatorial, argumentLatitude, trueLongitude));
        trueAnomaly = normalizeAngle(trueAnomaly);

        mlir::Value one = f64Constant(loc, 1.0, rewriter);
        // True anomaly to eccentric anomaly to mean anomaly (Kepler equation).
        mlir::Value eccentricitySquared = mul(eccentricity, eccentricity);
        mlir::Value sqrtOneMinusEccentricitySquared = rewriter.create<mlir::math::SqrtOp>(
            loc, sub(one, eccentricitySquared));
        mlir::Value eccentricAnomaly = rewriter.create<mlir::math::Atan2Op>(
            loc,
            mul(sqrtOneMinusEccentricitySquared,
                rewriter.create<mlir::math::SinOp>(loc, trueAnomaly)),
            add(eccentricity,
                rewriter.create<mlir::math::CosOp>(loc, trueAnomaly)));
        mlir::Value meanAnomaly = normalizeAngle(sub(
            eccentricAnomaly,
            mul(eccentricity,
                rewriter.create<mlir::math::SinOp>(loc, eccentricAnomaly))));

        // Vis-viva: 1/a = 2/|r| - |v|^2/mu. The orbit epoch is 0.
        mlir::Value speedSquared = dot(v, v);
        mlir::Value semiMajorAxisDenominator = sub(
            div(f64Constant(loc, 2.0, rewriter), radius),
            div(speedSquared, f64Constant(loc, MU_EARTH, rewriter)));
        mlir::Value semiMajorAxis = div(one, semiMajorAxisDenominator);
        mlir::Value epoch = f64Constant(loc, 0.0, rewriter);

        llvm::SmallVector<mlir::Value, 7> orbit{
            semiMajorAxis, eccentricity, inclination, raan, argp, meanAnomaly, epoch};
        rewriter.replaceOp(op, makeVector(loc, orbit, rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers field-of-view constructors to their three-field vector representation
struct FovCallOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::CallOp> {
    FovCallOpLowering(mlir::MLIRContext* context,
                      const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::CallOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto callee = op->getAttrOfType<mlir::StringAttr>("callee");
        auto names = op->getAttrOfType<mlir::ArrayAttr>("arg_names");
        if (!callee || (callee.getValue() != "FOV::Circular" &&
                        callee.getValue() != "FOV::Rectangular"))
            return mlir::failure();

        bool circular = callee.getValue() == "FOV::Circular";
        unsigned expectedCount = circular ? 1 : 2;
        if (op->getNumOperands() != expectedCount || op->getNumResults() != 1 ||
            !names || names.size() != expectedCount)
            return rewriter.notifyMatchFailure(op, "unexpected field-of-view constructor arguments");

        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult(0).getType()));
        if (!resultType || resultType.getNumElements() != 3 ||
            !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a three-field field-of-view vector");

        mlir::Value first;
        mlir::Value second;
        for (unsigned index = 0; index < expectedCount; ++index) {
            auto name = mlir::dyn_cast<mlir::StringAttr>(names[index]);
            mlir::Value value = op->getOperand(index);
            if (!name || !value.getType().isF64())
                return rewriter.notifyMatchFailure(op, "expected named angle arguments");

            if (circular && name.getValue() == "half_angle") {
                first = value;
            } else if (!circular && name.getValue() == "azimuth") {
                first = value;
            } else if (!circular && name.getValue() == "elevation") {
                second = value;
            } else {
                return rewriter.notifyMatchFailure(op, "unexpected field-of-view argument name");
            }
        }
        if (!first || (!circular && !second))
            return rewriter.notifyMatchFailure(op, "missing field-of-view angle argument");

        mlir::Location loc = op.getLoc();
        mlir::Value kind = f64Constant(loc, circular ? 0.0 : 1.0, rewriter);
        mlir::Value zero = f64Constant(loc, 0.0, rewriter);
        llvm::SmallVector<mlir::Value, 3> fields{
            kind, first, circular ? zero : second};
        rewriter.replaceOpWithNewOp<mlir::vector::FromElementsOp>(
            op, resultType, fields);
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.orbit_prep to invariant propagation values
struct OrbitPrepOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::OrbitPrepOp> {
    OrbitPrepOpLowering(mlir::MLIRContext* context,
                        const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::OrbitPrepOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto satelliteType = mlir::dyn_cast<mlir::MemRefType>(op.getSatellite().getType());
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getPrep().getType()));
        if (!satelliteType || satelliteType.getRank() != 1 ||
            satelliteType.getDimSize(0) != 16 ||
            !satelliteType.getElementType().isF64() || !resultType ||
            resultType.getNumElements() != 13 || !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a satellite row and thirteen-field preparation vector");

        mlir::Location loc = op.getLoc();
        llvm::SmallVector<mlir::Value, 7> orbit;
        for (int64_t field = 0; field < 7; ++field) {
            mlir::Value index = indexConstant(loc, field, rewriter);
            orbit.push_back(rewriter.create<mlir::memref::LoadOp>(
                loc, op.getSatellite(), mlir::ValueRange{index}));
        }

        mlir::Value aSquared = rewriter.create<mlir::arith::MulFOp>(loc, orbit[0], orbit[0]);
        mlir::Value aCubed = rewriter.create<mlir::arith::MulFOp>(loc, aSquared, orbit[0]);
        mlir::Value meanMotion = rewriter.create<mlir::math::SqrtOp>(
            loc, rewriter.create<mlir::arith::DivFOp>(
                loc, f64Constant(loc, MU_EARTH, rewriter), aCubed));
        mlir::Value eccentricitySquared = rewriter.create<mlir::arith::MulFOp>(
            loc, orbit[1], orbit[1]);
        mlir::Value sqrtOneMinusEccentricitySquared = rewriter.create<mlir::math::SqrtOp>(
            loc, rewriter.create<mlir::arith::SubFOp>(
                loc, f64Constant(loc, 1.0, rewriter), eccentricitySquared));

        llvm::SmallVector<mlir::Value, 13> values{
            orbit[0], orbit[1], meanMotion, sqrtOneMinusEccentricitySquared};
        for (unsigned field = 2; field < 5; ++field) {
            values.push_back(rewriter.create<mlir::math::CosOp>(loc, orbit[field]));
            values.push_back(rewriter.create<mlir::math::SinOp>(loc, orbit[field]));
        }
        values.push_back(orbit[5]);
        values.push_back(orbit[6]);

        mlir::Value eccentricityClass;
        if (auto attr = op->getAttrOfType<mlir::IntegerAttr>("ecc_class")) {
            eccentricityClass = f64Constant(loc, static_cast<double>(attr.getInt()), rewriter);
        } else {
            mlir::Value classOne = f64Constant(loc, 1.0, rewriter);
            mlir::Value classTwo = f64Constant(loc, 2.0, rewriter);
            mlir::Value classThree = f64Constant(loc, 3.0, rewriter);
            mlir::Value isLow = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OGE, orbit[1], f64Constant(loc, 1.0e-4, rewriter));
            mlir::Value isModerate = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OGE, orbit[1], f64Constant(loc, 0.1, rewriter));
            mlir::Value isHigh = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OGE, orbit[1], f64Constant(loc, 0.7, rewriter));
            eccentricityClass = rewriter.create<mlir::arith::SelectOp>(
                loc, isLow, classOne, f64Constant(loc, 0.0, rewriter));
            eccentricityClass = rewriter.create<mlir::arith::SelectOp>(
                loc, isModerate, classTwo, eccentricityClass);
            eccentricityClass = rewriter.create<mlir::arith::SelectOp>(
                loc, isHigh, classThree, eccentricityClass);
        }
        values.push_back(eccentricityClass);

        rewriter.replaceOp(op, makeVector(loc, values, rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.orbit_eval to inline Kepler propagation
struct OrbitEvalOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::OrbitEvalOp> {
    OrbitEvalOpLowering(mlir::MLIRContext* context,
                        const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::OrbitEvalOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto prepType = mlir::dyn_cast<mlir::VectorType>(op.getPrep().getType());
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getPosition().getType()));
        if (!prepType || prepType.getNumElements() != 13 ||
            !prepType.getElementType().isF64() || !op.getEpoch().getType().isF64() ||
            !resultType || resultType.getNumElements() != 3 ||
            !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a thirteen-field preparation vector and epoch");

        unsigned iterations = 15;
        if (auto mode = op->getAttrOfType<mlir::StringAttr>("solver_mode")) {
            llvm::StringRef name = mode.getValue();
            if (name == "unrolled_fixed8") iterations = 8;
            else if (name == "circular") iterations = 0;
            else if (name == "low_e") iterations = 3;
            else if (name == "moderate_e") iterations = 6;
            else if (name == "high_e") iterations = 15;
            else return rewriter.notifyMatchFailure(op, "unsupported Kepler solver mode");
        } else if (mlir::Operation* prepOp = op.getPrep().getDefiningOp()) {
            if (auto attr = prepOp->getAttrOfType<mlir::IntegerAttr>("ecc_class")) {
                switch (attr.getInt()) {
                    case 0: iterations = 0; break;
                    case 1: iterations = 3; break;
                    case 2: iterations = 6; break;
                    case 3: iterations = 15; break;
                    default:
                        return rewriter.notifyMatchFailure(op, "unsupported eccentricity class");
                }
            }
        }

        auto extract = [&](int64_t index) {
            return rewriter.create<mlir::vector::ExtractOp>(
                op.getLoc(), op.getPrep(), index).getResult();
        };
        mlir::Location loc = op.getLoc();
        mlir::Value a = extract(0);
        mlir::Value e = extract(1);
        mlir::Value meanMotion = extract(2);
        mlir::Value sqrtOneMinusE2 = extract(3);
        mlir::Value cosI = extract(4);
        mlir::Value sinI = extract(5);
        mlir::Value cosRaan = extract(6);
        mlir::Value sinRaan = extract(7);
        mlir::Value cosArgp = extract(8);
        mlir::Value sinArgp = extract(9);
        mlir::Value meanAnomaly0 = extract(10);
        mlir::Value epoch0 = extract(11);
        mlir::Value deltaTime = rewriter.create<mlir::arith::SubFOp>(
            loc, op.getEpoch(), epoch0);
        mlir::Value meanAnomaly = rewriter.create<mlir::arith::AddFOp>(
            loc, meanAnomaly0,
            rewriter.create<mlir::arith::MulFOp>(loc, meanMotion, deltaTime));
        mlir::Value twoPi = f64Constant(loc, 2.0 * PI, rewriter);
        meanAnomaly = rewriter.create<mlir::arith::RemFOp>(loc, meanAnomaly, twoPi);
        mlir::Value isNegative = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OLT, meanAnomaly,
            f64Constant(loc, 0.0, rewriter));
        meanAnomaly = rewriter.create<mlir::arith::SelectOp>(
            loc, isNegative,
            rewriter.create<mlir::arith::AddFOp>(loc, meanAnomaly, twoPi), meanAnomaly);
        mlir::Value eccentricAnomaly = solveKeplerInline(loc, e, meanAnomaly, iterations, rewriter);

        mlir::Value cosE = rewriter.create<mlir::math::CosOp>(loc, eccentricAnomaly);
        mlir::Value sinE = rewriter.create<mlir::math::SinOp>(loc, eccentricAnomaly);
        mlir::Value xPerifocal = rewriter.create<mlir::arith::MulFOp>(
            loc, a, rewriter.create<mlir::arith::SubFOp>(loc, cosE, e));
        mlir::Value yPerifocal = rewriter.create<mlir::arith::MulFOp>(
            loc, a, rewriter.create<mlir::arith::MulFOp>(loc, sqrtOneMinusE2, sinE));
        mlir::Value pX = rewriter.create<mlir::arith::SubFOp>(
            loc, rewriter.create<mlir::arith::MulFOp>(loc, cosRaan, cosArgp),
            rewriter.create<mlir::arith::MulFOp>(loc, sinRaan,
                rewriter.create<mlir::arith::MulFOp>(loc, sinArgp, cosI)));
        mlir::Value pY = rewriter.create<mlir::arith::AddFOp>(
            loc, rewriter.create<mlir::arith::MulFOp>(loc, sinRaan, cosArgp),
            rewriter.create<mlir::arith::MulFOp>(loc, cosRaan,
                rewriter.create<mlir::arith::MulFOp>(loc, sinArgp, cosI)));
        mlir::Value pZ = rewriter.create<mlir::arith::MulFOp>(loc, sinArgp, sinI);
        mlir::Value qX = rewriter.create<mlir::arith::SubFOp>(
            loc, rewriter.create<mlir::arith::NegFOp>(
                loc, rewriter.create<mlir::arith::MulFOp>(loc, cosRaan, sinArgp)),
            rewriter.create<mlir::arith::MulFOp>(loc, sinRaan,
                rewriter.create<mlir::arith::MulFOp>(loc, cosArgp, cosI)));
        mlir::Value qY = rewriter.create<mlir::arith::AddFOp>(
            loc, rewriter.create<mlir::arith::NegFOp>(
                loc, rewriter.create<mlir::arith::MulFOp>(loc, sinRaan, sinArgp)),
            rewriter.create<mlir::arith::MulFOp>(loc, cosRaan,
                rewriter.create<mlir::arith::MulFOp>(loc, cosArgp, cosI)));
        mlir::Value qZ = rewriter.create<mlir::arith::MulFOp>(loc, cosArgp, sinI);
        llvm::SmallVector<mlir::Value, 3> position;
        llvm::SmallVector<mlir::Value, 3> p{pX, pY, pZ};
        llvm::SmallVector<mlir::Value, 3> q{qX, qY, qZ};
        for (unsigned axis = 0; axis < 3; ++axis) {
            mlir::Value pTerm = rewriter.create<mlir::arith::MulFOp>(
                loc, xPerifocal, p[axis]);
            mlir::Value qTerm = rewriter.create<mlir::arith::MulFOp>(
                loc, yPerifocal, q[axis]);
            position.push_back(rewriter.create<mlir::arith::AddFOp>(loc, pTerm, qTerm));
        }
        rewriter.replaceOp(op, makeVector(loc, position, rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.sat_position through orbit preparation and evaluation
struct SatPositionOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SatPositionOp> {
    explicit SatPositionOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SatPositionOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        llvm::SmallVector<mlir::NamedAttribute, 2> prepAttrs;
        llvm::SmallVector<mlir::NamedAttribute, 2> evalAttrs;
        for (mlir::NamedAttribute attr : op->getAttrs()) {
            llvm::StringRef name = attr.getName().strref();
            if (name == "ecc_class") prepAttrs.push_back(attr);
            if (name == "solver_mode") evalAttrs.push_back(attr);
        }

        mlir::Type prepType = mlir::OpaqueType::get(
            rewriter.getStringAttr("vyoma"), "orbit_prep");
        mlir::OperationState prepState(op.getLoc(), "vyoma.orbit_prep");
        prepState.addOperands({op.getSatellite()});
        prepState.addTypes({prepType});
        prepState.addAttributes(prepAttrs);
        mlir::Value prep = rewriter.create(prepState)->getResult(0);

        mlir::OperationState evalState(op.getLoc(), "vyoma.orbit_eval");
        evalState.addOperands({prep, op.getEpoch()});
        evalState.addTypes({op.getPosition().getType()});
        evalState.addAttributes(evalAttrs);
        mlir::Value position = rewriter.create(evalState)->getResult(0);
        rewriter.replaceOp(op, position);
        return mlir::success();
    }
};

// Lowers vyoma.timegrid to a three-element vector
struct TimeGridOpLowering : public mlir::OpRewritePattern<vyoma::dialect::TimeGridOp> {
    TimeGridOpLowering(mlir::MLIRContext* context,
                       const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::TimeGridOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getGrid().getType()));
        if (!resultType || resultType.getNumElements() != 3)
            return rewriter.notifyMatchFailure(op, "expected a three-element time-grid representation");
        rewriter.replaceOpWithNewOp<mlir::vector::FromElementsOp>(
            op, resultType, mlir::ValueRange{op.getStart(), op.getEnd(), op.getStep()});
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.frame_matrix to the ECI -> ECEF rotation matrix: precession,
// nutation and Earth rotation (IAU-76/FK5), computed by the runtime's
// vy_frame_matrix into a stack buffer.
struct FrameMatrixOpLowering : public mlir::OpRewritePattern<vyoma::dialect::FrameMatrixOp> {
    FrameMatrixOpLowering(mlir::MLIRContext* context,
                          const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::FrameMatrixOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getMatrix().getType()));
        if (!resultType || resultType.getNumElements() != 9 ||
            !resultType.getElementType().isF64())
            return rewriter.notifyMatchFailure(op, "expected a nine-element frame matrix representation");
        auto runtime = op->getParentOfType<mlir::ModuleOp>()
                           .lookupSymbol<mlir::func::FuncOp>("vy_frame_matrix");
        if (!runtime)
            return rewriter.notifyMatchFailure(op, "vy_frame_matrix is not declared");

        mlir::Location loc = op.getLoc();
        // The alloca scope frees the buffer at its end, also inside loops.
        auto scope = rewriter.create<mlir::memref::AllocaScopeOp>(loc, mlir::TypeRange{resultType});
        mlir::Block* body = rewriter.createBlock(&scope.getBodyRegion());
        rewriter.setInsertionPointToStart(body);
        auto bufferType = mlir::MemRefType::get({9}, rewriter.getF64Type());
        mlir::Value buffer = rewriter.create<mlir::memref::AllocaOp>(loc, bufferType);
        mlir::Value pointer = memrefDataPointer(loc, buffer, rewriter);
        rewriter.create<mlir::func::CallOp>(loc, runtime, mlir::ValueRange{op.getEpoch(), pointer});
        mlir::Value zero = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
        mlir::Value matrix = rewriter.create<mlir::vector::LoadOp>(
            loc, resultType, buffer, mlir::ValueRange{zero});
        rewriter.create<mlir::memref::AllocaScopeReturnOp>(loc, mlir::ValueRange{matrix});
        rewriter.replaceOp(op, scope.getResults());
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.rotate to a 3x3 matrix-vector product
struct RotateOpLowering : public mlir::OpRewritePattern<vyoma::dialect::RotateOp> {
    RotateOpLowering(mlir::MLIRContext* context,
                     const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::RotateOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getResult().getType()));
        auto matrixType = mlir::dyn_cast<mlir::VectorType>(op.getMatrix().getType());
        auto vectorType = mlir::dyn_cast<mlir::VectorType>(op.getVector().getType());
        if (!resultType || !matrixType || !vectorType ||
            matrixType.getNumElements() != 9 || vectorType.getNumElements() != 3 ||
            resultType.getNumElements() != 3)
            return rewriter.notifyMatchFailure(op, "expected a 3x3 matrix and three-element vector");

        mlir::Location loc = op.getLoc();
        llvm::SmallVector<mlir::Value, 3> results;
        for (int64_t row = 0; row < 3; ++row) {
            mlir::Value sum;
            for (int64_t col = 0; col < 3; ++col) {
                mlir::Value matrixElement = rewriter.create<mlir::vector::ExtractOp>(
                    loc, op.getMatrix(), row * 3 + col);
                mlir::Value vectorElement = rewriter.create<mlir::vector::ExtractOp>(
                    loc, op.getVector(), col);
                mlir::Value product = rewriter.create<mlir::arith::MulFOp>(
                    loc, matrixElement, vectorElement);
                sum = sum ? rewriter.create<mlir::arith::AddFOp>(loc, sum, product)
                          : product;
            }
            results.push_back(sum);
        }
        rewriter.replaceOp(op, makeVector(loc, results, rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.station_position to the ground asset ECEF position
struct StationPositionOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::StationPositionOp> {
    StationPositionOpLowering(mlir::MLIRContext* context,
                              const mlir::TypeConverter& typeConverter)
        : OpRewritePattern(context), typeConverter(typeConverter) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::StationPositionOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (!mlir::isa<mlir::MemRefType>(op.getStation().getType()))
            return rewriter.notifyMatchFailure(op, "station must be lowered to its asset row first");
        auto resultType = mlir::dyn_cast<mlir::VectorType>(
            typeConverter.convertType(op.getPosition().getType()));
        if (!resultType || resultType.getNumElements() != 3)
            return rewriter.notifyMatchFailure(op, "expected a three-element position representation");
        rewriter.replaceOp(op, stationPosition(op.getLoc(), op.getStation(), rewriter));
        return mlir::success();
    }

private:
    const mlir::TypeConverter& typeConverter;
};

// Lowers vyoma.station_up_vector to the local up vector
struct StationUpVectorOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::StationUpVectorOp> {
    explicit StationUpVectorOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::StationUpVectorOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (!mlir::isa<mlir::MemRefType>(op.getStation().getType()))
            return rewriter.notifyMatchFailure(op, "station must be lowered to its asset row first");
        rewriter.replaceOp(op, stationUpVector(op.getLoc(), op.getStation(), rewriter));
        return mlir::success();
    }
};

// Lowers vyoma.elevation to the elevation angle in radians
struct ElevationOpLowering : public mlir::OpRewritePattern<vyoma::dialect::ElevationOp> {
    explicit ElevationOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::ElevationOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (!mlir::isa<mlir::VectorType>(op.getPosition().getType()) ||
            !mlir::isa<mlir::MemRefType>(op.getStation().getType()))
            return rewriter.notifyMatchFailure(op, "position and station must be lowered first");
        mlir::Value sinEl = sineElevation(op.getLoc(), op.getPosition(), op.getStation(), rewriter);
        rewriter.replaceOpWithNewOp<mlir::math::AsinOp>(op, sinEl);
        return mlir::success();
    }
};

// Lowers vyoma.sin_elevation without computing the inverse sine
struct SinElevationOpLowering
    : public mlir::OpRewritePattern<vyoma::dialect::SinElevationOp> {
    explicit SinElevationOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::SinElevationOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (!mlir::isa<mlir::VectorType>(op.getPosition().getType()) ||
            !mlir::isa<mlir::MemRefType>(op.getStation().getType()))
            return rewriter.notifyMatchFailure(op, "position and station must be lowered first");
        rewriter.replaceOp(op, sineElevation(op.getLoc(), op.getPosition(), op.getStation(), rewriter));
        return mlir::success();
    }
};

// Lowers vyoma.has_los to an elevation-mask comparison
struct HasLosOpLowering : public mlir::OpRewritePattern<vyoma::dialect::HasLosOp> {
    explicit HasLosOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern(context) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::HasLosOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (!mlir::isa<mlir::VectorType>(op.getPosition().getType()) ||
            !mlir::isa<mlir::MemRefType>(op.getStation().getType()))
            return rewriter.notifyMatchFailure(op, "position and station must be lowered first");
        mlir::Location loc = op.getLoc();
        mlir::Value sinEl = sineElevation(loc, op.getPosition(), op.getStation(), rewriter);
        mlir::Value mask = loadStationField(loc, op.getStation(), 3, rewriter);
        mlir::Value angle = rewriter.create<mlir::math::AsinOp>(loc, sinEl);
        mlir::Value visible = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OGE, angle, mask);

        // A negative mask lets a point below the local horizon count, but the
        // line must still clear the Earth. Scale z by a/b so the WGS84
        // ellipsoid becomes a sphere of radius a, then check the closest point
        // of the segment station -> position against that sphere.
        auto add = [&](mlir::Value x, mlir::Value y) {
            return rewriter.create<mlir::arith::AddFOp>(loc, x, y).getResult();
        };
        auto mul = [&](mlir::Value x, mlir::Value y) {
            return rewriter.create<mlir::arith::MulFOp>(loc, x, y).getResult();
        };
        auto component = [&](mlir::Value vector, int64_t index) {
            return rewriter.create<mlir::vector::ExtractOp>(loc, vector, index).getResult();
        };
        mlir::Value stationPos = stationPosition(loc, op.getStation(), rewriter);
        mlir::Value zScale = f64Constant(loc, 1.0 / std::sqrt(1.0 - WGS84_E2), rewriter);
        llvm::SmallVector<mlir::Value, 3> start, delta;
        for (int64_t index = 0; index < 3; ++index) {
            mlir::Value s = component(stationPos, index);
            mlir::Value d = rewriter.create<mlir::arith::SubFOp>(
                loc, component(op.getPosition(), index), s);
            if (index == 2) { s = mul(s, zScale); d = mul(d, zScale); }
            start.push_back(s);
            delta.push_back(d);
        }
        mlir::Value sd = add(add(mul(start[0], delta[0]), mul(start[1], delta[1])), mul(start[2], delta[2]));
        mlir::Value dd = add(add(mul(delta[0], delta[0]), mul(delta[1], delta[1])), mul(delta[2], delta[2]));
        mlir::Value zero = f64Constant(loc, 0.0, rewriter);
        mlir::Value one = f64Constant(loc, 1.0, rewriter);
        mlir::Value t = rewriter.create<mlir::arith::DivFOp>(
            loc, rewriter.create<mlir::arith::NegFOp>(loc, sd), dd);
        t = rewriter.create<mlir::arith::MinimumFOp>(loc,
            rewriter.create<mlir::arith::MaximumFOp>(loc, t, zero), one);
        mlir::Value closest2 = zero;
        for (int64_t index = 0; index < 3; ++index) {
            mlir::Value c = add(start[index], mul(t, delta[index]));
            closest2 = add(closest2, mul(c, c));
        }
        mlir::Value clears = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OGE, closest2,
            f64Constant(loc, WGS84_A * WGS84_A * (1.0 - 1e-12), rewriter));
        mlir::Value aboveHorizon = rewriter.create<mlir::arith::CmpFOp>(
            loc, mlir::arith::CmpFPredicate::OGE, angle, zero);
        visible = rewriter.create<mlir::arith::AndIOp>(loc, visible,
            rewriter.create<mlir::arith::OrIOp>(loc, aboveHorizon, clears));
        rewriter.replaceOp(op, visible);
        return mlir::success();
    }
};

struct VyomaToStdPass
    : public mlir::PassWrapper<VyomaToStdPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(VyomaToStdPass)

    llvm::StringRef getArgument() const override { return "convert-vyoma-to-std"; }
    llvm::StringRef getDescription() const override {
        return "Lower remaining Vyoma domain operations to standard MLIR dialects";
    }

    void getDependentDialects(mlir::DialectRegistry& registry) const override {
        // Register the dialects created by the lowering patterns
        registry.insert<mlir::arith::ArithDialect,
                        mlir::cf::ControlFlowDialect,
                        mlir::func::FuncDialect,
                        mlir::LLVM::LLVMDialect,
                        mlir::math::MathDialect,
                        mlir::memref::MemRefDialect,
                        mlir::scf::SCFDialect,
                        mlir::vector::VectorDialect>();
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::MLIRContext* ctx = &getContext();
        mlir::OpBuilder builder(ctx);

        // Safely pre-declare the runtime functions
        mlir::SymbolTable symbolTable(module);
        auto declareFunc = [&](llvm::StringRef name, mlir::Type paramType) {
            if (!symbolTable.lookup(name)) {
                mlir::OpBuilder::InsertionGuard guard(builder);
                builder.setInsertionPointToStart(module.getBody());
                auto funcType = builder.getFunctionType({paramType}, {});
                auto func = builder.create<mlir::func::FuncOp>(module.getLoc(), name, funcType);
                func.setPrivate();
                symbolTable.insert(func);
            }
        };
        declareFunc("vy_print_f64", builder.getF64Type());
        declareFunc("vy_print_bool", builder.getI1Type());
        declareFunc("vy_print_i64", builder.getI64Type());
        if (!symbolTable.lookup("vy_print_str")) {
            mlir::OpBuilder::InsertionGuard guard(builder);
            builder.setInsertionPointToStart(module.getBody());
            auto funcType = builder.getFunctionType(
                {mlir::LLVM::LLVMPointerType::get(ctx), builder.getI64Type()}, {});
            auto func = builder.create<mlir::func::FuncOp>(
                module.getLoc(), "vy_print_str", funcType);
            func.setPrivate();
            symbolTable.insert(func);
        }
        if (!symbolTable.lookup("vy_epoch_parse")) {
            mlir::OpBuilder::InsertionGuard guard(builder);
            builder.setInsertionPointToStart(module.getBody());
            auto funcType = builder.getFunctionType(
                {mlir::LLVM::LLVMPointerType::get(ctx)}, {builder.getF64Type()});
            auto func = builder.create<mlir::func::FuncOp>(
                module.getLoc(), "vy_epoch_parse", funcType);
            func.setPrivate();
            symbolTable.insert(func);
        }
        mlir::Type pointerType = mlir::LLVM::LLVMPointerType::get(ctx);
        auto declareRuntime = [&](llvm::StringRef name,
                                  llvm::ArrayRef<mlir::Type> inputs,
                                  llvm::ArrayRef<mlir::Type> results) {
            if (!symbolTable.lookup(name)) {
                mlir::OpBuilder::InsertionGuard guard(builder);
                builder.setInsertionPointToStart(module.getBody());
                auto funcType = builder.getFunctionType(inputs, results);
                auto func = builder.create<mlir::func::FuncOp>(module.getLoc(), name, funcType);
                func.setPrivate();
                symbolTable.insert(func);
            }
        };
        declareRuntime("vy_walker_delta_dsl",
                       {builder.getI64Type(), builder.getI64Type(),
                        builder.getF64Type(), builder.getF64Type(), pointerType},
                       {builder.getI64Type()});
        declareRuntime("vy_load_tle", {pointerType, pointerType}, {builder.getI64Type()});
        declareRuntime("vy_load_tle_bounded",
                       {pointerType, pointerType, builder.getI64Type()},
                       {builder.getI64Type()});
        declareRuntime("vy_load_ground_stations",
                       {pointerType, pointerType}, {builder.getI64Type()});
        declareRuntime("vy_load_ground_stations_bounded",
                       {pointerType, pointerType, builder.getI64Type()},
                       {builder.getI64Type()});
        declareRuntime("vy_cartesian_state_check",
                       {builder.getF64Type(), builder.getF64Type(), builder.getF64Type(),
                        builder.getF64Type(), builder.getF64Type(), builder.getF64Type()},
                       {});
        declareRuntime("vy_orbit_propagate_count",
                       {builder.getF64Type(), builder.getF64Type(), builder.getF64Type(),
                        builder.getF64Type(), builder.getF64Type()},
                       {builder.getI64Type()});
        declareRuntime("vy_matrix_dimension_fail",
                       {builder.getI64Type(), builder.getI64Type()}, {});
        declareRuntime("vy_matrix_transpose",
                       {pointerType, pointerType, builder.getI64Type(), builder.getI64Type()}, {});
        declareRuntime("vy_matrix_multiply",
                       {pointerType, pointerType, pointerType, builder.getI64Type(),
                        builder.getI64Type(), builder.getI64Type(), builder.getI64Type()}, {});
        declareRuntime("vy_matrix_vector_multiply",
                       {pointerType, pointerType, pointerType, builder.getI64Type(),
                        builder.getI64Type()}, {});
        declareRuntime("vy_matrix_determinant",
                       {pointerType, builder.getI64Type(), builder.getI64Type()},
                       {builder.getF64Type()});
        declareRuntime("vy_matrix_inverse",
                       {pointerType, pointerType, builder.getI64Type(), builder.getI64Type()}, {});
        declareRuntime("vy_array_size_fail",
                       {builder.getI64Type(), builder.getI32Type(), builder.getI32Type()}, {});
        declareRuntime("vy_zero_vector_fail", {builder.getI32Type(), builder.getI32Type()}, {});
        declareRuntime("vy_eccentricity_fail", {builder.getI32Type(), builder.getI32Type()}, {});
        declareRuntime("vy_frame_matrix", {builder.getF64Type(), pointerType}, {});
        declareRuntime("vy_label_intern", {pointerType, builder.getI64Type()},
                       {builder.getF64Type()});
        declareRuntime("vy_label_ptr", {builder.getF64Type()}, {pointerType});
        declareRuntime("vy_label_len", {builder.getF64Type()}, {builder.getI64Type()});
        declareRuntime("vy_ground_angle_check",
                       {builder.getI64Type(), builder.getF64Type(), builder.getI32Type(),
                        builder.getI32Type()}, {});
        declareRuntime("vy_str_eq",
                       {pointerType, builder.getI64Type(), pointerType, builder.getI64Type()},
                       {builder.getI32Type()});
        if (!symbolTable.lookup("vy_bounds_check_fail")) {
            mlir::OpBuilder::InsertionGuard guard(builder);
            builder.setInsertionPointToStart(module.getBody());
            auto funcType = builder.getFunctionType(
                {builder.getI64Type(), builder.getI64Type(),
                 builder.getI32Type(), builder.getI32Type()}, {});
            auto func = builder.create<mlir::func::FuncOp>(
                module.getLoc(), "vy_bounds_check_fail", funcType);
            func.setPrivate();
            symbolTable.insert(func);
        }

        VyomaTypeConverter typeConverter;
        // Convert function signatures and block arguments to standard types first,
        // so the patterns see converted values.
        bool invalidFunctionType = false;
        module.walk([&](mlir::func::FuncOp func) {
            mlir::FunctionType functionType = func.getFunctionType();
            llvm::SmallVector<mlir::Type> inputs;
            llvm::SmallVector<mlir::Type> results;
            for (mlir::Type input : functionType.getInputs()) {
                mlir::Type converted = typeConverter.convertType(input);
                if (!converted) {
                    func.emitError("function argument type has no standard lowering");
                    invalidFunctionType = true;
                    return;
                }
                inputs.push_back(converted);
            }
            for (mlir::Type result : functionType.getResults()) {
                mlir::Type converted = typeConverter.convertType(result);
                if (!converted) {
                    func.emitError("function result type has no standard lowering");
                    invalidFunctionType = true;
                    return;
                }
                results.push_back(converted);
            }
            func.setType(builder.getFunctionType(inputs, results));
        });
        if (invalidFunctionType) {
            signalPassFailure();
            return;
        }

        module.walk([&](mlir::Operation* op) {
            for (mlir::Region& region : op->getRegions()) {
                for (mlir::Block& block : region) {
                    for (mlir::BlockArgument argument : block.getArguments()) {
                        mlir::Type converted = typeConverter.convertType(argument.getType());
                        if (!converted) {
                            op->emitError("block argument type has no standard lowering");
                            invalidFunctionType = true;
                            return;
                        }
                        argument.setType(converted);
                    }
                }
            }
        });
        if (invalidFunctionType) {
            signalPassFailure();
            return;
        }

        mlir::RewritePatternSet patterns(ctx);
        patterns.add<DistanceOpLowering, PrintOpLowering, PrintStrOpLowering,
                     EpochConstructOpLowering, SetIndexOpLowering>(ctx);
        patterns.add<TypedPrintOpLowering<vyoma::dialect::PrintI64Op>>(
            ctx, "vy_print_i64", builder.getI64Type());
        patterns.add<TypedPrintOpLowering<vyoma::dialect::PrintF64Op>>(
            ctx, "vy_print_f64", builder.getF64Type());
        patterns.add<TypedPrintOpLowering<vyoma::dialect::PrintBoolOp>>(
            ctx, "vy_print_bool", builder.getI1Type());
        patterns.add<LookupOpLowering, TabulateOpLowering>(ctx, typeConverter);
        patterns.add<LoadCollectionCallOpLowering, WalkerDeltaCallOpLowering>(
            ctx, typeConverter);
        patterns.add<IndexOpLowering>(ctx, typeConverter);
        patterns.add<ArrayConstructOpLowering>(ctx, typeConverter);
        patterns.add<SpatialVectorConstructOpLowering>(ctx, typeConverter);
        patterns.add<FrameSymbolOpLowering>(ctx);
        patterns.add<SensorSymbolOpLowering, AttitudeLawSymbolOpLowering>(ctx, typeConverter);
        patterns.add<TargetTrackingCallOpLowering>(ctx, typeConverter);
        patterns.add<ConstStringOpLowering>(ctx, typeConverter);
        // Register the domain operations with standard MLIR lowerings
        patterns.add<GroundAssetConstructOpLowering>(ctx, typeConverter);
        patterns.add<SatelliteConstructOpLowering, SensorConstructOpLowering>(ctx, typeConverter);
        patterns.add<AggregateArrayOpLowering, AggregateCastOpLowering>(
            ctx, typeConverter);
        patterns.add<ScalarArrayLiteralOpLowering>(ctx, typeConverter);
        patterns.add<FunctionCallOpLowering>(ctx, typeConverter);
        patterns.add<CollectionLengthCallOpLowering>(ctx);
        patterns.add<GroundAssetGetFieldOpLowering>(ctx, typeConverter);
        patterns.add<GroundAssetSetFieldOpLowering>(ctx);
        patterns.add<SatelliteGetFieldOpLowering, SatelliteSetFieldOpLowering>(
            ctx, typeConverter);
        patterns.add<SensorGetFieldOpLowering>(ctx);
        patterns.add<OrbitGetFieldOpLowering, CollectionSizeGetFieldOpLowering,
                     FovGetFieldOpLowering>(ctx);
        patterns.add<VectorCallOpLowering>(ctx, typeConverter);
        patterns.add<DomainEqCallOpLowering>(ctx);
        patterns.add<EnuCallOpLowering, FromEnuCallOpLowering, RotateTransposeCallOpLowering>(ctx);
        patterns.add<DomainMethodCallOpLowering>(ctx, typeConverter);
        patterns.add<KeplerianCallOpLowering, CartesianStateCallOpLowering,
                     FovCallOpLowering>(ctx, typeConverter);
        patterns.add<OrbitPrepOpLowering, OrbitEvalOpLowering>(ctx, typeConverter);
        patterns.add<SatPositionOpLowering>(ctx);
        patterns.add<TimeGridOpLowering, FrameMatrixOpLowering, RotateOpLowering,
                     StationPositionOpLowering>(ctx, typeConverter);
        patterns.add<StationUpVectorOpLowering, ElevationOpLowering,
                     SinElevationOpLowering, HasLosOpLowering>(ctx);

        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
            return;
        }

        // Collection-length marker calls must all be gone; then drop their
        // declarations.
        llvm::SmallVector<mlir::func::FuncOp, 4> collectionLengthFunctions;
        module.walk([&](mlir::func::FuncOp func) {
            if (func.getSymName().starts_with("vyoma_rt_collection_len_"))
                collectionLengthFunctions.push_back(func);
        });
        bool hasUnloweredCollectionLength = false;
        module.walk([&](mlir::func::CallOp call) {
            auto callee = call->getAttrOfType<mlir::FlatSymbolRefAttr>("callee");
            if (callee && callee.getValue().starts_with("vyoma_rt_collection_len_")) {
                call.emitError("collection length marker was not lowered");
                hasUnloweredCollectionLength = true;
            }
        });
        if (hasUnloweredCollectionLength) {
            signalPassFailure();
            return;
        }
        for (mlir::func::FuncOp func : collectionLengthFunctions) func->erase();

        // Fail if any vyoma op or type is left.
        bool hasUnloweredOperation = false;
        module.walk([&](mlir::Operation* op) {
            if (op->getName().getDialectNamespace() == "vyoma") {
                op->emitError("Vyoma operation remains after standard lowering");
                hasUnloweredOperation = true;
            }
            auto checkType = [&](mlir::Type type) {
                auto opaque = mlir::dyn_cast<mlir::OpaqueType>(type);
                if (opaque && opaque.getDialectNamespace() == "vyoma") {
                    op->emitError("Vyoma type remains after standard lowering");
                    hasUnloweredOperation = true;
                }
            };
            for (mlir::Value operand : op->getOperands()) checkType(operand.getType());
            for (mlir::Value result : op->getResults()) checkType(result.getType());
        });
        if (hasUnloweredOperation) signalPassFailure();
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createVyomaToStdPass() {
    return std::make_unique<VyomaToStdPass>();
}

} // namespace vyoma::lowering
