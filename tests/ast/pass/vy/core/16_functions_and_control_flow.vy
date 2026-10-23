Void log_value(Double value) {
    if (value > 0.0) {
        print(value);
    } else {
        return;
    }
}

Int total = 0;
for (Int index = 0; index < 3; index += 1) {
    total += index;
}
while (total < 10) {
    total += 1;
    if (total == 5) {
        continue;
    }
}
return total;
