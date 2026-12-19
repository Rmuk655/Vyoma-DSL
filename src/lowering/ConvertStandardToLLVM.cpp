// Final lowering step (convert-standard-to-llvm): runs the upstream MLIR
// conversions that turn affine/scf/arith/math/memref/func into the LLVM
// dialect, then checks that nothing outside the LLVM dialect is left.

#include "ConvertStandardToLLVM.h"

#include "mlir/Conversion/AffineToStandard/AffineToStandard.h"
#include "mlir/Conversion/ArithToLLVM/ArithToLLVM.h"
#include "mlir/Conversion/ControlFlowToLLVM/ControlFlowToLLVM.h"
#include "mlir/Conversion/FuncToLLVM/ConvertFuncToLLVMPass.h"
#include "mlir/Conversion/MathToLLVM/MathToLLVM.h"
#include "mlir/Conversion/MathToLibm/MathToLibm.h"
#include "mlir/Conversion/MemRefToLLVM/MemRefToLLVM.h"
#include "mlir/Conversion/ReconcileUnrealizedCasts/ReconcileUnrealizedCasts.h"
#include "mlir/Conversion/SCFToControlFlow/SCFToControlFlow.h"
#include "mlir/Conversion/VectorToLLVM/ConvertVectorToLLVMPass.h"
#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Bufferization/IR/Bufferization.h"
#include "mlir/Dialect/Bufferization/Pipelines/Passes.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/MemRef/Transforms/Passes.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Pass/PassManager.h"

namespace vyoma::lowering {

namespace {

// Types that must not survive into LLVM IR.
bool isStandardType(mlir::Type type) {
    return mlir::isa<mlir::IndexType, mlir::MemRefType>(type);
}

struct ConvertStandardToLLVMPass
    : public mlir::PassWrapper<ConvertStandardToLLVMPass,
                               mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(ConvertStandardToLLVMPass)

    llvm::StringRef getArgument() const override {
        return "convert-standard-to-llvm";
    }

    llvm::StringRef getDescription() const override {
        return "Lower standard MLIR dialect operations to the LLVM dialect";
    }

    void getDependentDialects(mlir::DialectRegistry& registry) const override {
        registry.insert<mlir::affine::AffineDialect,
                        mlir::bufferization::BufferizationDialect,
                        mlir::cf::ControlFlowDialect,
                        mlir::func::FuncDialect,
                        mlir::memref::MemRefDialect,
                        mlir::LLVM::LLVMDialect>();
    }

    void runOnOperation() override {
        mlir::OpPassManager pipeline(mlir::ModuleOp::getOperationName());

        // Free every memref.alloc (tabulation buffers, matrix results,
        // array temporaries) once it is dead; without this a long sweep leaks.
        mlir::bufferization::buildBufferDeallocationPipeline(
            pipeline, mlir::bufferization::BufferDeallocationPipelineOptions());

        // Structured ops first: affine and scf become plain branches, math
        // ops become LLVM intrinsics or libm calls, memrefs become pointers.
        pipeline.addPass(mlir::memref::createExpandStridedMetadataPass());
        pipeline.addPass(mlir::createLowerAffinePass());
        pipeline.addPass(mlir::createSCFToControlFlowPass());
        pipeline.addPass(mlir::createConvertVectorToLLVMPass());
        pipeline.addPass(mlir::createConvertMathToLLVMPass());
        pipeline.addPass(mlir::createConvertMathToLibmPass());
        pipeline.addPass(mlir::createArithToLLVMConversionPass());
        pipeline.addPass(mlir::createFinalizeMemRefToLLVMConversionPass());

        // Then branches and functions, and finally drop the casts left between
        // the converted pieces.
        pipeline.addPass(mlir::createConvertControlFlowToLLVMPass());
        pipeline.addPass(mlir::createConvertFuncToLLVMPass());
        pipeline.addPass(mlir::createReconcileUnrealizedCastsPass());

        if (mlir::failed(runPipeline(pipeline, getOperation()))) {
            signalPassFailure();
            return;
        }

        // Report any op, operand, result or block argument not yet in LLVM form.
        bool hasUnloweredOperation = false;
        getOperation()->walk([&](mlir::Operation* op) {
            llvm::StringRef dialect = op->getName().getDialectNamespace();
            llvm::StringRef name = op->getName().getStringRef();

            if (name == "builtin.unrealized_conversion_cast" ||
                (dialect != "builtin" && dialect != "llvm")) {
                op->emitError("S8 conversion left an operation outside the LLVM dialect: ")
                    << name;
                hasUnloweredOperation = true;
            }

            auto checkType = [&](mlir::Type type) {
                if (!isStandardType(type))
                    return;

                op->emitError("S8 conversion left a standard type: ") << type;
                hasUnloweredOperation = true;
            };

            for (mlir::Value operand : op->getOperands())
                checkType(operand.getType());
            for (mlir::Value result : op->getResults())
                checkType(result.getType());
            for (mlir::Region& region : op->getRegions()) {
                for (mlir::Block& block : region) {
                    for (mlir::BlockArgument argument : block.getArguments())
                        checkType(argument.getType());
                }
            }
        });

        if (hasUnloweredOperation)
            signalPassFailure();
    }
};

} // namespace

std::unique_ptr<mlir::Pass> createConvertStandardToLLVMPass() {
    return std::make_unique<ConvertStandardToLLVMPass>();
}

} // namespace vyoma::lowering
