// unknown_character.vy -- FAIL: unknown character (plan 4)
// Each bad character gives one "unknown character" error; lexing continues.
// Covers: column 1, mid-line, before a number, leading underscore (plan 7 #5),
//         lone & and |, backtick, ^ ~ ?
// Expected errors: see unknown_character.expected

// bad character in column 1
@
// bad character mid-line
Int a = 1; # trailing
// bad character right before a number
Double c = $5.0;
// leading underscore is not allowed in identifiers
Int _hidden = 1;
// lone & and | are not tokens (only && and ||)
Boolean ok = a & b | c;
// other stray characters
String t = `x`;
Int d = a ^ b ~ c ? d;
// lexing must still work after all the errors
Int last = 9;
