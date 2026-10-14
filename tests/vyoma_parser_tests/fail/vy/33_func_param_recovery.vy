// Recovery: a broken parameter list must not swallow the body; later real errors are still reported.
Int f(Int a { return a; }
Int g(Int b) { return b; }
Int x = ;
