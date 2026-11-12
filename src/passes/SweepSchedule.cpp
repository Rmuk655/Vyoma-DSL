#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <algorithm>
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

// Reads may move only after checking that the entire sweep is write-free.
bool bodyHasWrites(mlir::Operation* sweep) {
    bool writes = false;
    sweep->walk([&](mlir::Operation* op) {
        if (mlir::isa<vyoma::dialect::SetFieldOp, vyoma::dialect::SetIndexOp>(op))
            writes = true;
    });
    return writes;
}

bool isOperationPure(mlir::Operation* op) {
    if (!op) return false;
    if (op->hasTrait<mlir::OpTrait::IsTerminator>()) return false;
    if (mlir::isa<vyoma::dialect::GetFieldOp, vyoma::dialect::IndexOp>(op)) return true;
    return mlir::isMemoryEffectFree(op);
}

// Check if a value is defined internally inside an operation's nested regions or blocks
bool isDefinedInsideOp(mlir::Value val, mlir::Operation* op) {
    if (mlir::Operation* def = val.getDefiningOp()) {
        return op->isAncestor(def);
    }
    if (mlir::Region* region = val.getParentRegion()) {
        return op->isAncestor(region->getParentOp());
    }
    return false;
}

// Forward declaration of computeOpDeps for mutual recursion with computeValueDeps
uint32_t computeOpDeps(mlir::Operation* op, mlir::Operation* sweepOp,
                       const llvm::DenseMap<mlir::Value, uint32_t>& argToAxisBit,
                       llvm::DenseMap<mlir::Operation*, uint32_t>& opDepsCache);

// Compute bitmask of sweep axis dependencies for a value, recursively inspecting nested regions
uint32_t computeValueDeps(mlir::Value val, mlir::Operation* sweepOp,
                          const llvm::DenseMap<mlir::Value, uint32_t>& argToAxisBit,
                          llvm::DenseMap<mlir::Operation*, uint32_t>& opDepsCache) {
    if (!val) return 0;

    auto itArg = argToAxisBit.find(val);
    if (itArg != argToAxisBit.end()) {
        return itArg->second;
    }

    if (auto blockArg = mlir::dyn_cast<mlir::BlockArgument>(val)) {
        mlir::Block* block = blockArg.getOwner();
        if (block && sweepOp->isProperAncestor(block->getParentOp())) {
            return computeOpDeps(block->getParentOp(), sweepOp, argToAxisBit, opDepsCache);
        }
        return 0; // Invariant: defined outside sweep (e.g. func arg)
    }

    mlir::Operation* defOp = val.getDefiningOp();
    if (!defOp || !sweepOp->isProperAncestor(defOp)) {
        return 0; // Invariant: defined outside sweep
    }

    auto itCache = opDepsCache.find(defOp);
    if (itCache != opDepsCache.end()) {
        return itCache->second;
    }

    uint32_t deps = 0;
    for (mlir::Value operand : defOp->getOperands()) {
        deps |= computeValueDeps(operand, sweepOp, argToAxisBit, opDepsCache);
    }

    // Inspect nested regions for external captures defined inside sweep
    for (mlir::Region& region : defOp->getRegions()) {
        for (mlir::Block& block : region) {
            for (mlir::Operation& nestedOp : block) {
                for (mlir::Value operand : nestedOp.getOperands()) {
                    if (!isDefinedInsideOp(operand, defOp)) {
                        deps |= computeValueDeps(operand, sweepOp, argToAxisBit, opDepsCache);
                    }
                }
            }
        }
    }

    opDepsCache[defOp] = deps;
    return deps;
}

// Compute total axis dependencies for an operation
uint32_t computeOpDeps(mlir::Operation* op, mlir::Operation* sweepOp,
                       const llvm::DenseMap<mlir::Value, uint32_t>& argToAxisBit,
                       llvm::DenseMap<mlir::Operation*, uint32_t>& opDepsCache) {
    uint32_t deps = 0;
    for (mlir::Value operand : op->getOperands()) {
        deps |= computeValueDeps(operand, sweepOp, argToAxisBit, opDepsCache);
    }
    for (mlir::Region& region : op->getRegions()) {
        for (mlir::Block& block : region) {
            for (mlir::Operation& nestedOp : block) {
                for (mlir::Value operand : nestedOp.getOperands()) {
                    if (!isDefinedInsideOp(operand, op)) {
                        deps |= computeValueDeps(operand, sweepOp, argToAxisBit, opDepsCache);
                    }
                }
            }
        }
    }
    opDepsCache[op] = deps;
    return deps;
}

