#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

struct ParallelSweepPattern : public mlir::RewritePattern {
    explicit ParallelSweepPattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.sweep", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != "vyoma.sweep")
            return mlir::failure();

        // Check if parallel_safe is present
        if (!op->hasAttr("parallel_safe")) {
            // Unsafe to parallelize: leave sequential
            return mlir::failure();
        }

        // Check if already parallelized
        if (op->hasAttr("parallelized")) {
            return mlir::failure();
        }

        // Mark as parallelized with target execution model
        rewriter.updateRootInPlace(op, [&]() {
            op->setAttr("parallelized", rewriter.getUnitAttr());
            op->setAttr("parallel_runtime", rewriter.getStringAttr("openmp"));
        });

        return mlir::success();
    }
};

struct ParallelSweepPass
    : public mlir::PassWrapper<ParallelSweepPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(ParallelSweepPass)

    explicit ParallelSweepPass(bool enabled = true) : enableParallel(enabled) {}

    llvm::StringRef getArgument() const override { return "vyoma-parallel-sweep"; }
    llvm::StringRef getDescription() const override {
        return "O8: Parallel sweep lowering and OpenMP runtime coordination";
    }

    void runOnOperation() override {
        if (!enableParallel) return;
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        patterns.add<ParallelSweepPattern>(&getContext());
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }

private:
    bool enableParallel;
};

} // namespace

std::unique_ptr<mlir::Pass> createParallelSweepPass(bool enableParallel) {
    return std::make_unique<ParallelSweepPass>(enableParallel);
}

} // namespace vyoma::opt
