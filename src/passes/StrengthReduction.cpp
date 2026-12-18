#include "Passes.h"
#include "dialect/VyomaDialect.h"

#include <cmath>
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/Matchers.h"
#include "mlir/Interfaces/FunctionInterfaces.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"
#include "llvm/Support/MathExtras.h"

namespace vyoma::opt {

namespace {

using FP = mlir::arith::CmpFPredicate;

bool isOpNamed(mlir::Value v, llvm::StringRef name) {
    if (!v) return false;
    mlir::Operation* d = v.getDefiningOp();
    return d && d->getName().getStringRef() == name;
}

bool isVectorType(mlir::Type ty) {
    if (!ty) return false;
    if (mlir::isa<mlir::VectorType>(ty)) return true;
    if (auto o = mlir::dyn_cast<mlir::OpaqueType>(ty)) {
        return o.getTypeData().starts_with("vector<");
    }
    return false;
}

mlir::Value emitVecSub(mlir::PatternRewriter& rewriter, mlir::Location loc,
                       mlir::Value a, mlir::Value b) {
    if (mlir::isa<mlir::VectorType>(a.getType())) {
        return rewriter.create<mlir::arith::SubFOp>(loc, a, b);
    }
    auto emptyNames = rewriter.getArrayAttr({rewriter.getStringAttr(""), rewriter.getStringAttr("")});
    mlir::OperationState state(loc, "vyoma.call");
    state.addTypes(a.getType());
    state.addOperands({a, b});
    state.addAttribute("callee", rewriter.getStringAttr("vec_sub"));
    state.addAttribute("arg_names", emptyNames);
    return rewriter.create(state)->getResult(0);
}

mlir::Value emitVecDot(mlir::PatternRewriter& rewriter, mlir::Location loc,
                       mlir::Value a, mlir::Value b) {
    if (auto vecTy = mlir::dyn_cast<mlir::VectorType>(a.getType())) {
        mlir::Value mul = rewriter.create<mlir::arith::MulFOp>(loc, a, b);
        mlir::Value c0 = rewriter.create<mlir::vector::ExtractOp>(loc, mul, 0);
        mlir::Value c1 = rewriter.create<mlir::vector::ExtractOp>(loc, mul, 1);
        mlir::Value c2 = rewriter.create<mlir::vector::ExtractOp>(loc, mul, 2);
        mlir::Value s01 = rewriter.create<mlir::arith::AddFOp>(loc, c0, c1);
        return rewriter.create<mlir::arith::AddFOp>(loc, s01, c2);
    }
    auto emptyNames = rewriter.getArrayAttr({rewriter.getStringAttr(""), rewriter.getStringAttr("")});
    mlir::OperationState state(loc, "vyoma.call");
    state.addTypes(rewriter.getF64Type());
    state.addOperands({a, b});
    state.addAttribute("callee", rewriter.getStringAttr("vec_dot"));
    state.addAttribute("arg_names", emptyNames);
    return rewriter.create(state)->getResult(0);
}

void resolveStationVectors(mlir::PatternRewriter& rewriter, mlir::Location loc,
                           mlir::Value satPos, mlir::Value stn,
                           mlir::ValueRange extraOperands,
                           mlir::Value& outStnPos, mlir::Value& outStnUp) {
    if (!extraOperands.empty() && isVectorType(extraOperands[0].getType())) {
        outStnPos = stn;
        outStnUp = extraOperands[0];
        return;
    }

    mlir::OperationState posState(loc, "vyoma.station_position");
    posState.addOperands({stn});
    posState.addTypes({satPos.getType()});
    outStnPos = rewriter.create(posState)->getResult(0);

    mlir::OperationState upState(loc, "vyoma.station_up_vector");
    upState.addOperands({stn});
    upState.addTypes({satPos.getType()});
    outStnUp = rewriter.create(upState)->getResult(0);
}

mlir::Value emitQuadraticComparison(mlir::PatternRewriter& rewriter, mlir::Location loc,
                                   mlir::Value satPos, mlir::Value stnPos, mlir::Value stnUp,
                                   double sinM, FP normPred) {
    const double pi_2 = llvm::numbers::pi / 2.0;

    // Handle out-of-range thresholds beyond physical boundaries [-pi/2, pi/2]
    if (sinM > 1.0) {
        bool alwaysTrue = (normPred == FP::OLT || normPred == FP::OLE);
        return rewriter.create<mlir::arith::ConstantIntOp>(loc, alwaysTrue ? 1 : 0, 1);
    }
    if (sinM < -1.0) {
        bool alwaysTrue = (normPred == FP::OGT || normPred == FP::OGE);
        return rewriter.create<mlir::arith::ConstantIntOp>(loc, alwaysTrue ? 1 : 0, 1);
    }

    // Full quadratic dot-product reduction:
    // d = sat_ecef - stn_ecef
    // d2 = d . d  (squared distance; eliminates sqrt and division)
    // x = d . stn_up
    // x2 = x * x
    // rhs = sin^2(m) * d2
    mlir::Value diff = emitVecSub(rewriter, loc, satPos, stnPos);
    mlir::Value d2 = emitVecDot(rewriter, loc, diff, diff);
    mlir::Value x = emitVecDot(rewriter, loc, diff, stnUp);
    mlir::Value x2 = rewriter.create<mlir::arith::MulFOp>(loc, x, x);

    const double sin2M = sinM * sinM;
    mlir::Value sin2Val = rewriter.create<mlir::arith::ConstantFloatOp>(
        loc, rewriter.getF64Type(), llvm::APFloat(sin2M));
    mlir::Value zeroF = rewriter.create<mlir::arith::ConstantFloatOp>(
        loc, rewriter.getF64Type(), llvm::APFloat(0.0));
    mlir::Value rhs = rewriter.create<mlir::arith::MulFOp>(loc, sin2Val, d2);

    // Non-degenerate distance check (satellite cannot be at the station)
    mlir::Value d2Valid = rewriter.create<mlir::arith::CmpFOp>(
        loc, FP::OGT, d2, zeroF);

    const bool isGreater = (normPred == FP::OGT || normPred == FP::OGE);
    const bool isStrict = (normPred == FP::OGT || normPred == FP::OLT);

    mlir::Value coreCond;
    if (isGreater) {
        if (sinM >= 0.0) {
            FP signP = isStrict ? FP::OGT : FP::OGE;
            FP quadP = isStrict ? FP::OGT : FP::OGE;
            mlir::Value cSign = rewriter.create<mlir::arith::CmpFOp>(loc, signP, x, zeroF);
            mlir::Value cQuad = rewriter.create<mlir::arith::CmpFOp>(loc, quadP, x2, rhs);
            coreCond = rewriter.create<mlir::arith::AndIOp>(loc, cSign, cQuad);
        } else {
            // Predicate inversion: for negative threshold, squaring flips comparison to x2 <= rhs
            FP signP = FP::OGE;
            FP quadP = isStrict ? FP::OLT : FP::OLE;
            mlir::Value cSign = rewriter.create<mlir::arith::CmpFOp>(loc, signP, x, zeroF);
            mlir::Value cQuad = rewriter.create<mlir::arith::CmpFOp>(loc, quadP, x2, rhs);
            coreCond = rewriter.create<mlir::arith::OrIOp>(loc, cSign, cQuad);
        }
    } else {
        if (sinM >= 0.0) {
            // Strict: x == 0 is elevation 0, which is not below a 0 mask.
            FP signP = isStrict ? FP::OLT : FP::OLE;
            FP quadP = isStrict ? FP::OLT : FP::OLE;
            mlir::Value cSign = rewriter.create<mlir::arith::CmpFOp>(loc, signP, x, zeroF);
            mlir::Value cQuad = rewriter.create<mlir::arith::CmpFOp>(loc, quadP, x2, rhs);
            coreCond = rewriter.create<mlir::arith::OrIOp>(loc, cSign, cQuad);
        } else {
            // Predicate inversion: for negative threshold, squaring flips comparison to x2 >= rhs
            FP signP = isStrict ? FP::OLT : FP::OLE;
            FP quadP = isStrict ? FP::OGT : FP::OGE;
            mlir::Value cSign = rewriter.create<mlir::arith::CmpFOp>(loc, signP, x, zeroF);
            mlir::Value cQuad = rewriter.create<mlir::arith::CmpFOp>(loc, quadP, x2, rhs);
            coreCond = rewriter.create<mlir::arith::AndIOp>(loc, cSign, cQuad);
        }
    }

    auto result = rewriter.create<mlir::arith::AndIOp>(loc, d2Valid, coreCond);
    // Preserve the geometric provenance needed by the subsequent skip pass.
    // These values remain live in the quadratic predicate; the false path can
    // reuse them to bound time to visibility without repeating propagation.
    if (normPred == FP::OGE) {
        result->setAttr("visibility_min_el", rewriter.getF64FloatAttr(std::asin(sinM)));
        x.getDefiningOp()->setAttr("visibility_vertical", rewriter.getUnitAttr());
        d2.getDefiningOp()->setAttr("visibility_range2", rewriter.getUnitAttr());
    }
    return result;
}

// Resolves a loaded value back to its defining store within the same block
static mlir::Value resolveDefiningValue(mlir::Value v) {
    if (!v) return v;
    if (auto loadOp = v.getDefiningOp<mlir::memref::LoadOp>()) {
        mlir::Value mem = loadOp.getMemref();
        for (mlir::Operation* cur = loadOp->getPrevNode(); cur; cur = cur->getPrevNode()) {
            if (auto storeOp = mlir::dyn_cast<mlir::memref::StoreOp>(cur)) {
                if (storeOp.getMemref() == mem) {
                    return storeOp.getValueToStore();
                }
                continue;
            }
            // A nested region (scf.if, loop) or any other op that may write the
            // memref (a call taking it, a copy) makes the last store unknown.
            bool mayWrite = false;
            for (mlir::Value operand : cur->getOperands())
                if (operand == mem && !mlir::isa<mlir::memref::LoadOp>(cur)) mayWrite = true;
            if (cur->getNumRegions() > 0) {
                cur->walk([&](mlir::Operation* nested) {
                    for (mlir::Value operand : nested->getOperands())
                        if (operand == mem && !mlir::isa<mlir::memref::LoadOp>(nested)) mayWrite = true;
                });
            }
            if (mayWrite) return v;
        }
    }
    return v;
}

// O4: Full Elevation Strength Reduction Pattern
struct ElevationStrengthReductionPattern : public mlir::OpRewritePattern<mlir::arith::CmpFOp> {
    using OpRewritePattern<mlir::arith::CmpFOp>::OpRewritePattern;

