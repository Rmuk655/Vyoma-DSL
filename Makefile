CXX := g++
CXXFLAGS := -std=c++17 -Iinclude

BUILD_DIR := build
LEXER_SRC := src/lexer/lexer.l
LEXER_OUT := $(BUILD_DIR)/lexer.yy.cc

TARGET := $(BUILD_DIR)/vyoma

SOURCES := \
	src/driver/main.cpp \
	src/driver/lexer_adapter.cpp \
	$(LEXER_OUT)

.PHONY: all clean

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(LEXER_OUT): $(LEXER_SRC) | $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)
	flex -o $@ $<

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
