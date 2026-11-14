// Semantic error collection. Errors are stored, sorted by position and
// printed together at the end; at most MAX_ERRORS are kept.

#pragma once

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vyoma {
namespace semantic {

struct Diagnostic {
    int line;
    int col;
    std::string message;
    bool is_error;

    // Order by source position for printing.
    bool operator<(const Diagnostic& other) const {
        if (line != other.line) return line < other.line;
        return col < other.col;
    }
};

class Diagnostics {
private:
    std::vector<Diagnostic> diagnostics_;
    int error_count_ = 0;
    static constexpr int MAX_ERRORS = 50;

public:
    void error(int line, int col, const std::string& msg) {
        if (error_count_ >= MAX_ERRORS) {
            return;
        }
        diagnostics_.push_back({line, col, msg, true});
        error_count_++;
    }

    bool has_errors() const {
        return error_count_ > 0;
    }

    int error_count() const {
        return error_count_;
    }

    void print_all() {
        std::sort(diagnostics_.begin(), diagnostics_.end());
        for (const auto& diag : diagnostics_) {
            std::fprintf(stderr, "%d:%d: error: %s\n", diag.line, diag.col, diag.message.c_str());
        }
        if (error_count_ > 0) {
            std::fprintf(stderr, "%d semantic error(s)\n", error_count_);
        }
    }

    void clear() {
        diagnostics_.clear();
        error_count_ = 0;
    }
};

} // namespace semantic
} // namespace vyoma