    mlir::LogicalResult matchAndRewrite(mlir::arith::CmpFOp cmp,
                                        mlir::PatternRewriter& rewriter) const override {
        FP pred = cmp.getPredicate();

        mlir::Value lhs = resolveDefiningValue(cmp.getLhs());
        mlir::Value rhs = resolveDefiningValue(cmp.getRhs());

        const bool lhsIsElev = isOpNamed(lhs, "vyoma.elevation");
        const bool rhsIsElev = isOpNamed(rhs, "vyoma.elevation");
        const bool lhsIsSinEl = isOpNamed(lhs, "vyoma.sin_elevation");
        const bool rhsIsSinEl = isOpNamed(rhs, "vyoma.sin_elevation");

        const bool lhsIsTarget = lhsIsElev || lhsIsSinEl;
        const bool rhsIsTarget = rhsIsElev || rhsIsSinEl;
        if (lhsIsTarget == rhsIsTarget) return mlir::failure();

        mlir::Operation* elev = (lhsIsTarget ? lhs : rhs).getDefiningOp();
        mlir::Value mask = lhsIsTarget ? rhs : lhs;
        if (elev->getNumResults() != 1 || elev->getNumOperands() < 2)
            return mlir::failure();

        mlir::FloatAttr maskAttr;
        if (!mlir::matchPattern(mask, mlir::m_Constant(&maskAttr))) return mlir::failure();
        double maskVal = maskAttr.getValueAsDouble();

        // Normalize predicate so elevation expression is on LHS
        FP normPred = pred;
        if (!lhsIsTarget) {
            switch (pred) {
                case FP::OGT: normPred = FP::OLT; break;
                case FP::OGE: normPred = FP::OLE; break;
                case FP::OLT: normPred = FP::OGT; break;
                case FP::OLE: normPred = FP::OGE; break;
                case FP::UGT: normPred = FP::ULT; break;
                case FP::UGE: normPred = FP::ULE; break;
                case FP::ULT: normPred = FP::UGT; break;
                case FP::ULE: normPred = FP::UGE; break;
                default: return mlir::failure();
            }
        }

        switch (normPred) {
            case FP::OGT:
            case FP::OGE:
            case FP::OLT:
            case FP::OLE:
                break;
            default:
                return mlir::failure();
        }

        const bool isSinEl = lhsIsSinEl || rhsIsSinEl;
        mlir::Location loc = cmp.getLoc();

        if (!isSinEl && std::abs(maskVal) > llvm::numbers::pi / 2.0) {
            bool alwaysTrue = (maskVal > 0.0) ? (normPred == FP::OLT || normPred == FP::OLE)
                                              : (normPred == FP::OGT || normPred == FP::OGE);
            mlir::Value res = rewriter.create<mlir::arith::ConstantIntOp>(loc, alwaysTrue ? 1 : 0, 1);
            rewriter.replaceOp(cmp, res);
            if (elev->use_empty()) rewriter.eraseOp(elev);
            return mlir::success();
        }

        const double sinM = isSinEl ? maskVal : std::sin(maskVal);
        mlir::Value satPos = elev->getOperand(0);
        mlir::Value stn = elev->getOperand(1);
        mlir::ValueRange extra = elev->getNumOperands() > 2 ? elev->getOperands().drop_front(2) : mlir::ValueRange{};

        mlir::Value stnPos, stnUp;
        resolveStationVectors(rewriter, loc, satPos, stn, extra, stnPos, stnUp);

        mlir::Value res = emitQuadraticComparison(rewriter, loc, satPos, stnPos, stnUp, sinM, normPred);
        rewriter.replaceOp(cmp, res);

        if (elev->use_empty()) rewriter.eraseOp(elev);
        return mlir::success();
    }
};

// O4: Line of Sight (has_los) Strength Reduction Pattern
struct HasLosStrengthReductionPattern : public mlir::OpRewritePattern<vyoma::dialect::HasLosOp> {
    explicit HasLosStrengthReductionPattern(mlir::MLIRContext* context)
        : OpRewritePattern<vyoma::dialect::HasLosOp>(context, /*benefit=*/2) {}

