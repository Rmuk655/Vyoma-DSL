// convert-vyoma-sweep-to-loops: turns each vyoma.sweep into nested loops, one
// per axis, in the order given by schedule_order (from the sweep scheduling
// pass). Collection axes become scf.for (scf.parallel when the sweep is marked
// safe), the time axis counts steps of its time grid. A sweep marked by the
// step-skip pass gets an scf.while time loop that can jump several steps.

#include "SweepToLoops.h"
#include "dialect/VyomaDialect.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/Math/IR/Math.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"

#include <string>
#include <cmath>
#include <limits>

#include "llvm/Support/raw_ostream.h"

namespace vyoma::lowering {

namespace {

// Element count of a literal array (looking through casts), or -1.
int64_t getStaticCollectionSize(mlir::Value collection) {
    mlir::Operation* def = collection.getDefiningOp();
    if (!def) return -1;

    llvm::StringRef name = def->getName().getStringRef();
    if (name == "vyoma.make_array") return def->getNumOperands();
    if (name == "vyoma.cast" && def->getNumOperands() == 1)
        return getStaticCollectionSize(def->getOperand(0));
    return -1;
}

// Private declaration of a runtime failure `void name(i32 line, i32 col)`
// (vy_step_fail, vy_timegrid_order_fail).
mlir::func::FuncOp failFunction(mlir::Operation* op, mlir::PatternRewriter& rewriter,
                                llvm::StringRef name) {
    auto module = op->getParentOfType<mlir::ModuleOp>();
    if (auto existing = module.lookupSymbol<mlir::func::FuncOp>(name))
        return existing;
    mlir::OpBuilder::InsertionGuard guard(rewriter);
    rewriter.setInsertionPointToStart(module.getBody());
    auto type = rewriter.getFunctionType({rewriter.getI32Type(), rewriter.getI32Type()}, {});
    auto function = rewriter.create<mlir::func::FuncOp>(module.getLoc(), name, type);
    function.setPrivate();
    return function;
}

// Calls `name(line, col)` when `condition` holds.
void emitRuntimeCheck(mlir::Operation* op, mlir::PatternRewriter& rewriter, mlir::Location loc,
                      mlir::Value condition, llvm::StringRef name) {
    auto ifOp = rewriter.create<mlir::scf::IfOp>(loc, condition, /*withElse=*/false);
    mlir::OpBuilder::InsertionGuard guard(rewriter);
    rewriter.setInsertionPointToStart(ifOp.thenBlock());
    int32_t line = 0, column = 0;
    if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(loc)) {
        line = static_cast<int32_t>(fileLoc.getLine());
        column = static_cast<int32_t>(fileLoc.getColumn());
    }
    rewriter.create<mlir::func::CallOp>(loc, failFunction(op, rewriter, name),
        mlir::ValueRange{
            rewriter.create<mlir::arith::ConstantIntOp>(loc, line, 32),
            rewriter.create<mlir::arith::ConstantIntOp>(loc, column, 32)});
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

        // Find the ops the step-skip pass tagged; parallel sweeps never skip.
        mlir::scf::IfOp skipGuard;
        mlir::Value skipMetric, skipRange2;
        if (op->hasAttr("skip_rate") && !isParallel) {
            bodyBlock.walk([&](mlir::Operation* nested) {
                if (nested->hasAttr("skip_guard")) skipGuard = mlir::dyn_cast<mlir::scf::IfOp>(nested);
                if (nested->hasAttr("skip_metric")) skipMetric = nested->getResult(0);
                if (nested->hasAttr("skip_range2")) skipRange2 = nested->getResult(0);
            });
        }
        const bool skip = skipGuard && skipMetric && op->hasAttr("skip_min_el");
        mlir::Value skipAccumulator, skipIndex, skipStep, skipUpper, skipMargin;
        mlir::scf::WhileOp skipLoop;
        if (skip) {
            // One private reduction slot per sweep; a temporal iteration takes
            // the minimum across every inner asset/station. A visible station
            // contributes one, preserving all original output and axis order.
            skipAccumulator = rewriter.create<mlir::memref::AllocaOp>(
                loc, mlir::MemRefType::get({}, rewriter.getIndexType()));
        }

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
                    // A time grid already lowered to vector<3xf64> (start, end, step).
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

                // A zero, negative or NaN step never reaches the end epoch:
                // stop with a runtime error (vy_step_fail) instead of running
                // zero iterations without a word.
                {
                    mlir::Value zero = rewriter.create<mlir::arith::ConstantFloatOp>(
                        loc, rewriter.getF64Type(), llvm::APFloat(0.0));
                    mlir::Value badStep = rewriter.create<mlir::arith::CmpFOp>(
                        loc, mlir::arith::CmpFPredicate::ULE, stepDur, zero);
                    emitRuntimeCheck(op, rewriter, loc, badStep, "vy_step_fail");
                }
                // Sema checks literal epochs; run-time ones need start < end
                // (also catches NaN), as for literals.
                {
                    mlir::Value badOrder = rewriter.create<mlir::arith::CmpFOp>(
                        loc, mlir::arith::CmpFPredicate::UGE, startEpoch, endEpoch);
                    emitRuntimeCheck(op, rewriter, loc, badOrder, "vy_timegrid_order_fail");
                }

