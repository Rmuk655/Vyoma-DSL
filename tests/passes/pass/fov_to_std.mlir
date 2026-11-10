module {
  func.func private @consume_fov(vector<3xf64>)

  func.func @main(%half_angle: f64, %azimuth: f64, %elevation: f64) {
    %circular = "vyoma.call"(%half_angle) <{arg_names = ["half_angle"], callee = "FOV::Circular"}>
      : (f64) -> !vyoma.fov
    %rectangular = "vyoma.call"(%elevation, %azimuth) <{arg_names = ["elevation", "azimuth"], callee = "FOV::Rectangular"}>
      : (f64, f64) -> !vyoma.fov
    "vyoma.call"(%circular) <{arg_names = [""], callee = "consume_fov"}>
      : (!vyoma.fov) -> ()
    "vyoma.call"(%rectangular) <{arg_names = [""], callee = "consume_fov"}>
      : (!vyoma.fov) -> ()
    return
  }
}
