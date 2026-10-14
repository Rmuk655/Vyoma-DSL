// Required fail: 'in' is missing between axis name and expression.
sweep (item items) over (t in window) {
    inspect(item, t);
}
