#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Math/IR/Math.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/Matchers.h"
#include "mlir/IR/IRMapping.h"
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
        if (name == "vyoma.cast" && defOp->getNumOperands() == 1) {
            return deriveCollectionSize(loc, defOp->getOperand(0), rewriter,
                                        staticCount, dynamicCount);
        }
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
                    // Step count floor(span/step + eps) + 1: eps keeps an end point that rounding puts just below
                    // a whole step. Same formula as the sweep loop (SweepToLoops): 4 ulp of the larger epoch, in
                    // steps, plus 1e-9.
                    double scale = std::max(std::fabs(sAttr.getValueAsDouble()), std::fabs(eAttr.getValueAsDouble()));
                    double eps = 4.0 * std::numeric_limits<double>::epsilon() * scale / dAttr.getValueAsDouble() + 1e-9;
                    int64_t steps = static_cast<int64_t>(std::floor(span / dAttr.getValueAsDouble() + eps)) + 1;
                    if (steps > 0) {
                        staticCount = steps;
                        return true;
                    }
                } else {
                    // Dynamic timegrid calculation
                    mlir::Value span = rewriter.create<mlir::arith::SubFOp>(loc, e, s);
                    mlir::Value stepsRaw = rewriter.create<mlir::arith::DivFOp>(loc, span, d);
                    mlir::Value scale = rewriter.create<mlir::arith::MaximumFOp>(loc,
                        rewriter.create<mlir::math::AbsFOp>(loc, s),
                        rewriter.create<mlir::math::AbsFOp>(loc, e));
                    mlir::Value epsilon = rewriter.create<mlir::arith::AddFOp>(loc,
                        rewriter.create<mlir::arith::DivFOp>(loc,
                            rewriter.create<mlir::arith::MulFOp>(loc, scale,
                                rewriter.create<mlir::arith::ConstantFloatOp>(loc, rewriter.getF64Type(),
                                    llvm::APFloat(4.0 * std::numeric_limits<double>::epsilon()))),
                            d),
                        rewriter.create<mlir::arith::ConstantFloatOp>(
                            loc, rewriter.getF64Type(), llvm::APFloat(1e-9)));
                    mlir::Value stepsPadded = rewriter.create<mlir::arith::AddFOp>(loc, stepsRaw, epsilon);
                    mlir::Value stepsFloor = rewriter.create<mlir::math::FloorOp>(loc, rewriter.getF64Type(), stepsPadded);
                    mlir::Value stepsI = rewriter.create<mlir::arith::FPToSIOp>(
                        loc, rewriter.getI64Type(), stepsFloor);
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
                    llvm::SmallVector<mlir::Value, 4> captures;
                    llvm::DenseMap<mlir::Value, unsigned> captureIndices;
                    bool directlyRepresentable = true;
                    for (mlir::Value operand : op.getOperands()) {
                        if (operand == axisArg) continue;
                        if (!isDefinedOutsideSweep(operand, sweepOp)) {
                            directlyRepresentable = false;
                            break;
                        }
                        auto inserted = captureIndices.try_emplace(
                            operand, static_cast<unsigned>(captures.size()));
                        if (inserted.second) captures.push_back(operand);
                    }
                    if (!directlyRepresentable) continue;

                    int64_t staticCount = -1;
                    mlir::Value dynamicCount = nullptr;
                    rewriter.setInsertionPoint(sweepOp);
                    if (!deriveCollectionSize(loc, sweepColl, rewriter, staticCount, dynamicCount) ||
                        (!dynamicCount && staticCount <= 0)) {
                        continue;
                    }

                    mlir::Type bufTy = mlir::OpaqueType::get(
                        rewriter.getStringAttr("vyoma"), "tabulation_buffer");
                    mlir::OperationState tabState(loc, "vyoma.tabulate");
                    tabState.addOperands({sweepColl});
                    if (dynamicCount) tabState.addOperands({dynamicCount});
                    tabState.addOperands(captures);
                    tabState.addTypes({bufTy});
                    tabState.addAttribute("axis_index", rewriter.getI64IntegerAttr(singleAxis));
                    tabState.addAttribute("tabulated_op", rewriter.getStringAttr(opName));
                    if (dynamicCount) tabState.addAttribute("has_dynamic_count", rewriter.getUnitAttr());
                    if (singleAxis >= sweepOp->getAttrOfType<mlir::IntegerAttr>("n_axes").getInt())
                        tabState.addAttribute("time_axis", rewriter.getUnitAttr());
                    if (staticCount > 0) {
                        tabState.addAttribute("element_count", rewriter.getI64IntegerAttr(staticCount));
                    }
                    for (auto namedAttr : op.getAttrs()) {
                        if (!tabState.attributes.get(namedAttr.getName())) {
                            tabState.addAttribute(namedAttr.getName(), namedAttr.getValue());
                        }
                    }

                    tabState.addRegion();
                    mlir::Operation* tabOp = rewriter.create(tabState);
                    mlir::Block* tabBlock = new mlir::Block();
                    tabOp->getRegion(0).push_back(tabBlock);
                    tabBlock->addArgument(axisArg.getType(), loc);
                    for (mlir::Value capture : captures)
                        tabBlock->addArgument(capture.getType(), loc);

                    mlir::IRMapping mapping;
                    mapping.map(axisArg, tabBlock->getArgument(0));
                    for (unsigned i = 0; i < captures.size(); ++i)
                        mapping.map(captures[i], tabBlock->getArgument(i + 1));
                    rewriter.setInsertionPointToEnd(tabBlock);
                    rewriter.clone(op, mapping);
                    mlir::Value tabulatedValue = mapping.lookup(op.getResult(0));
                    rewriter.create<vyoma::dialect::TabulateYieldOp>(loc, tabulatedValue);
                    mlir::Value buf = tabOp->getResult(0);

                    // Replace candidate op with validated lookup in sweep body
                    rewriter.setInsertionPoint(&op);
                    mlir::OperationState lookupState(loc, "vyoma.lookup");
                    lookupState.addOperands({buf, axisArg});
                    lookupState.addTypes(op.getResultTypes());
                    lookupState.addAttribute("bounds_check", rewriter.getUnitAttr());
                    if (staticCount > 0) {
                        lookupState.addAttribute("upper_bound", rewriter.getI64IntegerAttr(staticCount));
                    }
                    // Keep the replaced op's loop level, so SweepToLoops places the lookup
                    // where its users expect it.
                    if (auto level = op.getAttr("schedule_level"))
                        lookupState.addAttribute("schedule_level", level);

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

    void getDependentDialects(mlir::DialectRegistry& registry) const override {
        registry.insert<mlir::math::MathDialect>();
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
