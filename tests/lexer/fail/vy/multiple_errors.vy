// multiple_errors.vy -- FAIL: several errors in one file (plan 4, 6)
// Checks that the lexer reports every error, keeps going, and gets line:col right.
// Covers: unknown character, unknown unit, integer overflow, bad escape,
//         unterminated string (newline), unterminated string (end of file).
// Final line of the output should be the total error count.
// Expected errors: see multiple_errors.expected

// valid
Int a = 1;
// unknown character in column 1
@
// unknown unit
Double w = 120.0kg;
// integer out of range
Int big = 99999999999999999999;
// bad escape
String bad_escape = "\q";
// unknown character mid-line
Int b = 2; # trailing
// unknown unit
Distance e = 1em;
// unterminated string: newline ends it
String broken = "abc
// valid again
Int c = 3;
// unterminated string at end of file (no trailing newline after it)
String eof_unterminated = "never closed