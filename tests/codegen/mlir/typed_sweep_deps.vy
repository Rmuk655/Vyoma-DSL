Int total = 0;
Int k = 7;
sweep (i in [1, 2], j in [3, 4]) {
    Int a = i * k;
    Int b = j + 1;
    total += a + b;
}
