// Visibility pruning pass (vyoma-visibility-prune). Matches elevation
// comparisons (`elevation(...) >= mask`, also sin_elevation and the mirrored
// `<=` form) and has_line_of_sight calls inside sweeps. For every satellite and
// station pair it proves, from constant Keplerian elements and station fields,
// that the satellite can never rise above the mask (a cone test on the orbit's
// latitude band and minimum range), then replaces the predicate with false and
// removes the dead guard. Safe because the bounds hold for every epoch and the
// pass gives up on any mutation, opaque call or escaping store.

#include "Passes.h"
#include "VisibilityAnalysis.h"
#include "lowering/kernels.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

namespace vyoma::opt {
namespace {
using namespace mlir;
using namespace vyoma::dialect;
using namespace visibility;

// Recognize both frontend propagation and its O3 preparation/evaluation split.
// Only the known ECI->ECEF rotation preserves the orbital latitude bound.
Value satelliteOf(Value position) {
    auto rotate = position.getDefiningOp<RotateOp>();
    if (!rotate || !rotate.getMatrix().getDefiningOp<FrameMatrixOp>()) return {};
    Value inertial = rotate.getVector();
    if (auto position = inertial.getDefiningOp<SatPositionOp>())
        return position.getSatellite();
    if (auto eval = inertial.getDefiningOp<OrbitEvalOp>())
        if (auto prep = eval.getPrep().getDefiningOp<OrbitPrepOp>())
            return prep.getSatellite();
    return {};
}

// True only when this satellite can never reach elevation asin(sinMask) above
// this station. Any non-constant or out-of-range field returns false.
bool pairInvisible(Value satellite, Value station, double sinMask) {
    Value orbit = field(satellite, "orbit");
    auto call = orbit ? orbit.getDefiningOp<CallOp>() : CallOp();
    if (!call || call.getCallee() != "Keplerian") return false;
    double a, e, inclination, latitude, longitude, altitude;
    if (!constant(field(orbit, "a"), a) || !constant(field(orbit, "e"), e) ||
        !constant(field(orbit, "i"), inclination) ||
        !constant(field(station, "latitude"), latitude) ||
        !constant(field(station, "longitude"), longitude) ||
        !constant(field(station, "altitude"), altitude)) return false;
    if (a <= 0.0 || e < 0.0 || e >= 1.0 || inclination < 0.0 || inclination > lowering::PI ||
        std::abs(latitude) > lowering::PI / 2.0 || std::abs(longitude) > lowering::PI)
        return false;

    // Farthest orbit radius, and closest possible satellite-station distance.
    const double apogee = a * (1.0 + e);
    const double stationRadiusBound = lowering::WGS84_A + std::abs(altitude);
    const double minRange = a * (1.0 - e) - stationRadiusBound;
    if (!std::isfinite(apogee) || !std::isfinite(minRange) || minRange <= 0.0) return false;

    // beta is the maximum geocentric orbital latitude, including retrograde
    // orbits. Earth rotation about z does not change it. Station latitude is
    // GEODETIC: it is the latitude of its local up vector, not its radius.
    const double beta = std::asin(std::abs(std::sin(inclination)));
    const double separation = std::max(0.0, std::abs(latitude) - beta);
    const double sinLat = std::sin(latitude);
    const double upDotStation = lowering::WGS84_A *
        std::sqrt(1.0 - lowering::WGS84_E2 * sinLat * sinLat) + altitude;
    const double maxVertical = apogee * std::cos(separation) - upDotStation;

    // For every epoch: up.(sat-station) <= maxVertical and |sat-station|
    // >= minRange. With a nonnegative mask, visibility would require
    // up.(sat-station) >= sin(mask)*|sat-station| >= sin(mask)*minRange.
    // A strict gap proves impossibility. The horizon case is sinMask == 0.
    // The ellipse radius/latitude bounds hold for any finite eccentric anomaly,
    // independently of Newton convergence; no trajectory sampling is involved.
    const double margin = std::max(1e-3, 1e-10 * (apogee + stationRadiusBound));
    return std::isfinite(maxVertical) && maxVertical + margin < sinMask * minRange;
}

// Applies pairInvisible to every satellite and station the sweep can bind.
bool alwaysInvisible(Value position, Value station, Operation* sweep, double sinMask) {
    if (!std::isfinite(sinMask) || sinMask < 0.0 || sinMask > 1.0) return false;
    Value satellite = satelliteOf(position);
    SmallVector<Value> satellites, stations;
    if (!objects(satellite, sweep, satellites) || !objects(station, sweep, stations)) return false;
    // A mixed collection must retain its guard if even one pair might be visible.
    for (Value sat : satellites)
        for (Value stn : stations)
            if (!pairInvisible(sat, stn, sinMask)) return false;
    return !satellites.empty() && !stations.empty();
}

// elevation(pos, stn) >= mask (or mask <= elevation) becomes constant false.
struct PruneComparison : OpRewritePattern<arith::CmpFOp> {
    bool& pruned;
    PruneComparison(MLIRContext* ctx, bool& pruned)
        : OpRewritePattern(ctx), pruned(pruned) {}
    LogicalResult matchAndRewrite(arith::CmpFOp cmp, PatternRewriter& rewriter) const override {
        Operation* sweep = cmp->getParentOfType<SweepOp>();
        Value metric, threshold;
        // Put the elevation on the metric side whichever way it is written.
        switch (cmp.getPredicate()) {
            case arith::CmpFPredicate::OGE:
            case arith::CmpFPredicate::OGT:
                metric = localValue(cmp.getLhs(), sweep);
                threshold = localValue(cmp.getRhs(), sweep);
                break;
            case arith::CmpFPredicate::OLE:
            case arith::CmpFPredicate::OLT:
                metric = localValue(cmp.getRhs(), sweep);
                threshold = localValue(cmp.getLhs(), sweep);
                break;
            default: return failure();
        }
        Operation* elevation = metric.getDefiningOp();
        if (!elevation || !isa<ElevationOp, SinElevationOp>(elevation)) return failure();
        Value position = elevation->getOperand(0), station = elevation->getOperand(1);
        double mask;
        if (!minMask(threshold, station, sweep, mask)) return failure();
        // sin_elevation already compares against sin(mask); elevation needs sin().
        const bool sine = isa<SinElevationOp>(elevation);
        if (mask < 0.0 || mask > (sine ? 1.0 : lowering::PI / 2.0)) return failure();
        if (!alwaysInvisible(position, station, sweep, sine ? mask : std::sin(mask))) return failure();
        rewriter.replaceOpWithNewOp<arith::ConstantIntOp>(cmp, 0, 1);
        pruned = true;
        return success();
    }
};

// has_line_of_sight uses each station's min_elevation; take the smallest one.
struct PruneHasLos : OpRewritePattern<HasLosOp> {
    bool& pruned;
    PruneHasLos(MLIRContext* ctx, bool& pruned)
        : OpRewritePattern(ctx), pruned(pruned) {}
    LogicalResult matchAndRewrite(HasLosOp op, PatternRewriter& rewriter) const override {
        Operation* sweep = op->getParentOfType<SweepOp>();
        SmallVector<Value> stations;
        if (!objects(op.getStation(), sweep, stations)) return failure();
        double mask = INFINITY;
        for (Value station : stations) {
            double value;
            if (!constant(field(station, "min_elevation"), value)) return failure();
            mask = std::min(mask, value);
        }
        if (mask < 0.0 || mask > lowering::PI / 2.0 ||
            !alwaysInvisible(op.getPosition(), op.getStation(), sweep, std::sin(mask))) return failure();
        rewriter.replaceOpWithNewOp<arith::ConstantIntOp>(op, 0, 1);
        pruned = true;
        return success();
    }
};

// Scalar compiler temporaries left after eliminating a guard must not keep its
// propagation alive. Never remove stores to escaping or indexed memory.
struct RemoveUnusedTemporary : OpRewritePattern<memref::AllocaOp> {
    using OpRewritePattern::OpRewritePattern;
    LogicalResult matchAndRewrite(memref::AllocaOp op, PatternRewriter& rewriter) const override {
        if (op.getType().getRank() != 0) return failure();
        for (Operation* use : op->getUsers()) {
            auto store = dyn_cast<memref::StoreOp>(use);
            if (!store || store.getMemref() != op.getResult()) return failure();
        }
        for (Operation* use : llvm::make_early_inc_range(op->getUsers())) rewriter.eraseOp(use);
        rewriter.eraseOp(op);
        return success();
    }
};

// A sweep whose body is only the terminator does nothing.
struct RemoveEmptySweep : OpRewritePattern<SweepOp> {
    using OpRewritePattern::OpRewritePattern;
    LogicalResult matchAndRewrite(SweepOp op, PatternRewriter& rewriter) const override {
        if (op.getBody().empty() || !op.getBody().front().without_terminator().empty()) return failure();
        rewriter.eraseOp(op);
        return success();
    }
};

struct VisibilityPrunePass : PassWrapper<VisibilityPrunePass, OperationPass<ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(VisibilityPrunePass)
    StringRef getArgument() const override { return "vyoma-visibility-prune"; }
    StringRef getDescription() const override { return "Prove and remove geometrically impossible visibility predicates"; }
    void runOnOperation() override {
        // Constructor provenance is invalidated by mutation or opaque calls.
        // Reject the module conservatively rather than assuming non-aliasing.
        bool unsafe = false;
        getOperation().walk([&](Operation* op) {
            if (isa<SetFieldOp, SetIndexOp, func::CallOp>(op)) unsafe = true;
            if (auto call = dyn_cast<CallOp>(op)) {
                StringRef name = call.getCallee();
                if (name != "Keplerian" && name != "CartesianState" &&
                    name != "vec_sub" && name != "vec_dot" && name != "vec_add" &&
                    name != "vec_scale" && name != "vec_cross" && name != "vec_norm" &&
                    name != "vec_unit") unsafe = true;
            }
            if (auto store = dyn_cast<memref::StoreOp>(op))
                if (!store.getMemref().getDefiningOp<memref::AllocaOp>() ||
                    store.getMemRefType().getRank() != 0) unsafe = true;
        });
        if (unsafe) return;
        bool pruned = false;
        RewritePatternSet prunePatterns(&getContext());
        prunePatterns.add<PruneComparison, PruneHasLos>(&getContext(), pruned);
        if (failed(applyPatternsGreedily(getOperation(), std::move(prunePatterns)))) signalPassFailure();
        if (!pruned) return;
        // Clean up guards, unused temporaries, and empty sweeps only when a predicate was pruned.
        RewritePatternSet cleanupPatterns(&getContext());
        cleanupPatterns.add<RemoveUnusedTemporary, RemoveEmptySweep>(&getContext());
        scf::IfOp::getCanonicalizationPatterns(cleanupPatterns, &getContext());
        if (failed(applyPatternsGreedily(getOperation(), std::move(cleanupPatterns)))) signalPassFailure();
    }
};
} // namespace
std::unique_ptr<mlir::Pass> createVisibilityPrunePass() { return std::make_unique<VisibilityPrunePass>(); }
} // namespace vyoma::opt
