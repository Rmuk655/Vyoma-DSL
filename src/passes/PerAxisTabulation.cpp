#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <algorithm>
#include <unordered_map>
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/Matchers.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {

namespace {

// Checks whether an op is a high-cost pure operation suitable for tabulation
bool isTabulationCandidate(mlir::Operation* op) {
    if (!op) return false;
    llvm::StringRef name = op->getName().getStringRef();
    if (name == "vyoma.station_position" ||
        name == "vyoma.station_up_vector" ||
        name == "vyoma.orbit_prep" ||
        name == "vyoma.sin_elevation" ||
        name == "vyoma.frame_matrix" ||
        name == "vyoma.sat_position") {
        return true;
    }
    return false;
}

// Check if a value is defined strictly outside the sweep region
bool isDefinedOutsideSweep(mlir::Value val, mlir::Operation* sweepOp) {
    if (!val) return true;
    if (mlir::Operation* def = val.getDefiningOp()) {
        return !sweepOp->isAncestor(def);
    }
    if (mlir::Block* block = val.getParentBlock()) {
        if (mlir::Operation* parentOp = block->getParentOp()) {
            return !sweepOp->isAncestor(parentOp);
        }
    }
    return true;
}

// Derives the actual collection size from input representation without inventing fallback sizes
bool deriveCollectionSize(mlir::Location loc, mlir::Value coll,
                          mlir::PatternRewriter& rewriter,
                          int64_t& staticCount, mlir::Value& dynamicCount) {
    staticCount = -1;
    dynamicCount = nullptr;

    mlir::Type collTy = coll.getType();

    // 1. MemRef representation
    if (auto memrefTy = mlir::dyn_cast<mlir::MemRefType>(collTy)) {
        if (memrefTy.hasStaticShape() && memrefTy.getDimSize(0) > 0) {
            staticCount = memrefTy.getDimSize(0);
            return true;
        } else {
            // Dynamic shape: query DimOp explicitly
            mlir::Value zeroIdx = rewriter.create<mlir::arith::ConstantIndexOp>(loc, 0);
            dynamicCount = rewriter.create<mlir::memref::DimOp>(loc, coll, zeroIdx);
            return true;
        }
    }

    // 2. Vector representation
    if (auto vecTy = mlir::dyn_cast<mlir::VectorType>(collTy)) {
        if (vecTy.getRank() > 0 && vecTy.getDimSize(0) > 0) {
            staticCount = vecTy.getDimSize(0);
            return true;
        }
    }

    // 3. Defining operation inspect
    if (mlir::Operation* defOp = coll.getDefiningOp()) {
        llvm::StringRef name = defOp->getName().getStringRef();
        if (name == "vyoma.make_array") {
            staticCount = static_cast<int64_t>(defOp->getNumOperands());
            return true;
        }
        if (defOp->hasAttr("element_count")) {
            auto attr = defOp->getAttrOfType<mlir::IntegerAttr>("element_count");
            staticCount = attr.getInt();
            return true;
        }
        if (name == "vyoma.tabulate") {
            if (auto attr = defOp->getAttrOfType<mlir::IntegerAttr>("element_count")) {
                staticCount = attr.getInt();
                return true;
            }
        }
        if (name == "vyoma.timegrid") {
            if (defOp->getNumOperands() == 3) {
                mlir::Value s = defOp->getOperand(0);
                mlir::Value e = defOp->getOperand(1);
                mlir::Value d = defOp->getOperand(2);
                mlir::FloatAttr sAttr, eAttr, dAttr;
                if (mlir::matchPattern(s, mlir::m_Constant(&sAttr)) &&
                    mlir::matchPattern(e, mlir::m_Constant(&eAttr)) &&
                    mlir::matchPattern(d, mlir::m_Constant(&dAttr)) &&
                    dAttr.getValueAsDouble() > 0.0) {
                    double span = eAttr.getValueAsDouble() - sAttr.getValueAsDouble();
                    int64_t steps = static_cast<int64_t>(span / dAttr.getValueAsDouble()) + 1;
                    if (steps > 0) {
                        staticCount = steps;
                        return true;
                    }
                } else {
                    // Dynamic timegrid calculation
                    mlir::Value span = rewriter.create<mlir::arith::SubFOp>(loc, e, s);
                    mlir::Value stepsF = rewriter.create<mlir::arith::DivFOp>(loc, span, d);
                    mlir::Value stepsI = rewriter.create<mlir::arith::FPToSIOp>(
                        loc, rewriter.getI64Type(), stepsF);
                    mlir::Value oneI = rewriter.create<mlir::arith::ConstantIntOp>(loc, 1, 64);
                    mlir::Value totalI = rewriter.create<mlir::arith::AddIOp>(loc, stepsI, oneI);
                    dynamicCount = rewriter.create<mlir::arith::IndexCastOp>(
                        loc, rewriter.getIndexType(), totalI);
                    return true;
                }
            }
        }
        if (defOp->hasAttr("sats")) {
            auto attr = defOp->getAttrOfType<mlir::IntegerAttr>("sats");
            staticCount = attr.getInt();
            return true;
        }
    }

    // Collection size cannot be determined: do NOT invent fallback sizes
    return false;
}

struct PerAxisTabulationPattern : public mlir::RewritePattern {
    explicit PerAxisTabulationPattern(mlir::MLIRContext* context)
        : RewritePattern("vyoma.sweep", /*benefit=*/1, context) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* sweepOp,
                                        mlir::PatternRewriter& rewriter) const override {
        if (sweepOp->getName().getStringRef() != "vyoma.sweep")
            return mlir::failure();
        if (sweepOp->getNumRegions() != 1 || sweepOp->getRegion(0).empty())
            return mlir::failure();

        mlir::Block& body = sweepOp->getRegion(0).front();
        if (body.getNumArguments() < 2) {
            // Need at least 2 axes for tabulation across sweep dimensions
            return mlir::failure();
        }

        // Determine outermost axis from schedule_order or default to 0
        int64_t outermostAxis = 0;
        if (auto orderAttr = sweepOp->getAttrOfType<mlir::ArrayAttr>("schedule_order")) {
            if (!orderAttr.empty()) {
                outermostAxis = mlir::cast<mlir::IntegerAttr>(orderAttr[0]).getInt();
            }
        }

        // Map values to their axis dependency (-2: invariant, >= 0: single axis, -1: multi-axis/unknown)
        llvm::DenseMap<mlir::Value, int> valueAxisMap;
        for (unsigned i = 0; i < body.getNumArguments(); ++i) {
            valueAxisMap[body.getArgument(i)] = static_cast<int>(i);
        }

        // Buffer cache to deduplicate identical tabulation operations across the same axis
        // Key: (opName, axisArg)
        llvm::DenseMap<std::pair<llvm::StringRef, mlir::Value>, mlir::Value> tabulatedBuffers;

        bool changed = false;

        // Traverse body and tabulate candidate ops
        for (auto it = body.begin(); it != body.end();) {
            mlir::Operation& op = *it++;
            if (op.hasTrait<mlir::OpTrait::IsTerminator>())
                continue;

            int singleAxis = -1;
            bool validSingleAxis = true;

            for (mlir::Value operand : op.getOperands()) {
                if (isDefinedOutsideSweep(operand, sweepOp)) {
                    continue; // Invariant operand
                }
                auto itVal = valueAxisMap.find(operand);
                if (itVal != valueAxisMap.end() && itVal->second >= 0) {
                    if (singleAxis == -1) {
                        singleAxis = itVal->second;
                    } else if (singleAxis != itVal->second) {
                        validSingleAxis = false;
                        break;
                    }
                } else {
                    validSingleAxis = false;
                    break;
                }
            }

            if (validSingleAxis && singleAxis >= 0) {
                // Record axis for results
                for (mlir::Value res : op.getResults()) {
                    valueAxisMap[res] = singleAxis;
                }

                // Check if this candidate is an inner axis suitable for tabulation
                if (singleAxis != outermostAxis && isTabulationCandidate(&op)) {
                    if (singleAxis >= static_cast<int>(sweepOp->getNumOperands()) ||
                        singleAxis >= static_cast<int>(body.getNumArguments())) {
                        continue;
                    }

                    mlir::Location loc = op.getLoc();
                    mlir::Value axisArg = body.getArgument(singleAxis);
                    mlir::Value sweepColl = sweepOp->getOperand(singleAxis);

                    llvm::StringRef opName = op.getName().getStringRef();
                    auto cacheKey = std::make_pair(opName, axisArg);
                    mlir::Value buf = nullptr;

                    auto itBuf = tabulatedBuffers.find(cacheKey);
                    int64_t staticCount = -1;
                    if (itBuf != tabulatedBuffers.end()) {
                        mlir::Value candidateBuf = itBuf->second;
                        if (mlir::Operation* tabOp = candidateBuf.getDefiningOp()) {
                            bool operandsMatch = true;
                            llvm::SmallVector<mlir::Value, 4> curExtra;
                            for (mlir::Value operand : op.getOperands()) {
                                if (operand != axisArg && isDefinedOutsideSweep(operand, sweepOp)) {
                                    curExtra.push_back(operand);
                                }
                            }
                            // tabOp operands: sweepColl, (optional dynamicCount), extra operands...
                            unsigned tabOpExtraStart = 1;
                            if (tabOp->getNumOperands() > 1 && tabOp->getOperand(1).getType().isIndex()) {
                                tabOpExtraStart = 2;
                            }
                            if (tabOp->getNumOperands() - tabOpExtraStart == curExtra.size()) {
                                for (size_t k = 0; k < curExtra.size(); ++k) {
                                    if (tabOp->getOperand(tabOpExtraStart + k) != curExtra[k]) {
                                        operandsMatch = false;
                                        break;
                                    }
                                }
                            } else {
                                operandsMatch = false;
                            }

                            if (operandsMatch) {
                                buf = candidateBuf;
                                if (auto countAttr = tabOp->getAttrOfType<mlir::IntegerAttr>("element_count")) {
                                    staticCount = countAttr.getInt();
                                }
                            }
                        }
                    } else {
                        rewriter.setInsertionPoint(sweepOp);

                        mlir::Value dynamicCount = nullptr;
                        if (!deriveCollectionSize(loc, sweepColl, rewriter, staticCount, dynamicCount)) {
                            continue;
                        }

                        mlir::Type bufTy = mlir::OpaqueType::get(
                            rewriter.getStringAttr("vyoma"), "tabulation_buffer");
                        mlir::OperationState tabState(loc, "vyoma.tabulate");
                        tabState.addOperands({sweepColl});
                        if (dynamicCount) {
                            tabState.addOperands({dynamicCount});
                        }
                        for (mlir::Value operand : op.getOperands()) {
                            if (operand != axisArg && isDefinedOutsideSweep(operand, sweepOp)) {
                                tabState.addOperands({operand});
                            }
                        }
                        tabState.addTypes({bufTy});
                        tabState.addAttribute("axis_index", rewriter.getI64IntegerAttr(singleAxis));
                        tabState.addAttribute("tabulated_op", rewriter.getStringAttr(opName));
                        if (staticCount > 0) {
                            tabState.addAttribute("element_count", rewriter.getI64IntegerAttr(staticCount));
                        }
                        // Preserve any op-specific attributes (such as ecc_class, solver_mode)
                        for (auto namedAttr : op.getAttrs()) {
                            if (!tabState.attributes.get(namedAttr.getName())) {
                                tabState.addAttribute(namedAttr.getName(), namedAttr.getValue());
                            }
                        }

                        buf = rewriter.create(tabState)->getResult(0);
                        tabulatedBuffers[cacheKey] = buf;
                    }

                    // Replace candidate op with validated lookup in sweep body
                    rewriter.setInsertionPoint(&op);
                    mlir::OperationState lookupState(loc, "vyoma.lookup");
                    lookupState.addOperands({buf, axisArg});
                    lookupState.addTypes(op.getResultTypes());
                    lookupState.addAttribute("bounds_check", rewriter.getUnitAttr());
                    if (staticCount > 0) {
                        lookupState.addAttribute("upper_bound", rewriter.getI64IntegerAttr(staticCount));
                    }

                    mlir::Value lookupVal = rewriter.create(lookupState)->getResult(0);
                    valueAxisMap[lookupVal] = singleAxis;
                    rewriter.replaceOp(&op, lookupVal);
                    changed = true;
                }
            }
        }

        return changed ? mlir::success() : mlir::failure();
    }
};

struct PerAxisTabulationPass
    : public mlir::PassWrapper<PerAxisTabulationPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(PerAxisTabulationPass)

    llvm::StringRef getArgument() const override { return "vyoma-tabulate"; }
    llvm::StringRef getDescription() const override {
        return "O2: Per-axis pre-computation and tabulation buffer lookup with genuine bound derivation";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        populatePerAxisTabulationPatterns(patterns);
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

void populatePerAxisTabulationPatterns(mlir::RewritePatternSet& patterns) {
    patterns.add<PerAxisTabulationPattern>(patterns.getContext());
}

std::unique_ptr<mlir::Pass> createPerAxisTabulationPass() {
    return std::make_unique<PerAxisTabulationPass>();
}

} // namespace vyoma::opt
