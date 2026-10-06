// TokenInfo.h -- what the lexer hands to the parser (or to the fake-parser driver).
// The lexer team may change this; the driver only needs these fields.
#pragma once
#include <string>

namespace vyoma
{

    struct Token
    {
        enum class ValueType
        {
            None,
            Int,
            Double,
            Unit
        };

        int kind = 0;       // token kind; 0 means end of file
        std::string lexeme; // raw text as written, e.g. "500.0km"
        int line = 0;       // 1-based
        int col = 0;        // 1-based

        ValueType vtype = ValueType::None;
        long long int_value = 0; // INT_LIT
        double num_value = 0.0;  // DOUBLE_LIT, or the number part of a unit literal
        std::string unit;        // unit exactly as written ("km", "min", ...)
    };

} // namespace vyoma