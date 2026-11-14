CXX := g++

BUILD_DIR := build
CXXFLAGS := -std=c++17 -Isrc -Isrc/parser -I$(BUILD_DIR)
LEXER_SRC := src/lexer/lexer.l
LEXER_OUT := $(BUILD_DIR)/lexer.yy.cc

PARSER_Y := src/parser/parser.y
PARSER_SRC := $(BUILD_DIR)/vyoma.tab.cc
PARSER_HDR := $(BUILD_DIR)/vyoma.tab.h

TARGET := $(BUILD_DIR)/vyoma

HEADERS := $(shell find src -type f \( -name '*.hpp' -o -name '*.h' \))

SOURCES := \
	src/driver/main.cpp \
	src/driver/lexer_adapter.cpp \
	$(LEXER_OUT) \
	$(PARSER_SRC)

.PHONY: all clean test test-all check-tools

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

# make test             -> lexer + parser + ast + semantic + optimized-AST suites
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

# make test-all            -> front end + every backend suite (needs build-backend/vyoma and vyoma-opt); non-zero if any fails
BACKEND_DIR := build-backend
BACKEND_BIN := $(BACKEND_DIR)/vyoma
BACKEND_OPT := $(BACKEND_DIR)/vyoma-opt
test-all:
	@test -x $(BACKEND_BIN) -a -x $(BACKEND_OPT) || { echo "test-all: build the backend first (cmake -S . -B $(BACKEND_DIR) -DVYOMA_BUILD_BACKEND=ON && cmake --build $(BACKEND_DIR))"; exit 1; }
	@rc=0; \
	$(MAKE) --no-print-directory test TEST=$(TEST) || rc=1; \
	bash tests/run_pass_tests.sh -b $(BACKEND_OPT) || rc=1; \
	bash tests/run_codegen_tests.sh -b $(BACKEND_BIN) || rc=1; \
	bash tests/run_optimization_tests.sh -b $(BACKEND_BIN) || rc=1; \
	python3 tests/run_regression_tests.py -b $(BACKEND_BIN) || rc=1; \
	python3 tests/reference/vyoma_ref.py --vyoma $(BACKEND_BIN) || rc=1; \
	bash demos/run.sh $(BACKEND_BIN) || rc=1; \
	exit $$rc

# make check-tools          -> are the build tools installed?  (make check-tools BACKEND=1 also checks MLIR 21)
check-tools:
	@bash scripts/check-requirements.sh $(if $(BACKEND),--backend,)