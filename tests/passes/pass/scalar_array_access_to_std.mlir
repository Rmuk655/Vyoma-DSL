module {
  func.func @main(%array: memref<?xf64>, %index: i64, %value: f64) -> f64 {
    "vyoma.set_index"(%array, %index, %value)
      : (memref<?xf64>, i64, f64) -> ()
    %result = "vyoma.index"(%array, %index)
      : (memref<?xf64>, i64) -> f64
    return %result : f64
  }
}
