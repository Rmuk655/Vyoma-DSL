Int x = 10;
sweep (i in [1, 2]) {
    when (true) {
        x += i;
    }
}
Int y = x;
