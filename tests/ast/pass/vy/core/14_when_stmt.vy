// AST test: when statement — simple and nested.
when (flag) {
    action();
}

when (a > b) {
    when (c == d) {
        inner();
    }
}

