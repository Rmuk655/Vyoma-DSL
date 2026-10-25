CXX := g++

BUILD_DIR := build
CXXFLAGS := -std=c++17 -Iinclude -Isrc -Isrc/parser -I$(BUILD_DIR)
LEXER_SRC := src/lexer/lexer.l
LEXER_OUT := $(BUILD_DIR)/lexer.yy.cc

PARSER_Y := src/parser/parser.y
PARSER_SRC := $(BUILD_DIR)/vyoma.tab.cc
PARSER_HDR := $(BUILD_DIR)/vyoma.tab.h

TARGET := $(BUILD_DIR)/vyoma

HEADERS := $(shell find src include -type f \( -name '*.hpp' -o -name '*.h' \))

SOURCES := \
	src/driver/main.cpp \
	src/driver/lexer_adapter.cpp \
	$(LEXER_OUT) \
	$(PARSER_SRC)

.PHONY: all clean test check-tools

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(PARSER_SRC) $(PARSER_HDR): $(PARSER_Y) | $(BUILD_DIR)
	bison -Wcounterexamples -d -o $(PARSER_SRC) --defines=$(PARSER_HDR) $<

$(LEXER_OUT): $(LEXER_SRC) $(PARSER_HDR) | $(BUILD_DIR)
	flex -o $@ $<

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

clean:
	rm -rf $(BUILD_DIR)

LEXER_TESTS := tests/run_lexer_tests.sh
PARSER_TESTS := tests/run_parser_tests.sh
VYOMA_PARSER_TESTS := tests/run_vyoma_parser_tests.sh
AST_TESTS := tests/run_ast_tests.sh
SEMANTIC_TESTS := tests/run_semantic_tests.sh
OPTIMIZED_AST_TESTS := tests/run_optimized_ast_tests.sh

# make test             -> lexer + parser + ast + semantic suites
# make test TEST=units  -> only tests whose name contains "units"
test: $(TARGET)
	@rc=0; \
	$(LEXER_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	$(PARSER_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	$(VYOMA_PARSER_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	$(AST_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	$(SEMANTIC_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	$(OPTIMIZED_AST_TESTS) -b $(TARGET) $(TEST) || rc=1; \
	exit $$rc

# make check-tools          -> are the build tools installed?  (make check-tools BACKEND=1 also checks MLIR 21)
check-tools:
	@scripts/check-requirements.sh $(if $(BACKEND),--backend,)