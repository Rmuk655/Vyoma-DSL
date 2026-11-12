#include "dialect/VyomaDialect.h"
#include "passes/Passes.h"
#include "lowering/ConvertStandardToLLVM.h"
#include "lowering/SweepToLoops.h"
#include "lowering/VyomaToStd.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/Math/IR/Math.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Vector/IR/VectorOps.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/Tools/mlir-opt/MlirOptMain.h"
#include "mlir/Transforms/Passes.h"

int main(int argc, char** argv) {
    mlir::DialectRegistry registry;

    // Register dialects
    registry.insert<mlir::arith::ArithDialect,
                    mlir::cf::ControlFlowDialect,
                    mlir::func::FuncDialect,
                    mlir::LLVM::LLVMDialect,
                    mlir::math::MathDialect,
                    mlir::memref::MemRefDialect,
                    mlir::scf::SCFDialect,
                    mlir::vector::VectorDialect,
                    vyoma::dialect::VyomaDialect>();

    // Register Vyoma passes and pipelines
    vyoma::opt::registerVyomaPasses();

    // Expose the same cleanups used by the driver for incremental benchmarks.
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return mlir::createCanonicalizerPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return mlir::createCSEPass();
    });

    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return vyoma::lowering::createSweepToLoopsPass();
    });

    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return vyoma::lowering::createVyomaToStdPass();
    });

    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return vyoma::lowering::createConvertStandardToLLVMPass();
    });

    return mlir::asMainReturnCode(
        mlir::MlirOptMain(argc, argv, "Vyoma Dialect and Optimization Modular Driver\n", registry));
}
