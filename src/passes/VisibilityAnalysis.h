#pragma once

// Shared conservative provenance analysis for visibility optimizations. Unknown
// constructors, escaped scalar slots and dynamically loaded collections fail
// closed; callers must also exclude mutations before using constructor values.
// Used by StepSkip.cpp and VisibilityPrune.cpp.
#include <algorithm>
#include <cmath>
#include "dialect/VyomaDialect.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/Matchers.h"

namespace vyoma::opt::visibility {
using namespace mlir;
using namespace vyoma::dialect;

// A compiler temporary is safe only when it has one dominating store in the
// sweep body and no uses outside the sweep. It is not observable program state.
// Returns the stored value for such a load, otherwise `v` unchanged.
inline Value localValue(Value v, Operation* sweep) {
    if (!v || !sweep) return v;
    auto load = v.getDefiningOp<memref::LoadOp>();
    if (!load || !load.getIndices().empty()) return v;
    if (!load.getMemref().getDefiningOp<memref::AllocaOp>()) return v;
    memref::StoreOp store;
    for (Operation* use : load.getMemref().getUsers()) {
        if (!sweep->isProperAncestor(use)) return v;
        if (auto s = dyn_cast<memref::StoreOp>(use)) {
            if (store || s->getBlock() != &sweep->getRegion(0).front() ||
                !s.getIndices().empty()) return v;
            store = s;
        } else if (!isa<memref::LoadOp>(use)) return v;
    }
    if (!store) return v;
    // The store must come before the load (or the op that contains it).
    Operation* ancestor = load;
    while (ancestor->getBlock() != store->getBlock()) ancestor = ancestor->getParentOp();
    if (!store->isBeforeInBlock(ancestor)) return v;
    return store.getValueToStore();
}

// True if `v` is a finite float constant.
inline bool constant(Value v, double& result) {
    if (!v) return false;
    FloatAttr attr;
    if (!matchPattern(v, m_Constant(&attr))) return false;
    result = attr.getValueAsDouble();
    return std::isfinite(result);
}

// Constructor argument `name` of the op that defines `v` (via its arg_names
// attribute), or null.
inline Value field(Value v, StringRef name) {
    if (!v) return {};
    auto* def = v.getDefiningOp();
    if (!def) return {};
    auto names = def->getAttrOfType<ArrayAttr>("arg_names");
    if (!names) return {};
    for (unsigned i = 0; i < names.size() && i < def->getNumOperands(); ++i)
        if (cast<StringAttr>(names[i]).getValue() == name) return def->getOperand(i);
    return {};
}

// Resolve only literal collections and constructors. Reject loaders, indexing,
// changing collections and unknown provenance instead of guessing a bound.
inline bool objects(Value v, Operation* sweep, SmallVectorImpl<Value>& out) {
    if (!v) return false;
    if (auto arg = dyn_cast<BlockArgument>(v)) {
        if (!sweep || arg.getOwner() != &sweep->getRegion(0).front() ||
            arg.getArgNumber() >= sweep->getNumOperands()) return false;
        return objects(sweep->getOperand(arg.getArgNumber()), sweep, out);
    }
    auto* def = v.getDefiningOp();
    if (!def) return false;
    if (isa<CastOp>(def)) return objects(def->getOperand(0), sweep, out);
    if (isa<MakeArrayOp>(def)) {
        if (def->getNumOperands() == 0) return false;
        for (Value element : def->getOperands())
            if (!objects(element, sweep, out)) return false;
        return true;
    }
    if (!isa<ConstructOp>(def)) return false;
    out.push_back(v);
    return true;
}

// Smallest elevation mask (radians) the comparison can use: a constant, or
// station.min_elevation taken over every station the sweep can bind.
inline bool minMask(Value value, Value station, Operation* sweep, double& mask) {
    if (constant(value, mask)) return true;
    auto get = value.getDefiningOp<GetFieldOp>();
    if (!get || get.getField() != "min_elevation" || get.getObject() != station) return false;
    SmallVector<Value> stations;
    if (!objects(station, sweep, stations)) return false;
    mask = INFINITY;
    for (Value s : stations) {
        double m;
        if (!constant(field(s, "min_elevation"), m)) return false;
        mask = std::min(mask, m);
    }
    return std::isfinite(mask);
}

} // namespace vyoma::opt::visibility
