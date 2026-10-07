// integer_overflow.vy -- FAIL: integer out of range (plan 2.4, 4)
// INT_LIT must fit in long long: max is 9223372036854775807.
// Covers: boundary value (valid), boundary + 1 (error), a much larger value (error).
// Expected errors: see integer_overflow.expected

// largest valid Int: no error
Int ok = 9223372036854775807;
// one past the maximum: error
Int bad1 = 9223372036854775808;
// far past the maximum: error
Int bad2 = 99999999999999999999;
// lexing continues: no error
Int ok2 = 0;
