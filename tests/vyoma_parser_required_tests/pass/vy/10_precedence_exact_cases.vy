// Required precedence expressions from parser-plan §8.
Double arithmetic = a + b * c;
Double member_unary = -x.y;
Boolean logical = !a && b || c;
Boolean comparisons = a < b == c < d;
TimeGrid range = x to y step z;
Distance mixed_units = 1500.0m + 2.5km;
