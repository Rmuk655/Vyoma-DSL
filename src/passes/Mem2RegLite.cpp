#include "Passes.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include <vector>
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Pass/Pass.h"

namespace vyoma::opt {

namespace {

struct Mem2RegLitePass
    : public mlir::PassWrapper<Mem2RegLitePass, mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(Mem2RegLitePass)

    llvm::StringRef getArgument() const override { return "vyoma-mem2reg-lite"; }
    llvm::StringRef getDescription() const override {
        return "O6: Safe slot promotion and store-to-load forwarding for non-escaping allocas";
    }

    void runOnOperation() override {
        mlir::ModuleOp module = getOperation();

        module.walk([&](mlir::func::FuncOp func) {
            for (mlir::Block& block : func.getBlocks()) {
                // Track allocas whose addresses do not escape
                llvm::DenseSet<mlir::Value> safeSlots;
                llvm::DenseMap<mlir::Value, mlir::Value> currentValues;
                std::vector<mlir::Operation*> deadOps;

                for (mlir::Operation& op : block) {
                    if (auto allocaOp = mlir::dyn_cast<mlir::memref::AllocaOp>(op)) {
                        bool escapes = false;
                        for (mlir::Operation* user : allocaOp->getUsers()) {
                            // If it's used in a nested region (like a sweep body) or isn't a simple load/store, 
                            // it escapes this block's local reasoning.
                            if (user->getBlock() != &block ||
                                !mlir::isa<mlir::memref::StoreOp, mlir::memref::LoadOp>(user)) {
                                escapes = true;
                                break;
                            }
                        }
                        if (!escapes) {
                            safeSlots.insert(allocaOp.getResult());
                        }
                    }
                }

                // Forward stores to loads
                for (mlir::Operation& op : block) {
                    if (auto storeOp = mlir::dyn_cast<mlir::memref::StoreOp>(op)) {
                        mlir::Value mem = storeOp.getMemref();
                        if (safeSlots.count(mem)) {
                            currentValues[mem] = storeOp.getValueToStore();
                        }
                    } else if (auto loadOp = mlir::dyn_cast<mlir::memref::LoadOp>(op)) {
                        mlir::Value mem = loadOp.getMemref();
                        if (safeSlots.count(mem) && currentValues.count(mem)) {
                            loadOp.replaceAllUsesWith(currentValues[mem]);
                            deadOps.push_back(loadOp);
                        }
                    }
                }

                for (mlir::Operation* dead : deadOps) {
                    dead->erase();
                }

                // If alloca only has dead stores left and no loads, clean up
                for (mlir::Value slot : safeSlots) {
                    bool hasLoads = false;
                    for (mlir::Operation* user : slot.getUsers()) {
                        if (mlir::isa<mlir::memref::LoadOp>(user)) {
                            hasLoads = true;
                            break;
                        }
                    }
                    if (!hasLoads) {
                        llvm::SmallVector<mlir::Operation*, 4> stores;
                        for (mlir::Operation* user : slot.getUsers()) {
                            stores.push_back(user);
                        }
                        for (mlir::Operation* s : stores) s->erase();
                        if (slot.getDefiningOp()) slot.getDefiningOp()->erase();
                    }
                }
            }
        });
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createMem2RegLitePass() {
    return std::make_unique<Mem2RegLitePass>();
}

} // namespace vyoma::opt
