#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <unordered_map>
#include <unordered_set>
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

struct WhenConditionHoistingPattern : public mlir::OpRewritePattern<mlir::scf::IfOp> {
    using OpRewritePattern<mlir::scf::IfOp>::OpRewritePattern;

    mlir::LogicalResult matchAndRewrite(mlir::scf::IfOp ifOp,
                                        mlir::PatternRewriter& rewriter) const override {
        // If has results or else region with results, do not hoist naively
        if (ifOp.getNumResults() > 0)
            return mlir::failure();

        mlir::Operation* parentOp = ifOp->getParentOp();
        if (!parentOp || parentOp->getName().getStringRef() != "vyoma.sweep")
            return mlir::failure();

        mlir::Value cond = ifOp.getCondition();

        // 1. Check if condition is constant true/false
        mlir::IntegerAttr boolAttr;
        if (mlir::matchPattern(cond, mlir::m_Constant(&boolAttr))) {
            if (boolAttr.getInt() == 0) {
                // False condition: remove ifOp entirely
                rewriter.eraseOp(ifOp);
                return mlir::success();
            } else {
                // True condition: inline then block into parent
                mlir::Block* thenBlock = ifOp.thenBlock();
                for (auto it = thenBlock->begin(); it != thenBlock->end();) {
                    mlir::Operation& op = *it++;
                    if (!mlir::isa<mlir::scf::YieldOp>(op)) {
                        rewriter.moveOpBefore(&op, ifOp);
                    }
                }
                rewriter.eraseOp(ifOp);
                return mlir::success();
            }
        }

        // 2. Check if condition is invariant to the sweep
        mlir::Operation* defOp = cond.getDefiningOp();
        if (defOp && !parentOp->isProperAncestor(defOp)) {
            // Condition is defined outside sweep: can hoist guard before sweep
            // Check that all ops inside then block can be moved or executed conditionally
            bool canHoist = true;
            for (mlir::Operation& op : ifOp.thenBlock()->without_terminator()) {
                for (mlir::Value operand : op.getOperands()) {
                    if (parentOp->isProperAncestor(operand.getParentRegion()->getParentOp())) {
                        canHoist = false;
                        break;
                    }
                }
                if (!canHoist) break;
            }

            if (canHoist) {
                rewriter.moveOpBefore(ifOp, parentOp);
                return mlir::success();
            }
        }

        return mlir::failure();
    }
};

struct WhenConditionHoistingPass
    : public mlir::PassWrapper<WhenConditionHoistingPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(WhenConditionHoistingPass)

    llvm::StringRef getArgument() const override { return "vyoma-when-hoist"; }
    llvm::StringRef getDescription() const override {
        return "O7: Loop-invariant when-condition hoisting and constant guard folding";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        patterns.add<WhenConditionHoistingPattern>(&getContext());
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createWhenConditionHoistingPass() {
    return std::make_unique<WhenConditionHoistingPass>();
}

} // namespace vyoma::opt
