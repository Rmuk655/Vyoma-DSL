module {
  func.func @vyoma_canon_cse(%arg0: f64, %arg1: f64) -> f64 {
    %c1 = arith.constant 2.000000e+00 : f64
    %c2 = arith.constant 3.000000e+00 : f64
    %dead = arith.addf %c1, %c2 : f64
    %a = arith.addf %arg0, %arg1 : f64
    %b = arith.addf %arg0, %arg1 : f64
    %sum = arith.addf %a, %b : f64
    return %sum : f64
  }
}