struct SweepSchedulePattern : public mlir::RewritePattern {
    explicit SweepSchedulePattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.sweep", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* sweepOp,
                                        mlir::PatternRewriter& rewriter) const override {
        if (sweepOp->getName().getStringRef() != "vyoma.sweep")
            return mlir::failure();
        if (sweepOp->getNumRegions() != 1 || sweepOp->getRegion(0).empty())
            return mlir::failure();

        mlir::Block& body = sweepOp->getRegion(0).front();
        const unsigned numAxes = body.getNumArguments();
        if (numAxes == 0) return mlir::failure();
        const bool hasWrites = bodyHasWrites(sweepOp);

        // Map block arguments to bitmasks
        llvm::DenseMap<mlir::Value, uint32_t> argToAxisBit;
        for (unsigned i = 0; i < numAxes; ++i) {
            argToAxisBit[body.getArgument(i)] = (1u << i);
        }

        llvm::DenseMap<mlir::Operation*, uint32_t> opDepsCache;
        bool changed = false;

        // 1. Level-0 Invariant Hoisting: iteratively hoist pure operations with deps == 0 before sweep
        bool hoistedAny = !hasWrites;
        while (hoistedAny) {
            hoistedAny = false;
            for (auto it = body.begin(); it != body.end();) {
                mlir::Operation& op = *it++;
                if (op.hasTrait<mlir::OpTrait::IsTerminator>())
                    continue;

                if (!isOperationPure(&op))
                    continue;

                uint32_t deps = computeOpDeps(&op, sweepOp, argToAxisBit, opDepsCache);

                if (deps == 0) {
                    bool canHoist = true;
                    for (mlir::Value operand : op.getOperands()) {
                        if (mlir::Operation* def = operand.getDefiningOp()) {
                            if (sweepOp->isAncestor(def)) {
                                canHoist = false;
                                break;
                            }
                        } else if (auto bArg = mlir::dyn_cast<mlir::BlockArgument>(operand)) {
                            if (bArg.getOwner() && sweepOp->isAncestor(bArg.getOwner()->getParentOp())) {
                                canHoist = false;
                                break;
                            }
                        }
                    }
                    if (canHoist) {
                        rewriter.moveOpBefore(&op, sweepOp);
                        changed = true;
                        hoistedAny = true;
                    }
                }
            }
        }

        // 2. Multi-Axis Loop Scheduling & Axis Permutation
        llvm::SmallVector<int64_t, 4> scheduleOrder;
        const bool hasTime = sweepOp->hasAttr("has_time");
        auto nAxesAttr = sweepOp->getAttrOfType<mlir::IntegerAttr>("n_axes");
        int64_t nAxes = nAxesAttr ? nAxesAttr.getInt() : static_cast<int64_t>(numAxes - (hasTime ? 1 : 0));
        int64_t timeAxisIdx = hasTime ? nAxes : -1;

        // If has_print or has_reduction is present or body contains side-effects,
        // preserve declared axis order to keep output sequence identical
        bool bodyHasSideEffects = false;
        body.walk([&](mlir::Operation* nestedOp) {
            if (nestedOp == sweepOp) return;
            if (nestedOp->getName().getStringRef().starts_with("vyoma.print") ||
                (!mlir::isMemoryEffectFree(nestedOp) &&
                 !mlir::isa<vyoma::dialect::GetFieldOp, vyoma::dialect::IndexOp>(nestedOp))) {
                if (!nestedOp->hasTrait<mlir::OpTrait::IsTerminator>()) {
                    bodyHasSideEffects = true;
                }
            }
        });

        const bool preserveAxisOrder = sweepOp->hasAttr("has_print") ||
                                       sweepOp->hasAttr("has_reduction") ||
                                       bodyHasSideEffects;
        if (preserveAxisOrder) {
            for (unsigned i = 0; i < numAxes; ++i) {
                scheduleOrder.push_back(i);
            }
        } else {
            // Schedule temporal axis outermost to minimize GMST rotation & Kepler evaluations
            if (timeAxisIdx >= 0 && timeAxisIdx < static_cast<int64_t>(numAxes)) {
                scheduleOrder.push_back(timeAxisIdx);
            }

            // Categorize spatial axes: satellite axes before ground station / target axes
            llvm::SmallVector<int64_t, 4> satAxes;
            llvm::SmallVector<int64_t, 4> otherAxes;

            for (int64_t i = 0; i < nAxes; ++i) {
                mlir::Value arg = body.getArgument(i);
                bool isSatelliteAxis = false;
                for (mlir::Operation* user : arg.getUsers()) {
                    llvm::StringRef uName = user->getName().getStringRef();
                    if (uName == "vyoma.orbit_prep" || uName == "vyoma.orbit_eval" ||
                        uName == "vyoma.sat_position") {
                        isSatelliteAxis = true;
                        break;
                    }
                }
                if (isSatelliteAxis) {
                    satAxes.push_back(i);
                } else {
                    otherAxes.push_back(i);
                }
            }

            for (int64_t s : satAxes) scheduleOrder.push_back(s);
            for (int64_t o : otherAxes) scheduleOrder.push_back(o);

            // Ensure all axes are present in scheduleOrder
            for (unsigned i = 0; i < numAxes; ++i) {
                if (std::find(scheduleOrder.begin(), scheduleOrder.end(), static_cast<int64_t>(i)) == scheduleOrder.end()) {
                    scheduleOrder.push_back(i);
                }
            }
        }

        // Check if schedule_order attribute changed
        auto currentOrderAttr = sweepOp->getAttrOfType<mlir::ArrayAttr>("schedule_order");
        bool orderChanged = false;
        if (!currentOrderAttr || currentOrderAttr.size() != scheduleOrder.size()) {
            orderChanged = true;
        } else {
            for (size_t i = 0; i < scheduleOrder.size(); ++i) {
                if (mlir::cast<mlir::IntegerAttr>(currentOrderAttr[i]).getInt() != scheduleOrder[i]) {
                    orderChanged = true;
                    break;
                }
            }
        }

        if (orderChanged) {
            sweepOp->setAttr("schedule_order", rewriter.getI64ArrayAttr(scheduleOrder));
            changed = true;
        }

        // 3. Multi-Level Invariant Hoisting Annotation
        // For each operation, compute its minimum scheduled loop level
        llvm::SmallVector<uint32_t, 4> levelMasks;
        uint32_t cumMask = 0;
        for (int64_t axisIdx : scheduleOrder) {
            cumMask |= (1u << axisIdx);
            levelMasks.push_back(cumMask);
        }

        llvm::DenseMap<mlir::Operation*, int64_t> opTargetLevel;
        for (mlir::Operation& op : body) {
            if (op.hasTrait<mlir::OpTrait::IsTerminator>())
                continue;

            int64_t targetLevel = static_cast<int64_t>(scheduleOrder.size() - 1);
            if (!hasWrites && isOperationPure(&op)) {
                uint32_t deps = computeOpDeps(&op, sweepOp, argToAxisBit, opDepsCache);
                for (size_t lvl = 0; lvl < levelMasks.size(); ++lvl) {
                    if ((deps & ~levelMasks[lvl]) == 0) {
                        targetLevel = static_cast<int64_t>(lvl);
                        break;
                    }
                }
            }

            // Enforce that targetLevel is at least the targetLevel of any producer inside body
            for (mlir::Value operand : op.getOperands()) {
                if (mlir::Operation* prod = operand.getDefiningOp()) {
                    auto itLvl = opTargetLevel.find(prod);
                    if (itLvl != opTargetLevel.end()) {
                        targetLevel = std::max(targetLevel, itLvl->second);
                    }
                }
            }
            opTargetLevel[&op] = targetLevel;

            auto curLvl = op.getAttrOfType<mlir::IntegerAttr>("schedule_level");
            if (!curLvl || curLvl.getInt() != targetLevel) {
                op.setAttr("schedule_level", rewriter.getI64IntegerAttr(targetLevel));
                changed = true;
            }
        }

        // 4. Stable Topological Reordering by schedule_level
        // Moves lower-level invariant operations earlier while strictly preserving SSA def-before-use
        llvm::SmallVector<mlir::Operation*, 16> opsToSort;
        for (mlir::Operation& op : body) {
            if (!op.hasTrait<mlir::OpTrait::IsTerminator>()) {
                opsToSort.push_back(&op);
            }
        }

        for (size_t i = 1; i < opsToSort.size(); ++i) {
            mlir::Operation* cur = opsToSort[i];
            int64_t curLvl = opTargetLevel[cur];
            size_t insertPos = i;
            for (size_t j = i; j > 0; --j) {
                mlir::Operation* prev = opsToSort[j - 1];
                bool usesPrev = false;
                for (mlir::Value operand : cur->getOperands()) {
                    if (operand.getDefiningOp() == prev) {
                        usesPrev = true;
                        break;
                    }
                }
                if (usesPrev) {
                    break; // Cannot move before operand definition
                }
                int64_t prevLvl = opTargetLevel[prev];
                if (curLvl < prevLvl) {
                    insertPos = j - 1;
                }
            }
            if (insertPos < i) {
                cur->moveBefore(opsToSort[insertPos]);
                opsToSort.erase(opsToSort.begin() + i);
                opsToSort.insert(opsToSort.begin() + insertPos, cur);
                changed = true;
            }
        }

        return changed ? mlir::success() : mlir::failure();
    }
};

struct SweepSchedulePass
    : public mlir::PassWrapper<SweepSchedulePass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SweepSchedulePass)

    llvm::StringRef getArgument() const override { return "vyoma-sweep-schedule"; }
    llvm::StringRef getDescription() const override {
        return "O1: Sweep dependency analysis, scheduling, and loop-invariant hoisting";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        populateSweepSchedulePatterns(patterns);
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

void populateSweepSchedulePatterns(mlir::RewritePatternSet& patterns) {
    patterns.add<SweepSchedulePattern>(patterns.getContext());
}

std::unique_ptr<mlir::Pass> createSweepSchedulePass() {
    return std::make_unique<SweepSchedulePass>();
}

} // namespace vyoma::opt
