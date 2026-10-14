// Required: top-level statements and function definitions; no main() is required.
Int initial = 4;
initial += 2;
Int double_value(Int n) {
    return n * 2;
}
initial = double_value(initial);
report(initial);