    mlir::LogicalResult matchAndRewrite(vyoma::dialect::HasLosOp op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getNumResults() != 1 || op->getNumOperands() < 2)
            return mlir::failure();

        mlir::Location loc = op->getLoc();
        mlir::Value satPos = op->getOperand(0);
        mlir::Value stn = op->getOperand(1);

        // Resolve min_elevation mask:
        double minEl = 10.0 * llvm::numbers::pi / 180.0; // Default 10 deg
        bool foundMask = false;
        if (auto elAttr = op->getAttrOfType<mlir::FloatAttr>("min_elevation")) {
            minEl = elAttr.getValueAsDouble();
            foundMask = true;
        } else if (auto elAttr = op->getAttrOfType<mlir::FloatAttr>("threshold")) {
            minEl = elAttr.getValueAsDouble();
            foundMask = true;
        }

        if (!foundMask) {
            if (mlir::Operation* defOp = stn.getDefiningOp()) {
                if (auto names = defOp->getAttrOfType<mlir::ArrayAttr>("arg_names")) {
                    for (unsigned i = 0; i < names.size() && i < defOp->getNumOperands(); ++i) {
                        auto strAttr = mlir::dyn_cast<mlir::StringAttr>(names[i]);
                        if (strAttr && strAttr.getValue() == "min_elevation") {
                            mlir::FloatAttr fAttr;
                            if (mlir::matchPattern(defOp->getOperand(i), mlir::m_Constant(&fAttr))) {
                                minEl = fAttr.getValueAsDouble();
                                foundMask = true;
                            }
                            break;
                        }
                    }
                }
            }
        }

