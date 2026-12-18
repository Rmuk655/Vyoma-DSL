#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

struct KeplerSpecializePattern : public mlir::RewritePattern {
    explicit KeplerSpecializePattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.orbit_eval", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != "vyoma.orbit_eval")
            return mlir::failure();

        // If already specialized with solver_mode attribute, skip
        if (op->hasAttr("solver_mode"))
            return mlir::failure();

        // Check if orbit_prep defining op has eccentricity class hints
        mlir::Value prep = op->getOperand(0);
        mlir::Operation* prepOp = prep.getDefiningOp();

        int eccClass = -1;
        if (prepOp && prepOp->hasAttr("ecc_class")) {
            auto attr = prepOp->getAttrOfType<mlir::IntegerAttr>("ecc_class");
            if (attr) eccClass = static_cast<int>(attr.getInt());
        }

        // Solver selection from the AST eccentricity class (set by the AST optimizer):
        // 0: Circular (e = 0, no Newton iteration)
        // 1: Low-e (e < 0.1, 3 fixed unrolled iterations)
        // 2: Moderate-e (e < 0.5, 6 iterations)
        // 3: High-e (e >= 0.5, 10 iterations)
        llvm::StringRef mode = "general";
        if (eccClass == 0) {
            mode = "circular";
        } else if (eccClass == 1) {
            mode = "low_e";
        } else if (eccClass == 2) {
            mode = "moderate_e";
        } else if (eccClass == 3) {
            mode = "high_e";
        } else {
            // General fast fixed-iteration path (8 iterations)
            mode = "unrolled_fixed8";
        }

        rewriter.modifyOpInPlace(op, [&]() {
            op->setAttr("solver_mode", rewriter.getStringAttr(mode));
        });

        return mlir::success();
    }
};

struct KeplerSpecializationPass
    : public mlir::PassWrapper<KeplerSpecializationPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(KeplerSpecializationPass)

    llvm::StringRef getArgument() const override { return "vyoma-kepler-specialize"; }
    llvm::StringRef getDescription() const override {
        return "O5: Specialize the Kepler solver by eccentricity class (uses the ecc_class attribute set by mlirgen)";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        patterns.add<KeplerSpecializePattern>(&getContext());
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createKeplerSpecializationPass() {
    return std::make_unique<KeplerSpecializationPass>();
}

} // namespace vyoma::opt
