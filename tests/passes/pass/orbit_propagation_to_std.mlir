module {
  func.func @main(%satellite: memref<16xf64>, %epoch: f64) -> f64 {
    %prep = "vyoma.orbit_prep"(%satellite) <{ecc_class = 1 : i64}>
      : (memref<16xf64>) -> !vyoma.orbit_prep
    %position = "vyoma.orbit_eval"(%prep, %epoch) <{solver_mode = "unrolled_fixed8"}>
      : (!vyoma.orbit_prep, f64) -> !vyoma.vector<eci>
    %distance = "vyoma.distance"(%position, %position)
      : (!vyoma.vector<eci>, !vyoma.vector<eci>) -> f64
    return %distance : f64
  }
}
