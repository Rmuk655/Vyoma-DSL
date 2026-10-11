CXX := g++

BUILD_DIR := build
CXXFLAGS := -std=c++17 -Iinclude -I$(BUILD_DIR)
LEXER_SRC := src/lexer/lexer.l
LEXER_OUT := $(BUILD_DIR)/lexer.yy.cc

PARSER_Y := src/parser/vyoma.y
PARSER_SRC := $(BUILD_DIR)/vyoma.tab.cc
PARSER_HDR := $(BUILD_DIR)/vyoma.tab.h

TARGET := $(BUILD_DIR)/vyoma

SOURCES := \
	src/driver/main.cpp \
	src/driver/lexer_adapter.cpp \
	$(LEXER_OUT) \
	$(PARSER_SRC)

.PHONY: all clean test

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(PARSER_SRC) $(PARSER_HDR): $(PARSER_Y) | $(BUILD_DIR)
	bison -d -o $(PARSER_SRC) --defines=$(PARSER_HDR) $<

$(LEXER_OUT): $(LEXER_SRC) $(PARSER_HDR) | $(BUILD_DIR)
	flex -o $@ $<

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

clean:
	rm -rf $(BUILD_DIR)

TEST_SCRIPT := tests/run_lexer_tests.sh

test: $(TARGET)
	@if [ -n "$(TEST)" ]; then \
		$(TEST_SCRIPT) -b $(TARGET) "$(TEST)"; \
	else \
		$(TEST_SCRIPT) -b $(TARGET); \
	fi
