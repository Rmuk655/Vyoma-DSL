// unterminated_string.vy -- FAIL: unterminated string (plan 4)
// A string with no closing quote before the end of the line.
// The error should point at the opening quote; lexing resumes on the next line.
// (The end-of-file case is the last line of multiple_errors.vy.)
// Expected errors: see unterminated_string.expected

// valid string before the error
String ok = "fine";
// missing closing quote: newline ends the string
String bad = "abc
// this line must lex normally
Int after = 1;
String ok2 = "also fine";
