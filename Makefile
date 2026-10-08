CXX := g++

BUILD_DIR := build
CXXFLAGS := -std=c++17 -Iinclude -I$(BUILD_DIR)
LEXER_SRC := src/lexer/lexer.l
LEXER_OUT := $(BUILD_DIR)/lexer.yy.cc

# Parser: built only once src/parser/parser.y exists (parser phase),
# so the lexer-only build keeps working. Mirrors CMakeLists.txt.
PARSER_Y := src/parser/parser.y
ifneq ($(wildcard $(PARSER_Y)),)
PARSER_SRC := $(BUILD_DIR)/parser.tab.cc
endif

TARGET := $(BUILD_DIR)/vyoma

SOURCES := \
	src/driver/main.cpp \
	src/driver/lexer_adapter.cpp \
	$(LEXER_OUT) \
	$(PARSER_SRC)

.PHONY: all clean

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(LEXER_OUT): $(LEXER_SRC) | $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)
	flex -o $@ $<

$(BUILD_DIR)/parser.tab.cc: $(PARSER_Y) | $(BUILD_DIR)
	bison -o $@ --defines=$(BUILD_DIR)/parser.tab.hh $<

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

clean:
	rm -rf $(BUILD_DIR)

TEST_SCRIPT := tests/run_lexer_tests.sh

.PHONY: test

test: $(TARGET)
	@if [ -n "$(TEST)" ]; then \
		$(TEST_SCRIPT) -b $(TARGET) "$(TEST)"; \
	else \
		$(TEST_SCRIPT) -b $(TARGET); \
	fi
