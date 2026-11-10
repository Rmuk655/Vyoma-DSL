module {
  func.func @main(%orbit: vector<7xf64>, %matrix: memref<?x?xf64>,
                  %other: memref<?x?xf64>, %vector: vector<3xf64>,
                  %row_a: memref<2xf64>, %row_b: memref<?xf64>,
                  %fill_row: memref<?xf64>,
                  %start: f64, %duration: f64, %step: f64) {
    %size = arith.constant 2 : i64
    %orbit_array = "vyoma.make_array"(%orbit, %orbit)
      : (vector<7xf64>, vector<7xf64>) -> !vyoma.array<orbit>
    %filled = "vyoma.construct"(%size, %orbit) <{arg_names = ["", ""]}>
      : (i64, vector<7xf64>) -> !vyoma.array<orbit>
    %matrix_literal = "vyoma.make_array"(%row_a, %row_b)
      : (memref<2xf64>, memref<?xf64>) -> !vyoma.array<array<f64>>
    %filled_matrix = "vyoma.construct"(%size, %fill_row) <{arg_names = ["", ""]}>
      : (i64, memref<?xf64>) -> !vyoma.array<array<f64>>
    %zero = arith.constant 0 : i64
    %first_orbit = "vyoma.index"(%orbit_array, %zero)
      : (!vyoma.array<orbit>, i64) -> !vyoma.orbit
    "vyoma.set_index"(%filled, %zero, %first_orbit)
      : (!vyoma.array<orbit>, i64, !vyoma.orbit) -> ()
    %states = "vyoma.call"(%orbit, %start, %duration, %step)
      <{arg_names = ["start", "duration", "step"], callee = "propagate", method}>
      : (vector<7xf64>, f64, f64, f64) -> !vyoma.array<orbit>
    %transposed = "vyoma.call"(%matrix)
      <{arg_names = [], callee = "transpose", method}>
      : (memref<?x?xf64>) -> !vyoma.array<array<f64>>
    %product = "vyoma.call"(%matrix, %other)
      <{arg_names = [""], callee = "mult", method}>
      : (memref<?x?xf64>, memref<?x?xf64>) -> !vyoma.array<array<f64>>
    %rotated = "vyoma.call"(%matrix, %vector)
      <{arg_names = [""], callee = "mult", method}>
      : (memref<?x?xf64>, vector<3xf64>) -> !vyoma.vector<eci>
    %determinant = "vyoma.call"(%matrix)
      <{arg_names = [], callee = "det", method}>
      : (memref<?x?xf64>) -> f64
    %inverse = "vyoma.call"(%matrix)
      <{arg_names = [], callee = "inverse", method}>
      : (memref<?x?xf64>) -> !vyoma.array<array<f64>>
    return
  }
}
