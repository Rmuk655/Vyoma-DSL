// Required fail: sweep body must be a braced block.
sweep (item in items) over (t in window)
    inspect(item, t);
