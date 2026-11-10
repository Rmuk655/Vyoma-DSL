module {
  func.func private @consume(f64)

  func.func @main(%outer: memref<2xf64>, %start: f64, %end: f64, %step: f64,
                  %reference_ecef: !vyoma.vector<ecef>) {
    %grid = "vyoma.timegrid"(%start, %end, %step)
      : (f64, f64, f64) -> !vyoma.timegrid
    %x = arith.constant 1.000000e+00 : f64
    %y = arith.constant 0.000000e+00 : f64
    %z = arith.constant 0.000000e+00 : f64
    %reference = "vyoma.construct"(%x, %y, %z)
      <{arg_names = ["x", "y", "z"]}>
      : (f64, f64, f64) -> !vyoma.vector<eci>
    "vyoma.sweep"(%outer, %grid) <{has_time, n_axes = 1 : i64}> ({
    ^bb0(%outer_value: f64, %epoch: f64):
      %matrix = "vyoma.frame_matrix"(%epoch)
        : (f64) -> !vyoma.matrix
      %rotated = "vyoma.rotate"(%matrix, %reference)
        : (!vyoma.matrix, !vyoma.vector<eci>) -> !vyoma.vector<ecef>
      %distance = "vyoma.distance"(%rotated, %reference_ecef)
        : (!vyoma.vector<ecef>, !vyoma.vector<ecef>) -> f64
      func.call @consume(%distance) : (f64) -> ()
      "vyoma.yield"() : () -> ()
    }) : (memref<2xf64>, !vyoma.timegrid) -> ()
    return
  }
}
