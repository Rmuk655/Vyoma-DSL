#include "VyomaToStd.h"
#include "TypeConverter.h"
#include "dialect/VyomaDialect.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/Math/IR/Math.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/DialectConversion.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::lowering {

namespace {

// Lowers vyoma.distance to Euclidean distance: sqrt(sum((a - b)^2))
struct DistanceOpLowering : public mlir::OpRewritePattern<vyoma::dialect::DistanceOp> {
    explicit DistanceOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::DistanceOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::DistanceOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value a = op.getLhs();
        mlir::Value b = op.getRhs();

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

// Lowers vyoma.print to runtime call @vy_print_*
struct PrintOpLowering : public mlir::OpRewritePattern<vyoma::dialect::PrintOp> {
    explicit PrintOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::PrintOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::PrintOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value val = op.getValue();
        mlir::Type ty = val.getType();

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

// Lowers vyoma.lookup to memref.load
struct LookupOpLowering : public mlir::OpRewritePattern<vyoma::dialect::LookupOp> {
    explicit LookupOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::LookupOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::LookupOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Value buf = op.getBuffer();
        mlir::Value idx = op.getIndex();

        if (!idx.getType().isIndex()) {
            idx = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getIndexType(), idx);
        }

        if (mlir::isa<mlir::MemRefType>(buf.getType())) {
            rewriter.replaceOpWithNewOp<mlir::memref::LoadOp>(op, buf, mlir::ValueRange{idx});
            return mlir::success();
        }

        return mlir::failure();
    }
};

// Lowers vyoma.tabulate buffer allocation
struct TabulateOpLowering : public mlir::OpRewritePattern<vyoma::dialect::TabulateOp> {
    explicit TabulateOpLowering(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::TabulateOp>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::TabulateOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        mlir::Location loc = op.getLoc();
        mlir::Type resTy = op->getResult(0).getType();
        if (mlir::isa<mlir::MemRefType>(resTy))
            return mlir::failure();

        int64_t count = -1;
        if (auto countAttr = op->getAttrOfType<mlir::IntegerAttr>("element_count")) {
            count = countAttr.getInt();
        }

        mlir::MemRefType memTy;
        if (count > 0) {
            memTy = mlir::MemRefType::get({count}, rewriter.getF64Type());
            auto allocOp = rewriter.create<mlir::memref::AllocOp>(loc, memTy);
            rewriter.replaceOp(op, allocOp.getResult());
            return mlir::success();
        } else if (op->getNumOperands() > 1 && op->getOperand(1).getType().isIndex()) {
            memTy = mlir::MemRefType::get({mlir::ShapedType::kDynamic}, rewriter.getF64Type());
            auto allocOp = rewriter.create<mlir::memref::AllocOp>(loc, memTy, mlir::ValueRange{op->getOperand(1)});
            rewriter.replaceOp(op, allocOp.getResult());
            return mlir::success();
        }

        return mlir::failure();
    }
};

struct VyomaToStdPass
    : public mlir::PassWrapper<VyomaToStdPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(VyomaToStdPass)

    llvm::StringRef getArgument() const override { return "convert-vyoma-to-std"; }
    llvm::StringRef getDescription() const override {
        return "Lower remaining Vyoma domain operations to standard MLIR dialects";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::MLIRContext* ctx = &getContext();
        mlir::OpBuilder builder(ctx);

        // Safely pre-declare all runtime print functions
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

        mlir::RewritePatternSet patterns(ctx);
        patterns.add<DistanceOpLowering, PrintOpLowering, LookupOpLowering, TabulateOpLowering>(ctx);

        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createVyomaToStdPass() {
    return std::make_unique<VyomaToStdPass>();
}

} // namespace vyoma::lowering