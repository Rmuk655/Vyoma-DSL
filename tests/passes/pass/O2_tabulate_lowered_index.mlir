module {
  func.func private @consume(f64)

  func.func @main(%outer: memref<2xf64>, %inner: memref<3xf64>,
                  %position_eci: !vyoma.vector<eci>,
                  %reference_ecef: !vyoma.vector<ecef>) {
    "vyoma.sweep"(%outer, %inner) <{n_axes = 2 : i64}> ({
    ^bb0(%outer_value: f64, %inner_value: f64):
      %matrix = "vyoma.frame_matrix"(%inner_value)
        : (f64) -> !vyoma.matrix
      %position = "vyoma.rotate"(%matrix, %position_eci)
        : (!vyoma.matrix, !vyoma.vector<eci>) -> !vyoma.vector<ecef>
      %distance = "vyoma.distance"(%position, %reference_ecef)
        : (!vyoma.vector<ecef>, !vyoma.vector<ecef>) -> f64
      func.call @consume(%distance) : (f64) -> ()
      "vyoma.yield"() : () -> ()
    }) : (memref<2xf64>, memref<3xf64>) -> ()
    return
  }
}
