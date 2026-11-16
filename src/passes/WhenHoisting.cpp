#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <unordered_map>
#include <unordered_set>
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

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

        return mlir::failure();
    }
};

// Loop unswitching for a when-guard: a loop whose body is only
//   <ops that compute cond from loop-invariant values>; scf.if cond { ... }
// becomes
//   <ops>; scf.if cond { scf.for { ... } }
// so the guard is evaluated once, before the loop. Reading a field is safe
// to hoist because sweep assets are read-only.
struct WhenLoopUnswitchPattern : public mlir::OpRewritePattern<mlir::scf::ForOp> {
    using OpRewritePattern<mlir::scf::ForOp>::OpRewritePattern;

    mlir::LogicalResult matchAndRewrite(mlir::scf::ForOp loop,
                                        mlir::PatternRewriter& rewriter) const override {
        if (loop.getNumResults() != 0)
            return mlir::failure();
        mlir::Block* body = loop.getBody();
        auto ifOp = mlir::dyn_cast_or_null<mlir::scf::IfOp>(body->getTerminator()->getPrevNode());
        if (!ifOp || ifOp.getNumResults() != 0 || !ifOp.getElseRegion().empty())
            return mlir::failure();

        // Ops before the guard: no regions, no writes, operands invariant.
        llvm::SmallVector<mlir::Operation*> pre;
        auto invariant = [&](mlir::Value v) {
            return loop.isDefinedOutsideOfLoop(v) || llvm::is_contained(pre, v.getDefiningOp());
        };
        for (mlir::Operation& op : body->without_terminator()) {
            if (&op == ifOp.getOperation())
                break;
            bool readsField = op.getName().getStringRef() == "vyoma.get_field";
            if (op.getNumRegions() != 0 || (!mlir::isMemoryEffectFree(&op) && !readsField))
                return mlir::failure();
            if (!llvm::all_of(op.getOperands(), invariant))
                return mlir::failure();
            pre.push_back(&op);
        }
        if (!invariant(ifOp.getCondition()))
            return mlir::failure();

        for (mlir::Operation* op : pre)
            rewriter.moveOpBefore(op, loop);
        auto guard = rewriter.create<mlir::scf::IfOp>(loop.getLoc(), ifOp.getCondition(),
                                                      /*withElseRegion=*/false);
        rewriter.moveOpBefore(loop, guard.thenBlock()->getTerminator());
        mlir::Block* thenBlock = ifOp.thenBlock();
        for (auto it = thenBlock->begin(); it != thenBlock->end();) {
            mlir::Operation& op = *it++;
            if (!mlir::isa<mlir::scf::YieldOp>(op))
                rewriter.moveOpBefore(&op, ifOp);
        }
        rewriter.eraseOp(ifOp);
        return mlir::success();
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
        patterns.add<WhenConditionHoistingPattern, WhenLoopUnswitchPattern>(&getContext());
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
