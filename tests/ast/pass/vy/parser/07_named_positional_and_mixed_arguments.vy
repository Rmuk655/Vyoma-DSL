// Required: positional calls, named calls, and mixed arguments (semantic checks deferred).
String source = LoadText("input.txt");
Double result = combine(1.0, 2.0);
Double named_result = combine(left: 1.0, right: 2.0);
Double mixed_result = combine(1.0, right: 2.0);
Double chained = values.get(0).scale(factor: 2.0);
