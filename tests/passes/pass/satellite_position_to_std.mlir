module {
  func.func @main(%satellite: memref<16xf64>, %epoch: f64) -> f64 {
    %position = "vyoma.sat_position"(%satellite, %epoch) <{ecc_class = 1 : i64}>
      : (memref<16xf64>, f64) -> !vyoma.vector<eci>
    %distance = "vyoma.distance"(%position, %position)
      : (!vyoma.vector<eci>, !vyoma.vector<eci>) -> f64
    return %distance : f64
  }
}
