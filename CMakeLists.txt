cmake_minimum_required(VERSION 3.16)

project(vyoma LANGUAGES C CXX)
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(FLEX REQUIRED)
find_package(BISON REQUIRED)

# Backend (MLIR/LLVM 21). OFF by default so the front end builds without MLIR.
#   cmake -S . -B build -DVYOMA_BUILD_BACKEND=ON
option(VYOMA_BUILD_BACKEND "Build the MLIR backend (needs libmlir-21-dev, see requirements.txt)" OFF)
if(VYOMA_BUILD_BACKEND)
    set(MLIR_DIR "/usr/lib/llvm-21/lib/cmake/mlir" CACHE PATH "MLIR CMake package")
    set(LLVM_DIR "/usr/lib/llvm-21/lib/cmake/llvm" CACHE PATH "LLVM CMake package")
    find_package(LLVM REQUIRED CONFIG)
    find_package(MLIR REQUIRED CONFIG)
    if(NOT LLVM_VERSION_MAJOR EQUAL 21)
        message(FATAL_ERROR "Vyoma requires LLVM 21, found LLVM ${LLVM_VERSION_MAJOR}")
    endif()
    # conda-forge's MLIRConfigVersion.cmake leaves the version empty (found as 0). MLIRConfig.cmake
    # itself requires the exact LLVM version it was built with, so the LLVM version is MLIR's.
    if(NOT MLIR_VERSION_MAJOR)
        set(MLIR_VERSION_MAJOR ${LLVM_VERSION_MAJOR})
    endif()
    if(NOT MLIR_VERSION_MAJOR EQUAL 21)
        message(FATAL_ERROR "Vyoma requires MLIR 21, found MLIR ${MLIR_VERSION_MAJOR}")
    endif()
    find_program(VYOMA_MLIR_TRANSLATE_EXECUTABLE
        NAMES mlir-translate-21 mlir-translate
        HINTS "${LLVM_TOOLS_BINARY_DIR}"
    )
    find_program(VYOMA_CLANG_EXECUTABLE
        NAMES clang-21 clang
        HINTS "${LLVM_TOOLS_BINARY_DIR}"
    )
    if(NOT VYOMA_MLIR_TRANSLATE_EXECUTABLE)
        message(FATAL_ERROR "mlir-translate was not found; install the MLIR 21 tools")
    endif()
    if(NOT VYOMA_CLANG_EXECUTABLE)
        message(FATAL_ERROR "clang was not found; install Clang 21 or set VYOMA_CLANG_EXECUTABLE")
    endif()
    # MLIR's package config does not automatically add its helper-module
    # directory to CMAKE_MODULE_PATH on all distributions (notably Ubuntu).
    list(APPEND CMAKE_MODULE_PATH "${MLIR_CMAKE_DIR}" "${LLVM_CMAKE_DIR}")
    # AddMLIR's TableGen helpers rely on functions provided by AddLLVM.
    include(AddLLVM)
    include(TableGen)
    include(AddMLIR)
    if(TARGET MLIR)
        set(MLIR_LINK_MLIR_DYLIB ON)
    endif()
    # Make LLVM/MLIR TableGen includes (e.g. mlir/IR/OpBase.td) visible.
    include_directories(${LLVM_INCLUDE_DIRS} ${MLIR_INCLUDE_DIRS})
    message(STATUS "Using MLIRConfig.cmake in: ${MLIR_DIR}")
    message(STATUS "Using LLVMConfig.cmake in: ${LLVM_DIR}")

    set(LLVM_TARGET_DEFINITIONS ${CMAKE_CURRENT_SOURCE_DIR}/src/dialect/Vyoma.td)
    mlir_tablegen(VyomaOps.h.inc -gen-op-decls)
    mlir_tablegen(VyomaOps.cpp.inc -gen-op-defs)
    add_public_tablegen_target(VyomaOpsIncGen)

    add_library(vyoma_dialect STATIC src/dialect/VyomaDialect.cpp)
    add_dependencies(vyoma_dialect VyomaOpsIncGen)
    target_compile_options(vyoma_dialect PRIVATE -fno-rtti)
    target_include_directories(vyoma_dialect PUBLIC
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    mlir_target_link_libraries(vyoma_dialect PUBLIC MLIRIR)

    # Optimization passes (O1-O8)
    add_library(vyoma_passes STATIC
        src/passes/OrbitSplit.cpp
        src/passes/SweepSchedule.cpp
        src/passes/PerAxisTabulation.cpp
        src/passes/StrengthReduction.cpp
        src/passes/StepSkip.cpp
        src/passes/VisibilityPrune.cpp
        src/passes/KeplerSpecialize.cpp
        src/passes/Mem2RegLite.cpp
        src/passes/WhenHoisting.cpp
        src/passes/ParallelSweep.cpp
        src/passes/PassPipeline.cpp
    )
    add_dependencies(vyoma_passes VyomaOpsIncGen)
    target_compile_options(vyoma_passes PRIVATE -fno-rtti)
    target_include_directories(vyoma_passes PUBLIC
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(vyoma_passes PUBLIC vyoma_dialect)
    mlir_target_link_libraries(vyoma_passes PUBLIC
        MLIRArithDialect
        MLIRSCFDialect
        MLIRMemRefDialect
        MLIRVectorDialect
        MLIRTransforms
        MLIRPass
    )

    # Backend lowering
    add_library(vyoma_lowering STATIC
        src/lowering/TypeConverter.cpp
        src/lowering/ConvertStandardToLLVM.cpp
        src/lowering/kernels.cpp
        src/lowering/SweepToLoops.cpp
        src/lowering/VyomaToStd.cpp
    )
    add_dependencies(vyoma_lowering VyomaOpsIncGen)
    target_compile_options(vyoma_lowering PRIVATE -fno-rtti)
    target_include_directories(vyoma_lowering PUBLIC
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(vyoma_lowering PUBLIC vyoma_dialect)
    mlir_target_link_libraries(vyoma_lowering PUBLIC
        MLIRArithDialect
        MLIRArithToLLVM
        MLIRBufferizationDialect
        MLIRBufferizationPipelines
        MLIRBufferizationTransforms
        MLIRControlFlowDialect
        MLIRControlFlowToLLVM
        MLIRFuncToLLVM
        MLIRFuncDialect
        MLIRLLVMDialect
        MLIRMathToLLVM
        MLIRMathToLibm
        MLIRMathDialect
        MLIRMemRefToLLVM
        MLIRMemRefDialect
        MLIRMemRefTransforms
        MLIRAffineDialect
        MLIRAffineToStandard
        MLIRPass
        MLIRReconcileUnrealizedCasts
        MLIRSCFToControlFlow
        MLIRSCFDialect
        MLIRVectorToLLVM
        MLIRVectorDialect
        MLIRTransforms
    )

    # Standalone vyoma-opt tool
    add_executable(vyoma-opt
        src/mlirtool/vyoma_opt.cpp
    )
    add_dependencies(vyoma-opt VyomaOpsIncGen)
    target_compile_options(vyoma-opt PRIVATE -fno-rtti)
    target_include_directories(vyoma-opt PUBLIC
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(vyoma-opt PRIVATE
        vyoma_passes
        vyoma_lowering
        vyoma_dialect
        MLIRMlirOptMain
    )
    mlir_target_link_libraries(vyoma-opt PRIVATE
        MLIRArithDialect
        MLIRFuncDialect
        MLIRMathDialect
        MLIRMemRefDialect
        MLIRSCFDialect
        MLIRVectorDialect
    )
endif()

set(PARSER_Y
    ${CMAKE_CURRENT_SOURCE_DIR}/src/parser/parser.y
)

set(LEXER_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lexer/lexer.l
)

BISON_TARGET(VyomaParser ${PARSER_Y}
    ${CMAKE_CURRENT_BINARY_DIR}/vyoma.tab.cpp
    DEFINES_FILE ${CMAKE_CURRENT_BINARY_DIR}/vyoma.tab.h
    COMPILE_FLAGS "-Wcounterexamples"
)

FLEX_TARGET(VyomaLexer ${LEXER_SRC}
    ${CMAKE_CURRENT_BINARY_DIR}/lexer.yy.cpp
)

ADD_FLEX_BISON_DEPENDENCY(VyomaLexer VyomaParser)

# Vyoma runtime library (C runtime)
add_library(vyoma_rt STATIC runtime/vyoma_rt.c)
target_include_directories(vyoma_rt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/runtime)
target_link_libraries(vyoma_rt PUBLIC m)

if(BUILD_TESTING)
    add_executable(vyoma_rt_cartesian_state_test
        tests/runtime/cartesian_state_validation.c
    )
    target_link_libraries(vyoma_rt_cartesian_state_test PRIVATE vyoma_rt)
    add_test(NAME vyoma_rt_cartesian_state_test
        COMMAND vyoma_rt_cartesian_state_test
    )
    add_executable(vyoma_rt_domain_matrix_test
        tests/runtime/domain_matrix_runtime.c
    )
    target_link_libraries(vyoma_rt_domain_matrix_test PRIVATE vyoma_rt)
    add_test(NAME vyoma_rt_domain_matrix_test
        COMMAND vyoma_rt_domain_matrix_test
    )
endif()

add_executable(vyoma
    src/driver/main.cpp
    src/driver/lexer_adapter.cpp
    ${FLEX_VyomaLexer_OUTPUTS}
    ${BISON_VyomaParser_OUTPUTS}
)

if(VYOMA_BUILD_BACKEND)
    target_sources(vyoma PRIVATE
        src/mlirgen/mlirgen.cpp
        src/driver/llvm_emitter.cpp
    )
    target_compile_definitions(vyoma PRIVATE
        VYOMA_BUILD_BACKEND=1
        VYOMA_MLIR_TRANSLATE_EXECUTABLE="${VYOMA_MLIR_TRANSLATE_EXECUTABLE}"
        VYOMA_CLANG_EXECUTABLE="${VYOMA_CLANG_EXECUTABLE}"
        VYOMA_RUNTIME_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/runtime/vyoma_rt.c"
    )
    target_link_libraries(vyoma PRIVATE
        vyoma_passes
        vyoma_lowering
        vyoma_dialect
        LLVM
    )
    mlir_target_link_libraries(vyoma PRIVATE
        MLIRArithDialect
        MLIRFuncDialect
        MLIRMathDialect
        MLIRMemRefDialect
        MLIRSCFDialect
        MLIRVectorDialect
        MLIRRewrite
        MLIRTransforms
        MLIRPass
    )
    set_source_files_properties(src/mlirgen/mlirgen.cpp PROPERTIES COMPILE_OPTIONS "-fno-rtti")
endif()

target_include_directories(vyoma PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/parser
    ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(test-frontend
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_lexer_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_parser_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_vyoma_parser_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_ast_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_semantic_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_optimized_ast_tests.sh
            -b $<TARGET_FILE:vyoma>
    DEPENDS vyoma
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# Backend-only tests (need -DVYOMA_BUILD_BACKEND=ON): MLIR goldens and optimization effects.
if(VYOMA_BUILD_BACKEND)
    add_custom_target(test-backend
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_pass_tests.sh
                -b $<TARGET_FILE:vyoma-opt>
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_codegen_tests.sh
                -b $<TARGET_FILE:vyoma>
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_optimization_tests.sh
                -b $<TARGET_FILE:vyoma>
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_regression_tests.py
                -b $<TARGET_FILE:vyoma>
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/demos/run.sh $<TARGET_FILE:vyoma>
        DEPENDS vyoma vyoma-opt
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()
