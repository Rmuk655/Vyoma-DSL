// comments.vy -- comments and line tracking (plan 2.6, 6)
// a line comment on its own line
Int a = 1; // trailing line comment
Int b = 2;

/* single-line block comment */
Int c = 3;

x /* inline block */ y

/* block comment
   spanning
   several lines */
Int line_check_after_block = 4;

/** doc-style comment **/
/* stars * and / slashes inside */
/* contains // line comment marker */
// contains /* block start marker
Int after_line_comment = 5;

/**/
/***/

// comment markers inside strings are not comments
String s1 = "// not a comment";
String s2 = "/* not a comment */";

// division is not a comment
Double q = a / b;
Double r = a/b;

/* multi-line comment
   then a token on the closing line */ marker_same_line
marker_next_line

// last line is a comment without a trailing newline
// final comment, no newline at EOF