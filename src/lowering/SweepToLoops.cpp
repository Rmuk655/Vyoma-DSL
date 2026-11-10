#include "SweepToLoops.h"
#include "dialect/VyomaDialect.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

#include <string>

#include "llvm/Support/raw_ostream.h"

namespace vyoma::lowering {

namespace {

int64_t getStaticCollectionSize(mlir::Value collection) {
    mlir::Operation* def = collection.getDefiningOp();
    if (!def) return -1;

    llvm::StringRef name = def->getName().getStringRef();
    if (name == "vyoma.make_array") return def->getNumOperands();
    if (name == "vyoma.cast" && def->getNumOperands() == 1)
        return getStaticCollectionSize(def->getOperand(0));
    return -1;
}

struct SweepToLoopsPattern : public mlir::RewritePattern {
    explicit SweepToLoopsPattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.sweep", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != "vyoma.sweep")
            return mlir::failure();

        mlir::Location loc = op->getLoc();
        auto nAxesAttr = op->getAttrOfType<mlir::IntegerAttr>("n_axes");
        if (!nAxesAttr) return mlir::failure();

        const int64_t nAxes = nAxesAttr.getInt();
        const bool hasTime = op->hasAttr("has_time");
        const int64_t totalAxes = nAxes + (hasTime ? 1 : 0);

        // Strict race-safety: only parallelize if parallelized, parallel_safe,
        // and devoid of loop-carried reductions or side-effecting prints.
        const bool isParallel = op->hasAttr("parallelized") &&
                                op->hasAttr("parallel_safe") &&
                                !op->hasAttr("has_reduction") &&
                                !op->hasAttr("has_print");

        mlir::Region& bodyRegion = op->getRegion(0);
        if (bodyRegion.empty()) return mlir::failure();
        mlir::Block& bodyBlock = bodyRegion.front();

        // Constants for bounds: lower bound 0, step 1
        mlir::Value zeroIdx = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
        mlir::Value oneIdx = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 1);

        // Determine loop nesting schedule order
        llvm::SmallVector<int64_t, 4> scheduleOrder;
        if (auto orderAttr = op->getAttrOfType<mlir::ArrayAttr>("schedule_order")) {
            for (mlir::Attribute a : orderAttr) {
                scheduleOrder.push_back(mlir::cast<mlir::IntegerAttr>(a).getInt());
            }
        }
        if (scheduleOrder.size() != static_cast<size_t>(totalAxes)) {
            scheduleOrder.clear();
            for (int64_t i = 0; i < totalAxes; ++i) scheduleOrder.push_back(i);
        }

        llvm::SmallVector<mlir::Value, 4> loopElements(totalAxes, nullptr);
        llvm::SmallVector<mlir::Value, 4> loopIndices(totalAxes, nullptr);
        llvm::SmallVector<mlir::Operation*, 4> childLoopOps(totalAxes > 1 ? (totalAxes - 1) : 0, nullptr);
        mlir::Block* innermostBlock = nullptr;

