// Required: sweep with one, two, and three asset axes and exactly one time axis.
sweep (item in items) over (t in time_window) {
    when (item.enabled) {
        inspect(item, t);
    }
}
sweep (left in left_items, right in right_items) over (t in time_window) {
    when (left.score >= right.score) {
        record(left, right, t);
    }
}
sweep (a in first, b in second, c in third) over (t in window) {
    when (a.ok && b.ok) {
        when (c.ok) {
            record(a, b, c, t);
        }
    }
}
