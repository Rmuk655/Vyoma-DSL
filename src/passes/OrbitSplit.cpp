#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include "llvm/ADT/SmallVector.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

struct OrbitPositionSplitPattern : public mlir::RewritePattern {
    explicit OrbitPositionSplitPattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.sat_position", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != "vyoma.sat_position")
            return mlir::failure();
        if (op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();

        mlir::Location loc = op->getLoc();
        mlir::Value sat = op->getOperand(0);
        mlir::Value epoch = op->getOperand(1);

        // Preserve and semantically route relevant attributes
        llvm::SmallVector<mlir::NamedAttribute, 4> prepAttrs;
        llvm::SmallVector<mlir::NamedAttribute, 4> evalAttrs;
        for (const mlir::NamedAttribute& attr : op->getAttrs()) {
            llvm::StringRef name = attr.getName().strref();
            if (name == "ecc_class") {
                prepAttrs.push_back(attr);
            } else if (name == "solver_mode") {
                evalAttrs.push_back(attr);
            } else {
                prepAttrs.push_back(attr);
                evalAttrs.push_back(attr);
            }
        }

        // Infer ecc_class for orbit_prep if not explicitly present on sat_position
        // (safe inference: do not invent default values if absent)
        if (!op->hasAttr("ecc_class")) {
            if (mlir::Operation* satDefOp = sat.getDefiningOp()) {
                if (auto eccAttr = satDefOp->getAttrOfType<mlir::IntegerAttr>("ecc_class")) {
                    prepAttrs.push_back(rewriter.getNamedAttr("ecc_class", eccAttr));
                }
            }
        }

        // 1. Create vyoma.orbit_prep(%sat) - invariant to epoch/time
        mlir::Type prepTy = mlir::OpaqueType::get(
            rewriter.getStringAttr("vyoma"), "orbit_prep");
        mlir::OperationState prepState(loc, "vyoma.orbit_prep");
        prepState.addOperands({sat});
        prepState.addTypes({prepTy});
        prepState.addAttributes(prepAttrs);
        mlir::Value prep = rewriter.create(prepState)->getResult(0);

        // 2. Create vyoma.orbit_eval(%prep, %epoch) - consumes prep and epoch
        mlir::OperationState evalState(loc, "vyoma.orbit_eval");
        evalState.addOperands({prep, epoch});
        evalState.addTypes(op->getResultTypes());
        evalState.addAttributes(evalAttrs);
        mlir::Value pos = rewriter.create(evalState)->getResult(0);

        rewriter.replaceOp(op, pos);
        return mlir::success();
    }
};

struct OrbitPositionSplitPass
    : public mlir::PassWrapper<OrbitPositionSplitPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(OrbitPositionSplitPass)

    llvm::StringRef getArgument() const override { return "vyoma-orbit-split"; }
    llvm::StringRef getDescription() const override {
        return "O3: Split sat_position into orbit_prep and orbit_eval";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        populateOrbitPositionSplitPatterns(patterns);
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

void populateOrbitPositionSplitPatterns(mlir::RewritePatternSet& patterns) {
    patterns.add<OrbitPositionSplitPattern>(patterns.getContext());
}

std::unique_ptr<mlir::Pass> createOrbitPositionSplitPass() {
    return std::make_unique<OrbitPositionSplitPass>();
}

} // namespace vyoma::opt
