// AST test: sweep — 1D spatial, 1D temporal, N-D cross-product.
// 1D spatial loop
sweep (item in items) {
    inspect(item);
}

// 1D temporal loop
sweep over (t in window) {
    record(t);
}

// N-D cross-product: spatial + temporal
sweep (s in fleet, g in network) over (t in window) {
    observe(s, g, t);
}