        // Without a mask known at compile time, the generic lowering reads the
        // station's min_elevation field at run time; do not guess one here.
        if (!foundMask)
            return mlir::failure();
        // A mask written after construction (s.min_elevation = ...) is not the
        // constructor's value: if any station's mask is written in this
        // function, leave has_los to the generic lowering.
        bool maskWritten = false;
        if (mlir::Operation* scope = op->getParentOfType<mlir::FunctionOpInterface>()) {
            scope->walk([&](mlir::Operation* nested) {
                if (nested->getName().getStringRef() != "vyoma.set_field") return;
                auto field = nested->getAttrOfType<mlir::StringAttr>("field");
                if (!field || field.getValue() == "min_elevation") maskWritten = true;
            });
        }
        if (maskWritten)
            return mlir::failure();

        // Validate domain bounds [0, pi/2]: a negative mask also needs the
        // Earth-occlusion test of the generic lowering.
        if (minEl < 0.0 || minEl > llvm::numbers::pi / 2.0)
            return mlir::failure();

        mlir::ValueRange extra = op->getNumOperands() > 2 ? op->getOperands().drop_front(2) : mlir::ValueRange{};
        mlir::Value stnPos, stnUp;
        resolveStationVectors(rewriter, loc, satPos, stn, extra, stnPos, stnUp);

        const double sinM = std::sin(minEl);
        mlir::Value res = emitQuadraticComparison(rewriter, loc, satPos, stnPos, stnUp, sinM, FP::OGE);
        rewriter.replaceOp(op, res);
        return mlir::success();
    }
};

struct ElevationStrengthReductionPass
    : public mlir::PassWrapper<ElevationStrengthReductionPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(ElevationStrengthReductionPass)

    llvm::StringRef getArgument() const override { return "vyoma-strength-reduce"; }
    llvm::StringRef getDescription() const override {
        return "O4: Elevation strength reduction (quadratic dot-product & boundary handling)";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();
        mlir::RewritePatternSet patterns(&getContext());
        populateElevationStrengthReductionPatterns(patterns);
        if (mlir::failed(mlir::applyPatternsGreedily(module, std::move(patterns)))) {
            signalPassFailure();
        }
    }
};

} // namespace

void populateElevationStrengthReductionPatterns(mlir::RewritePatternSet& patterns) {
    patterns.add<ElevationStrengthReductionPattern, HasLosStrengthReductionPattern>(patterns.getContext());
}

std::unique_ptr<mlir::Pass> createElevationStrengthReductionPass() {
    return std::make_unique<ElevationStrengthReductionPass>();
}

} // namespace vyoma::opt
