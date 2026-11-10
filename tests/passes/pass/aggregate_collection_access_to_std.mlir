module {
  func.func @main(%satellites: memref<?x16xf64>, %index: i64) -> f64 {
    %satellite = "vyoma.index"(%satellites, %index)
      : (memref<?x16xf64>, i64) -> !vyoma.satellite
    "vyoma.set_index"(%satellites, %index, %satellite)
      : (memref<?x16xf64>, i64, !vyoma.satellite) -> ()
    %mass = "vyoma.get_field"(%satellite) <{field = "mass"}>
      : (!vyoma.satellite) -> f64
    return %mass : f64
  }
}
