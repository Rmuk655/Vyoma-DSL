Int x = 1;
sweep (i in [1, 2]) {
    when (true) {
        x += i;
    }
}
print(x);
