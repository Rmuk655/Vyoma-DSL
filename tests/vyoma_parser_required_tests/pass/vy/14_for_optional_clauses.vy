// Required: for loops with init, condition, and step independently omitted.
for (Int i = 0; i < 10; i += 1) {
    consume(i);
}
for (; ready; ) {
    wait_once();
}
for (Int j = 0; ; j += 1) {
    if (j > 4) {
        break;
    }
}
for (; ; ) {
    continue;
}