                // num_steps = floor(((end - start) / step) + eps) + 1. The slack
                // covers the rounding of end - start, which grows with the size
                // of the epochs: 4 ulp of the larger epoch, in steps, plus 1e-9.
                mlir::Value span = rewriter.create<mlir::arith::SubFOp>(loc, endEpoch, startEpoch);
                mlir::Value numStepsRaw = rewriter.create<mlir::arith::DivFOp>(loc, span, stepDur);
                mlir::Value epochScale = rewriter.create<mlir::arith::MaximumFOp>(loc,
                    rewriter.create<mlir::math::AbsFOp>(loc, startEpoch),
                    rewriter.create<mlir::math::AbsFOp>(loc, endEpoch));
                mlir::Value epsilon = rewriter.create<mlir::arith::AddFOp>(loc,
                    rewriter.create<mlir::arith::DivFOp>(loc,
                        rewriter.create<mlir::arith::MulFOp>(loc, epochScale,
                            rewriter.create<mlir::arith::ConstantFloatOp>(loc, rewriter.getF64Type(),
                                llvm::APFloat(4.0 * std::numeric_limits<double>::epsilon()))),
                        stepDur),
                    rewriter.create<mlir::arith::ConstantFloatOp>(
                        loc, rewriter.getF64Type(), llvm::APFloat(1e-9)));
                mlir::Value numStepsPadded = rewriter.create<mlir::arith::AddFOp>(loc, numStepsRaw, epsilon);
                mlir::Value numStepsFloor = rewriter.create<mlir::math::FloorOp>(loc, rewriter.getF64Type(), numStepsPadded);
                mlir::Value numStepsI = rewriter.create<mlir::arith::FPToSIOp>(
                    loc, rewriter.getI64Type(), numStepsFloor);
                mlir::Value oneI64 = rewriter.create<mlir::arith::ConstantIntOp>(loc, 1, 64);
                mlir::Value countI64 = rewriter.create<mlir::arith::AddIOp>(loc, numStepsI, oneI64);
                mlir::Value upperTime = rewriter.create<mlir::arith::IndexCastOp>(
                    loc, rewriter.getIndexType(), countI64);

