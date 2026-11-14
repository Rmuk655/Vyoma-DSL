#include "Passes.h"

#include "mlir/Pass/PassManager.h"
#include "mlir/Pass/PassRegistry.h"
#include "mlir/Transforms/Passes.h"

namespace vyoma::opt {

void populateDomainOptimizationPatterns(mlir::RewritePatternSet& patterns) {
    // In-process patterns
    mlir::MLIRContext* ctx = patterns.getContext();
    // Passes implement their patterns
    populateOrbitPositionSplitPatterns(patterns);
    populateSweepSchedulePatterns(patterns);
    populateElevationStrengthReductionPatterns(patterns);
    populatePerAxisTabulationPatterns(patterns);
}

void registerVyomaPasses() {
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createOrbitPositionSplitPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createSweepSchedulePass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createPerAxisTabulationPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createElevationStrengthReductionPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createStepSkipPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createVisibilityPrunePass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createKeplerSpecializationPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createMem2RegLitePass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createWhenConditionHoistingPass();
    });
    mlir::registerPass([]() -> std::unique_ptr<mlir::Pass> {
        return createParallelSweepPass();
    });

    mlir::PassPipelineRegistration<PipelineOptions>(
        "vyoma-pipeline", "Full Vyoma optimization pipeline (O1-O8)",
        [](mlir::OpPassManager& pm, const PipelineOptions& options) {
            buildVyomaOptimizationPipeline(pm, options);
        });
}

void buildVyomaOptimizationPipeline(mlir::OpPassManager& pm, const PipelineOptions& options) {
    if (options.optLevel == 0 || !options.enableDomainOpts) {
        // -O0 or --no-domain-opts: only canonicalization for baseline
        pm.addPass(mlir::createCanonicalizerPass());
        return;
    }

    // Pass order: O3, early O6, visibility prune (-O2), O1, O4, step skip
    // (serial -O2), O2, O5, O7, late O6, O8 (when parallel).

    // 1. O3: Orbit preparation/evaluation split
    pm.addPass(createOrbitPositionSplitPass());

    // 2. Early standard cleanups (O6 Mem2Reg Lite & canonicalization)
    if (options.enableStandardOpts) {
        pm.addPass(createMem2RegLitePass());
        pm.addPass(mlir::createCanonicalizerPass());
        pm.addPass(mlir::createCSEPass());
    }

    if (options.optLevel >= 2)
        pm.addPass(createVisibilityPrunePass());

    // 3. O1: Sweep dependency analysis and scheduling
    pm.addPass(createSweepSchedulePass());

    // 4. O4: Elevation strength reduction (quadratic dot-product & boundary handling)
    pm.addPass(createElevationStrengthReductionPass());

    if (options.optLevel >= 2 && !options.enableParallel)
        pm.addPass(createStepSkipPass());

    // 5. O2: Per-axis tabulation
    pm.addPass(createPerAxisTabulationPass());

    // 6. O5: Kepler specialization
    pm.addPass(createKeplerSpecializationPass());

    // 7. O7: When-condition hoisting
    pm.addPass(createWhenConditionHoistingPass());

    // 8. O6: Standard MLIR optimization pipeline
    if (options.enableStandardOpts) {
        pm.addPass(mlir::createCanonicalizerPass());
        pm.addPass(mlir::createCSEPass());
        pm.addPass(mlir::createLoopInvariantCodeMotionPass());
        pm.addPass(mlir::createSymbolDCEPass());
    }

    // 9. O8: Parallelization when enabled
    if (options.enableParallel) {
        pm.addPass(createParallelSweepPass(true));
    }
}

} // namespace vyoma::opt
