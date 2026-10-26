// AST test: operator precedence and associativity.
// * binds tighter than +: a + b * c  =>  Add(a, Mul(b, c))
Double t1 = a + b * c;
// explicit grouping overrides: (a + b) * c  =>  Mul(Add(a, b), c)
Double t2 = (a + b) * c;
// left-associativity: a - b - c  =>  Sub(Sub(a, b), c)
Double t3 = a - b - c;
// comparison: a + b > c * d  =>  Gt(Add(a,b), Mul(c,d))
Boolean t4 = a + b > c * d;
// logical: !x || y && z  =>  Or(Not(x), And(y, z))
Boolean t5 = !x || y && z;

