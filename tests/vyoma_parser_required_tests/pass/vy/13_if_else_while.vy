// Required: braced if/else-if/else and while statements.
Int value = 0;
if (value < 0) {
    value = -value;
} else if (value == 0) {
    value = 1;
} else {
    value += 1;
}
while (value < 10) {
    value += 1;
}
