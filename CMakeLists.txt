cmake_minimum_required(VERSION 3.16)

project(vyoma LANGUAGES CXX)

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
    find_package(MLIR REQUIRED CONFIG)
    message(STATUS "Using MLIRConfig.cmake in: ${MLIR_DIR}")
    message(STATUS "Using LLVMConfig.cmake in: ${LLVM_DIR}")
    # backend targets (vyoma-opt, dialect, passes, lowering) are added here by the Toolchain workstream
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

add_executable(vyoma
    src/driver/main.cpp
    src/driver/lexer_adapter.cpp
    ${FLEX_VyomaLexer_OUTPUTS}
    ${BISON_VyomaParser_OUTPUTS}
)

target_include_directories(vyoma PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/parser
    ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_lexer_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_parser_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_vyoma_parser_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_ast_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_semantic_tests.sh
            -b $<TARGET_FILE:vyoma>
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_optimized_ast_tests.sh
            -b $<TARGET_FILE:vyoma>
    DEPENDS vyoma
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
