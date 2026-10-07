// bad_string_escape.vy -- FAIL: bad escape in a string (plan 4)
// Only \" \\ \n \t are valid escapes.
// Covers: all valid escapes (no error), an invalid escape alone,
//         an invalid escape after a valid one in the same string.
// Expected errors: see bad_string_escape.expected

// all valid escapes: no error
String a = "ok \" \\ \n \t";
// invalid escape \q
String b = "\q";
// valid \t then invalid \z in the same string
String c = "x\ty\z";
// lexing continues: no error
String d = "fine again";
