#pragma once

#include <memory>
#include "mlir/Pass/Pass.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Pass/PassOptions.h"

namespace mlir {
class RewritePatternSet;
}

namespace vyoma::opt {

// Pass declarations for optimizations O1-O8

// O1: Sweep scheduling and hoisting
std::unique_ptr<mlir::Pass> createSweepSchedulePass();
void populateSweepSchedulePatterns(mlir::RewritePatternSet& patterns);

// O2: Per-axis tabulation
std::unique_ptr<mlir::Pass> createPerAxisTabulationPass();
void populatePerAxisTabulationPatterns(mlir::RewritePatternSet& patterns);

// O3: Orbit preparation and evaluation split
std::unique_ptr<mlir::Pass> createOrbitPositionSplitPass();
void populateOrbitPositionSplitPatterns(mlir::RewritePatternSet& patterns);

// O4: Elevation strength reduction
std::unique_ptr<mlir::Pass> createElevationStrengthReductionPass();
void populateElevationStrengthReductionPatterns(mlir::RewritePatternSet& patterns);

// Predictive visibility step skipping (serial -O2 only).
std::unique_ptr<mlir::Pass> createStepSkipPass();

// Geometric visibility predicate pruning (-O2).
std::unique_ptr<mlir::Pass> createVisibilityPrunePass();

// O5: Kepler solver specialization
std::unique_ptr<mlir::Pass> createKeplerSpecializationPass();

// O6: Mem2Reg Lite (safe stack slot promotion)
std::unique_ptr<mlir::Pass> createMem2RegLitePass();

// O7: When condition hoisting
std::unique_ptr<mlir::Pass> createWhenConditionHoistingPass();

// O8: Parallel sweep lowering
std::unique_ptr<mlir::Pass> createParallelSweepPass(bool enableParallel = true);

// Register pattern rewrites into pattern set
void populateDomainOptimizationPatterns(mlir::RewritePatternSet& patterns);

// Register passes with the MLIR pass registry
void registerVyomaPasses();

// Pipeline configuration options
struct PipelineOptions : public mlir::PassPipelineOptions<PipelineOptions> {
    Option<bool> enableDomainOpts{*this, "enable-domain-opts", llvm::cl::desc("Enable domain optimizations (O1-O5, O7)"), llvm::cl::init(true)};
    Option<bool> enableStandardOpts{*this, "enable-standard-opts", llvm::cl::desc("Enable standard MLIR optimizations (O6)"), llvm::cl::init(true)};
    Option<bool> enableParallel{*this, "enable-parallel", llvm::cl::desc("Enable parallel sweep loop execution (O8)"), llvm::cl::init(false)};
    Option<int> optLevel{*this, "opt-level", llvm::cl::desc("Optimization level (0, 1, 2)"), llvm::cl::init(2)};
};

// Build the complete optimization pipeline
void buildVyomaOptimizationPipeline(mlir::OpPassManager& pm, const PipelineOptions& options = {});

} // namespace vyoma::opt