                mlir::Value stepIdx;
                if (skip) {
                    // Account for epoch/index arithmetic and argument reduction
                    // roundoff. Large absolute epochs reduce the possible skip
                    // instead of relying on a fixed angular epsilon alone.
                    auto magnitude = rewriter.create<mlir::arith::AddFOp>(loc,
                        rewriter.create<mlir::math::AbsFOp>(loc, startEpoch),
                        rewriter.create<mlir::math::AbsFOp>(loc, endEpoch));
                    double rate = op->getAttrOfType<mlir::FloatAttr>("skip_rate").getValueAsDouble();
                    auto scale = rewriter.create<mlir::arith::ConstantFloatOp>(loc,
                        rewriter.getF64Type(), llvm::APFloat(64.0 * std::numeric_limits<double>::epsilon() * rate));
                    auto floor = rewriter.create<mlir::arith::ConstantFloatOp>(loc,
                        rewriter.getF64Type(), llvm::APFloat(1e-8));
                    skipMargin = rewriter.create<mlir::arith::AddFOp>(loc, floor,
                        rewriter.create<mlir::arith::MulFOp>(loc, magnitude, scale));
                    skipLoop = rewriter.create<mlir::scf::WhileOp>(
                        loc, mlir::TypeRange{rewriter.getIndexType()}, mlir::ValueRange{zeroIdx});
                    auto* before = new mlir::Block();
                    skipLoop.getBefore().push_back(before);
                    before->addArgument(rewriter.getIndexType(), loc);
                    rewriter.setInsertionPointToStart(before);
                    auto condition = rewriter.create<mlir::arith::CmpIOp>(
                        loc, mlir::arith::CmpIPredicate::slt, before->getArgument(0), upperTime);
                    rewriter.create<mlir::scf::ConditionOp>(loc, condition, before->getArguments());
                    auto* after = new mlir::Block();
                    skipLoop.getAfter().push_back(after);
                    after->addArgument(rewriter.getIndexType(), loc);
                    rewriter.setInsertionPointToStart(after);
                    stepIdx = after->getArgument(0);
                    rewriter.create<mlir::scf::YieldOp>(loc, mlir::ValueRange{stepIdx});
                    rewriter.setInsertionPointToStart(after);
                    auto remaining = rewriter.create<mlir::arith::SubIOp>(loc, upperTime, stepIdx);
                    rewriter.create<mlir::memref::StoreOp>(loc, remaining, skipAccumulator);
                    skipIndex = stepIdx;
                    skipStep = stepDur;
                    skipUpper = upperTime;
                    currentLoopOp = skipLoop;
                    if (isInnermost) innermostBlock = after;
                } else if (isOutermost && isParallel) {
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
                for (mlir::OpOperand& use : llvm::make_early_inc_range(bodyBlock.getArgument(k).getUses())) {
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

            // Default is the innermost loop; schedule_level hoists an op outward.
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

        if (skip) {
            // Step count for this iteration: 1 when the guard holds, otherwise the
            // number of steps the elevation needs at least to climb to the mask,
            // gap / (rate * dt). The time loop advances by the minimum over the inner
            // loops.
            rewriter.setInsertionPoint(innermostBlock->getTerminator());
            auto increment = rewriter.create<mlir::scf::IfOp>(
                loc, mlir::TypeRange{rewriter.getIndexType()}, skipGuard.getCondition(), true);
            rewriter.setInsertionPointToStart(&increment.getThenRegion().front());
            rewriter.create<mlir::scf::YieldOp>(loc, mlir::ValueRange{oneIdx});
            rewriter.setInsertionPointToStart(&increment.getElseRegion().front());
            auto f64 = [&](double value) -> mlir::Value {
                return rewriter.create<mlir::arith::ConstantFloatOp>(
                    loc, rewriter.getF64Type(), llvm::APFloat(value));
            };
            mlir::Value metric = skipMetric;
            if (skipRange2) {
                auto range = rewriter.create<mlir::math::SqrtOp>(loc, skipRange2);
                metric = rewriter.create<mlir::arith::DivFOp>(loc, metric, range);
            }
            double threshold = op->getAttrOfType<mlir::FloatAttr>("skip_min_el").getValueAsDouble();
            if (op->hasAttr("skip_sine")) threshold = std::sin(threshold);
            // sin is 1-Lipschitz, so a sine gap is also conservative with the
            // elevation-rate bound. Bias the gap down to protect boundaries.
            auto rawGap = rewriter.create<mlir::arith::SubFOp>(loc, f64(threshold), metric);
            auto gap = rewriter.create<mlir::arith::SubFOp>(loc, rawGap, skipMargin);
            double rate = op->getAttrOfType<mlir::FloatAttr>("skip_rate").getValueAsDouble();
            auto denominator = rewriter.create<mlir::arith::MulFOp>(loc, f64(rate), skipStep);
            auto quotient = rewriter.create<mlir::arith::DivFOp>(loc, gap, denominator);
            auto one = f64(1.0);
            auto valid = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OGT, quotient, one);
            // Unordered/negative values fall back to one. Clamp BEFORE the
            // conversion so a very long invisible interval cannot overflow.
            auto positive = rewriter.create<mlir::arith::SelectOp>(loc, valid, quotient, one);
            auto remaining = rewriter.create<mlir::arith::SubIOp>(loc, skipUpper, skipIndex);
            auto remainingI64 = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getI64Type(), remaining);
            auto remainingF64 = rewriter.create<mlir::arith::SIToFPOp>(loc, rewriter.getF64Type(), remainingI64);
            auto smaller = rewriter.create<mlir::arith::CmpFOp>(
                loc, mlir::arith::CmpFPredicate::OLT, positive, remainingF64);
            auto bounded = rewriter.create<mlir::arith::SelectOp>(loc, smaller, positive, remainingF64);
            auto integer = rewriter.create<mlir::arith::FPToSIOp>(loc, rewriter.getI64Type(), bounded);
            auto candidate = rewriter.create<mlir::arith::IndexCastOp>(loc, rewriter.getIndexType(), integer);
            rewriter.create<mlir::scf::YieldOp>(loc, mlir::ValueRange{candidate});
            rewriter.setInsertionPointAfter(increment);
            auto previous = rewriter.create<mlir::memref::LoadOp>(loc, skipAccumulator);
            auto minimum = rewriter.create<mlir::arith::MinSIOp>(loc, previous, increment.getResult(0));
            rewriter.create<mlir::memref::StoreOp>(loc, minimum, skipAccumulator);

            auto* yield = skipLoop.getAfter().front().getTerminator();
            rewriter.setInsertionPoint(yield);
            auto stride = rewriter.create<mlir::memref::LoadOp>(loc, skipAccumulator);
            auto next = rewriter.create<mlir::arith::AddIOp>(loc, skipIndex, stride);
            yield->setOperand(0, next);
            skipGuard->removeAttr("skip_guard");
        }

        rewriter.eraseOp(op);
        return mlir::success();
    }
};

// Pass wrapper that applies the pattern to every sweep in the module.
struct SweepToLoopsPass
    : public mlir::PassWrapper<SweepToLoopsPass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SweepToLoopsPass)

    llvm::StringRef getArgument() const override { return "convert-vyoma-sweep-to-loops"; }
    llvm::StringRef getDescription() const override {
        return "Lower vyoma.sweep to standard scf.for / scf.parallel loops with exact bounds and element extraction";
    }

    void getDependentDialects(mlir::DialectRegistry &registry) const override {
        registry.insert<mlir::scf::SCFDialect, mlir::memref::MemRefDialect, mlir::math::MathDialect>();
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
