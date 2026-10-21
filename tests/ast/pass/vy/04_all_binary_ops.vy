// AST test: every binary operator produces the correct BinOp enum value.
// Add=0, Sub=1, Mul=2, Div=3, Mod=4, Eq=5, Neq=6, Lt=7, Le=8, Gt=9, Ge=10, And=11, Or=12
Int r_add = a + b;
Int r_sub = a - b;
Int r_mul = a * b;
Int r_div = a / b;
Int r_mod = a % b;
Boolean r_eq  = a == b;
Boolean r_neq = a != b;
Boolean r_lt  = a < b;
Boolean r_le  = a <= b;
Boolean r_gt  = a > b;
Boolean r_ge  = a >= b;
Boolean r_and = a && b;
Boolean r_or  = a || b;