        for (size_t lvl = 0; lvl < scheduleOrder.size(); ++lvl) {
            int64_t axisIdx = scheduleOrder[lvl];
            const bool isOutermost = (lvl == 0);
            const bool isInnermost = (lvl == scheduleOrder.size() - 1);
            mlir::Operation* currentLoopOp = nullptr;

            if (axisIdx < nAxes) {
                // Spatial collection axis
                mlir::Value coll = op->getOperand(axisIdx);
                mlir::Value upper;

                // Resolve exact collection upper bound from type or defining operation
                // Resolve exact collection upper bound from type or defining operation
                if (auto memrefTy = mlir::dyn_cast<mlir::MemRefType>(coll.getType())) {
                    if (memrefTy.hasStaticShape() && memrefTy.getDimSize(0) > 0) {
                        upper = rewriter.create<mlir::arith::ConstantIndexOp>(loc, memrefTy.getDimSize(0));
                    } else {
                        upper = rewriter.create<mlir::memref::DimOp>(loc, coll, zeroIdx);
                    }
                } else if (auto vecTy = mlir::dyn_cast<mlir::VectorType>(coll.getType())) {
                    upper = rewriter.create<mlir::arith::ConstantIndexOp>(loc, vecTy.getDimSize(0));
                } else {
                    int64_t size = getStaticCollectionSize(coll);
                    if (size >= 0) {
                        upper = rewriter.create<mlir::arith::ConstantIndexOp>(loc, size);
                    } else {
                        mlir::ModuleOp module = op->getParentOfType<mlir::ModuleOp>();

                        std::string typeStr;
                        llvm::raw_string_ostream typeStream(typeStr);
                        typeStream << coll.getType();

                        std::string sanitized;
                        for (char c : typeStr) {
                            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9'))
                                sanitized += c;
                        }
                        std::string fnName = "vyoma_rt_collection_len_" + sanitized;

                        if (!module.lookupSymbol(fnName)) {
                            mlir::OpBuilder::InsertionGuard guard(rewriter);
                            rewriter.setInsertionPointToStart(module.getBody());
                            auto funcType = rewriter.getFunctionType(
                                {coll.getType()}, {rewriter.getIndexType()});
                            auto func = rewriter.create<mlir::func::FuncOp>(
                                loc, fnName, funcType);
                            func.setPrivate();
                        }
                        upper = rewriter.create<mlir::func::CallOp>(
                            loc, fnName, mlir::TypeRange{rewriter.getIndexType()},
                            mlir::ValueRange{coll}).getResult(0);
                    }
                }

                mlir::Value iv;
                if (isOutermost && isParallel) {
                    // Outermost parallel loop
                    auto parOp = rewriter.create<mlir::scf::ParallelOp>(
                        loc, mlir::ValueRange{zeroIdx}, mlir::ValueRange{upper}, mlir::ValueRange{oneIdx});
                    iv = parOp.getInductionVars().front();
                    currentLoopOp = parOp.getOperation();
                    rewriter.setInsertionPointToStart(parOp.getBody());
                    if (isInnermost) innermostBlock = parOp.getBody();
                } else {
                    auto forOp = rewriter.create<mlir::scf::ForOp>(loc, zeroIdx, upper, oneIdx);
                    iv = forOp.getInductionVar();
                    currentLoopOp = forOp.getOperation();
                    rewriter.setInsertionPointToStart(forOp.getBody());
                    if (isInnermost) innermostBlock = forOp.getBody();
                }

                // Extract element from collection at induction variable iv
                mlir::Value element;
                mlir::Type argTy = bodyBlock.getArgument(axisIdx).getType();
                if (argTy.isIndex()) {
                    element = iv;
                } else if (mlir::isa<mlir::MemRefType>(coll.getType())) {
                    auto mTy = mlir::cast<mlir::MemRefType>(coll.getType());
                    if (mTy.getRank() == 1) {
                        element = rewriter.create<mlir::memref::LoadOp>(loc, coll, mlir::ValueRange{iv});
                    } else {
                        mlir::OperationState idxState(loc, "vyoma.index");
                        idxState.addOperands({coll, iv});
                        idxState.addTypes({argTy});
                        element = rewriter.create(idxState)->getResult(0);
                    }
                } else {
                    mlir::OperationState idxState(loc, "vyoma.index");
                    idxState.addOperands({coll, iv});
                    idxState.addTypes({argTy});
                    element = rewriter.create(idxState)->getResult(0);
                }

                loopElements[axisIdx] = element;
                loopIndices[axisIdx] = iv;
            } else if (axisIdx == nAxes && hasTime) {
                // Temporal axis
                mlir::Value gridVal = op->getOperand(nAxes);
                mlir::Value startEpoch;
                mlir::Value endEpoch;
                mlir::Value stepDur;

                if (mlir::Operation* defOp = gridVal.getDefiningOp()) {
                    if (defOp->getName().getStringRef() == "vyoma.timegrid") {
                        startEpoch = defOp->getOperand(0);
                        endEpoch = defOp->getOperand(1);
                        stepDur = defOp->getOperand(2);
                    }
                }

                if (!startEpoch || !endEpoch || !stepDur) {
                    if (auto vecTy = mlir::dyn_cast<mlir::VectorType>(gridVal.getType())) {
                        mlir::Value c0 = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
                        mlir::Value c1 = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 1);
                        mlir::Value c2 = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 2);
                        startEpoch = rewriter.create<mlir::vector::ExtractElementOp>(loc, gridVal, c0);
                        endEpoch = rewriter.create<mlir::vector::ExtractElementOp>(loc, gridVal, c1);
                        stepDur = rewriter.create<mlir::vector::ExtractElementOp>(loc, gridVal, c2);
                    } else {
                        return op->emitOpError("time axis requires a valid vyoma.timegrid operand");
                    }
                }

                // num_steps = ((end - start) / step) + 1
                mlir::Value span = rewriter.create<mlir::arith::SubFOp>(loc, endEpoch, startEpoch);
                mlir::Value numStepsF = rewriter.create<mlir::arith::DivFOp>(loc, span, stepDur);
                mlir::Value numStepsI = rewriter.create<mlir::arith::FPToSIOp>(
                    loc, rewriter.getI64Type(), numStepsF);
                mlir::Value oneI64 = rewriter.create<mlir::arith::ConstantIntOp>(loc, 1, 64);
                mlir::Value countI64 = rewriter.create<mlir::arith::AddIOp>(loc, numStepsI, oneI64);
                mlir::Value upperTime = rewriter.create<mlir::arith::IndexCastOp>(
                    loc, rewriter.getIndexType(), countI64);

