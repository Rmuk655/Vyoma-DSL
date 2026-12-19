module {
  func.func private @external(%value: f64) -> f64

  func.func @main(%lhs: f64, %rhs: f64, %condition: i1, %vector: vector<3xf64>) -> f64 {
    %sum = arith.addf %lhs, %rhs : f64
    %root = math.sqrt %sum : f64
    %sine = math.sin %sum : f64
    %cosine = math.cos %sum : f64
    %angle = math.atan2 %sine, %cosine : f64
    %arcsine = math.asin %sine : f64
    %math_result = arith.addf %root, %angle : f64
    %math_result_with_asin = arith.addf %math_result, %arcsine : f64

    %index = arith.constant 1 : index
    %component = vector.extractelement %vector[%index : index] : vector<3xf64>

    %buffer = memref.alloca() : memref<2xf64>
    %slice = memref.subview %buffer[1] [1] [1] : memref<2xf64> to memref<1xf64, strided<[1], offset: 1>>
    %zero = arith.constant 0 : index
    memref.store %component, %slice[%zero] : memref<1xf64, strided<[1], offset: 1>>
    %loaded = memref.load %slice[%zero] : memref<1xf64, strided<[1], offset: 1>>

    // The call inside the branch keeps the scf.if from folding to a select.
    %result = scf.if %condition -> (f64) {
      %called = func.call @external(%loaded) : (f64) -> f64
      scf.yield %called : f64
    } else {
      scf.yield %math_result_with_asin : f64
    }
    return %result : f64
  }
}
