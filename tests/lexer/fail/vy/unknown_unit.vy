// unknown_unit.vy -- FAIL: unknown unit suffix (plan 3, 4)
// A number followed by letters whose suffix is not in the unit table.
// Covers: kg, kmx (km + extra letter), em, a long suffix, an integer with a bad suffix.
// Valid units after the errors check that lexing recovers.
// Expected errors: see unknown_unit.expected

// kg is not a unit
Double w = 120.0kg;
// suffix must match the whole word: kmx is not km
Distance d = 5kmx;
// em is not a unit
Distance e = 1em;
// long unknown suffix
Distance f = 10parsec;
// integer with a bad suffix
Int g = 3xyz;
// valid units after the errors
Distance ok = 5km;
Duration ok2 = 5min;
