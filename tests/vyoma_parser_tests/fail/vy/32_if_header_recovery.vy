// Recovery: a broken if-header must not swallow its block; the real error on line 8 is still reported.
Int f() {
    if (x > ) {
        y = 1;
    }
    return 0;
}
Int h = ;
