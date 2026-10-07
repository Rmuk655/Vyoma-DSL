// unterminated_block_comment.vy -- FAIL: unterminated block comment (plan 4)
// A block comment that is never closed before the end of the file.
// The error should report the position where the comment STARTED.
// Expected errors: see unterminated_block_comment.expected

// valid code before the comment
Int before = 1;
// the comment below starts mid-line and never ends
Double x = 2.0; /* this comment never ends
 still inside the comment
 Int hidden = 3;
