cmake_minimum_required(VERSION 3.16)

project(vyoma LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(FLEX REQUIRED)
find_package(BISON REQUIRED)

set(LEXER_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lexer/lexer.l
)

set(LEXER_OUT
    ${CMAKE_CURRENT_BINARY_DIR}/lexer.yy.cc
)

add_custom_command(
    OUTPUT ${LEXER_OUT}
    COMMAND ${FLEX_EXECUTABLE} -o ${LEXER_OUT} ${LEXER_SRC}
    DEPENDS ${LEXER_SRC}
    COMMENT "Generating lexer with Flex"
)

# Parser: generated into the build directory. Until src/parser/parser.y exists
# (parser phase) the target is skipped, so the lexer-only build keeps working.
set(PARSER_Y ${CMAKE_CURRENT_SOURCE_DIR}/src/parser/parser.y)
set(PARSER_SRCS)
if(EXISTS ${PARSER_Y})
    BISON_TARGET(VyomaParser ${PARSER_Y}
        ${CMAKE_CURRENT_BINARY_DIR}/parser.tab.cc
        DEFINES_FILE ${CMAKE_CURRENT_BINARY_DIR}/parser.tab.hh)
    set(PARSER_SRCS ${BISON_VyomaParser_OUTPUTS})
endif()

add_executable(vyoma
    src/driver/main.cpp
    src/driver/lexer_adapter.cpp
    ${LEXER_OUT}
    ${PARSER_SRCS}
)

target_include_directories(vyoma PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_lexer_tests.sh
            -b $<TARGET_FILE:vyoma>
            $(TEST)
    DEPENDS vyoma
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)