                mlir::Value stepIdx;
                if (isOutermost && isParallel) {
                    auto parOp = rewriter.create<mlir::scf::ParallelOp>(
                        loc, mlir::ValueRange{zeroIdx}, mlir::ValueRange{upperTime}, mlir::ValueRange{oneIdx});
                    stepIdx = parOp.getInductionVars().front();
                    currentLoopOp = parOp.getOperation();
                    rewriter.setInsertionPointToStart(parOp.getBody());
                    if (isInnermost) innermostBlock = parOp.getBody();
                } else {
                    auto timeForOp = rewriter.create<mlir::scf::ForOp>(loc, zeroIdx, upperTime, oneIdx);
                    stepIdx = timeForOp.getInductionVar();
                    currentLoopOp = timeForOp.getOperation();
                    rewriter.setInsertionPointToStart(timeForOp.getBody());
                    if (isInnermost) innermostBlock = timeForOp.getBody();
                }

                // Compute exact current epoch f64 = start + idx * step
                mlir::Value stepIdxI64 = rewriter.create<mlir::arith::IndexCastOp>(
                    loc, rewriter.getI64Type(), stepIdx);
                mlir::Value stepIdxF64 = rewriter.create<mlir::arith::SIToFPOp>(
                    loc, rewriter.getF64Type(), stepIdxI64);
                mlir::Value offset = rewriter.create<mlir::arith::MulFOp>(loc, stepIdxF64, stepDur);
                mlir::Value currentEpoch = rewriter.create<mlir::arith::AddFOp>(loc, startEpoch, offset);

                loopElements[axisIdx] = currentEpoch;
                loopIndices[axisIdx] = stepIdx;
            }

            if (!isOutermost) {
                childLoopOps[lvl - 1] = currentLoopOp;
            }
        }

        // Map sweep body arguments to actual extracted elements and epochs
        for (unsigned k = 0; k < bodyBlock.getNumArguments(); ++k) {
            if (k < loopElements.size() && loopElements[k]) {
                for (mlir::OpOperand& use : bodyBlock.getArgument(k).getUses()) {
                    mlir::Operation* owner = use.getOwner();
                    mlir::Operation* bufferDef = owner->getNumOperands() > 0
                        ? owner->getOperand(0).getDefiningOp() : nullptr;
                    auto axisIndex = bufferDef
                        ? bufferDef->getAttrOfType<mlir::IntegerAttr>("axis_index")
                        : mlir::IntegerAttr();
                    if (owner->getName().getStringRef() == "vyoma.lookup" &&
                        use.getOperandNumber() == 1 && axisIndex &&
                        axisIndex.getInt() == static_cast<int64_t>(k) && loopIndices[k]) {
                        use.set(loopIndices[k]);
                    }
                }
                bodyBlock.getArgument(k).replaceAllUsesWith(loopElements[k]);
            }
        }

        // Move body operations into the appropriate scheduled loop level
        for (auto it = bodyBlock.begin(); it != bodyBlock.end();) {
            mlir::Operation& inner = *it++;
            if (inner.getName().getStringRef() == "vyoma.yield") {
                continue;
            }

            int64_t targetLevel = totalAxes > 0 ? (totalAxes - 1) : 0;
            if (auto lvlAttr = inner.getAttrOfType<mlir::IntegerAttr>("schedule_level")) {
                targetLevel = std::max<int64_t>(0, std::min<int64_t>(lvlAttr.getInt(), totalAxes - 1));
                inner.removeAttr("schedule_level");
            }

            if (targetLevel < static_cast<int64_t>(childLoopOps.size()) && childLoopOps[targetLevel]) {
                inner.moveBefore(childLoopOps[targetLevel]);
            } else if (innermostBlock) {
                if (auto* term = innermostBlock->getTerminator()) {
                    inner.moveBefore(term);
                } else {
                    inner.moveBefore(innermostBlock, innermostBlock->end());
                }
            }
        }

        rewriter.eraseOp(op);
        return mlir::success();
    }
};

struct SweepToLoopsPass
    : public mlir::PassWrapper<SweepToLoopsPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SweepToLoopsPass)

    llvm::StringRef getArgument() const override { return "convert-vyoma-sweep-to-loops"; }
    llvm::StringRef getDescription() const override {
        return "Lower vyoma.sweep to standard scf.for / scf.parallel loops with exact bounds and element extraction";
    }

    void getDependentDialects(mlir::DialectRegistry &registry) const override {
        registry.insert<mlir::scf::SCFDialect, mlir::memref::MemRefDialect>();
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        patterns.add<SweepToLoopsPattern>(&getContext());
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createSweepToLoopsPass() {
    return std::make_unique<SweepToLoopsPass>();
}

} // namespace vyoma::lowering
