module {
  func.func @main(%array: memref<?xf64>, %ub: index) {
    %c0 = arith.constant 0 : index
    %c1 = arith.constant 1 : index
    scf.for %iv = %c0 to %ub step %c1 {
      %val = "vyoma.index"(%array, %iv) : (memref<?xf64>, index) -> f64
      "vyoma.print"(%val) <{type_name = "val"}> : (f64) -> ()
    }
    return
  }
}
