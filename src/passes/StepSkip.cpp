// Step skipping pass (vyoma-step-skip). Matches a time sweep whose body is one
// elevation guard (`if el >= mask { ... }`) over a Keplerian satellite and a
// ground station with constant fields. It computes an upper bound on how fast
// the elevation angle can change (rad/s) and stores it as attributes on the
// sweep; lowering then jumps over time steps where the elevation is too far
// below the mask to reach it. Safe because the bound is a worst case (perigee
// speed plus Earth rotation) and any module with mutations is skipped.

#include "Passes.h"
#include "VisibilityAnalysis.h"
#include "dialect/VyomaDialect.h"
#include "lowering/kernels.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include "llvm/ADT/DenseSet.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/Matchers.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

namespace vyoma::opt {
namespace {
using namespace mlir;
using namespace vyoma::dialect;

using namespace visibility;

// Max elevation rate (rad/s) over all satellites and stations `pos` and
// `station` can name. Returns false when any orbit or station is not constant.
bool rateBound(Value pos, Value station, Operation* sweep, double& rate) {
    // An ECEF rotation of a two-body orbit evaluated at THIS sweep's epoch.
    auto rotate = pos.getDefiningOp<RotateOp>();
    if (!rotate) return false;
    auto eval = rotate.getVector().getDefiningOp<OrbitEvalOp>();
    if (!eval) return false;
    auto prep = eval.getPrep().getDefiningOp<OrbitPrepOp>();
    auto nAxes = sweep->getAttrOfType<IntegerAttr>("n_axes");
    Value time = sweep->getRegion(0).front().getArgument(nAxes.getInt());
    auto matrix = rotate.getMatrix().getDefiningOp<FrameMatrixOp>();
    if (!prep || !matrix || matrix.getEpoch() != time || eval.getEpoch() != time) return false;
    SmallVector<Value> sats, stations;
    if (!objects(prep.getSatellite(), sweep, sats) || !objects(station, sweep, stations)) return false;
    // Largest station distance from Earth's centre (equatorial radius + altitude).
    double radius = 0.0;
    for (Value s : stations) {
        double alt;
        if (!constant(field(s, "altitude"), alt)) return false;
        radius = std::max(radius, lowering::WGS84_A + std::abs(alt));
    }
    // Earth rotation plus 1e-10 rad/s for the precession and nutation rates
    // (both below 1e-11 rad/s).
    const double omega = lowering::GMST_DEGREES_PER_DAY * lowering::DEGREES_TO_RADIANS / 86400.0 + 1e-10;
    rate = 0.0;
    for (Value sat : sats) {
        Value orbit = field(sat, "orbit");
        auto call = orbit ? orbit.getDefiningOp<CallOp>() : CallOp();
        if (!call || call.getCallee() != "Keplerian") return false;
        double a, e;
        if (!constant(field(orbit, "a"), a) || !constant(field(orbit, "e"), e) ||
            a <= 0.0 || e < 0.0 || e > 0.7) return false;
        // The bound assumes a converged two-body solve. The current fixed
        // Newton kernels are not certified for eccentricities above 0.7.
        // Speed is highest and distance to the station smallest at perigee.
        double perigee = a * (1.0 - e);
        if (perigee <= radius) return false;
        double speed = std::sqrt(lowering::MU_EARTH * (1.0 + e) / perigee);
        // Account for rotating local up as well as relative inertial velocity.
        rate = std::max(rate, omega + (speed + omega * radius) / (perigee - radius));
    }
    // Small margin against rounding.
    rate *= 1.0 + 1e-9;
    return std::isfinite(rate) && rate > 0.0;
}

struct StepSkipPass : PassWrapper<StepSkipPass, OperationPass<ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(StepSkipPass)
    StringRef getArgument() const override { return "vyoma-step-skip"; }
    StringRef getDescription() const override { return "Conservative predictive visibility step skipping"; }
    void runOnOperation() override {
        // Mutable domain state can invalidate constructor-derived orbital and
        // station bounds, including aliases. Conservatively reject the module.
        bool mutations = false;
        getOperation().walk([&](Operation* op) {
            if (isa<SetFieldOp, SetIndexOp>(op)) mutations = true;
        });
        if (mutations) return;
        getOperation().walk([&](SweepOp sweep) {
            if (!sweep->hasAttr("has_time") || sweep->hasAttr("parallelized") ||
                sweep->hasAttr("skip_rate") || sweep.getBody().empty()) return;
            auto& body = sweep.getBody().front();
            // The time axis needs a constant positive step.
            auto grid = sweep->getOperand(sweep.getNAxes()).getDefiningOp<TimeGridOp>();
            double dt;
            if (!grid || !constant(grid.getStep(), dt) || dt <= 0.0) return;
            // Exactly one if without else or results, and no nested sweep.
            scf::IfOp guard;
            for (Operation& op : body) {
                if (auto candidate = dyn_cast<scf::IfOp>(op)) {
                    if (guard || !candidate.getElseRegion().empty() || candidate.getNumResults()) return;
                    guard = candidate;
                } else if (isa<SweepOp>(op)) return;
            }
            if (!guard) return;
            // No persistent writes, unknown calls or nested sweeps in the guard.
            bool safe = true;
            guard.walk([&](Operation* op) {
                if (isa<SweepOp, SetFieldOp, SetIndexOp>(op)) safe = false;
                if (auto call = dyn_cast<CallOp>(op)) {
                    if (!call.getCallee().starts_with("vec_")) safe = false;
                }
                if (auto store = dyn_cast<memref::StoreOp>(op)) {
                    if (!store.getMemref().getDefiningOp<memref::AllocaOp>()) safe = false;
                    for (Operation* use : store.getMemref().getUsers())
                        if (!guard->isProperAncestor(use) ||
                            !isa<memref::StoreOp, memref::LoadOp>(use)) safe = false;
                }
            });
            if (!safe) return;
            // Everything outside the guard must be pure or sweep-private, so
            // skipping a step changes nothing except the guarded body.
            for (Operation& op : body) {
                if (&op == guard.getOperation() || op.hasTrait<OpTrait::IsTerminator>()) continue;
                if (isMemoryEffectFree(&op) || isa<GetFieldOp>(op)) continue;
                if (auto load = dyn_cast<memref::LoadOp>(op)) {
                    if (localValue(load.getResult(), sweep) != load.getResult()) continue;
                }
                if (auto store = dyn_cast<memref::StoreOp>(op)) {
                    bool privateSlot = static_cast<bool>(store.getMemref().getDefiningOp<memref::AllocaOp>());
                    for (Operation* use : store.getMemref().getUsers()) {
                        auto load = dyn_cast<memref::LoadOp>(use);
                        if (use != &op && (!load || localValue(load.getResult(), sweep) != store.getValueToStore()))
                            privateSlot = false;
                    }
                    if (privateSlot) continue;
                }
                if (auto call = dyn_cast<CallOp>(op)) {
                    if (call.getCallee() == "vec_sub" || call.getCallee() == "vec_dot") continue;
                }
                return;
            }
            Value condition = localValue(guard.getCondition(), sweep);
            Value pos, station, metric, range2;
            bool sine = false;
            double mask;
            // Plain form: elevation(...) >= mask or sin_elevation(...) >= sin(mask).
            if (auto cmp = condition.getDefiningOp<arith::CmpFOp>()) {
                if (cmp.getPredicate() != arith::CmpFPredicate::OGE) return;
                metric = localValue(cmp.getLhs(), sweep);
                Operation* elevation = metric.getDefiningOp();
                if (!elevation || !isa<ElevationOp, SinElevationOp>(elevation)) return;
                sine = isa<SinElevationOp>(elevation);
                pos = elevation->getOperand(0);
                station = elevation->getOperand(1);
                if (!minMask(localValue(cmp.getRhs(), sweep), station, sweep, mask)) return;
                if (sine) {
                    if (mask < -1.0 || mask > 1.0) return;
                    mask = std::asin(mask);
                }
            } else {
                // O4 keeps provenance on its quadratic comparison, allowing
                // the false path to reuse dot products instead of propagating twice.
                auto* root = condition.getDefiningOp();
                auto attr = root ? root->getAttrOfType<FloatAttr>("visibility_min_el") : FloatAttr();
                if (!attr) return;
                mask = attr.getValueAsDouble();
                llvm::DenseSet<Operation*> seen;
                std::function<void(Value)> find = [&](Value v) {
                    auto* op = v.getDefiningOp();
                    if (!op || !seen.insert(op).second) return;
                    if (op->hasAttr("visibility_vertical")) metric = v;
                    if (op->hasAttr("visibility_range2")) range2 = v;
                    for (Value input : op->getOperands()) find(input);
                };
                find(condition);
                if (!metric || !range2) return;
                auto* dot = range2.getDefiningOp();
                auto* diff = dot->getOperand(0).getDefiningOp();
                if (!diff || diff->getNumOperands() != 2) return;
                pos = diff->getOperand(0);
                auto stationPos = diff->getOperand(1).getDefiningOp<StationPositionOp>();
                if (!stationPos) return;
                station = stationPos.getStation();
                sine = true;
            }
            double rate;
            if (!std::isfinite(mask) || std::abs(mask) > lowering::PI / 2.0 ||
                !rateBound(pos, station, sweep, rate) ||
                !std::isnormal(rate * dt)) return;
            // Record the mask and rate; SweepToLoops reads these attributes.
            Builder b(&getContext());
            sweep->setAttr("skip_min_el", b.getF64FloatAttr(mask));
            sweep->setAttr("skip_rate", b.getF64FloatAttr(rate));
            guard->setAttr("skip_guard", b.getUnitAttr());
            metric.getDefiningOp()->setAttr("skip_metric", b.getUnitAttr());
            if (sine) sweep->setAttr("skip_sine", b.getUnitAttr());
            if (range2) range2.getDefiningOp()->setAttr("skip_range2", b.getUnitAttr());
        });
    }
};
} // namespace
std::unique_ptr<mlir::Pass> createStepSkipPass() { return std::make_unique<StepSkipPass>(); }
} // namespace vyoma::opt
