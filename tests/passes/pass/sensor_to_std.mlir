module {
  func.func private @consume_att(vector<2xf64>)

  func.func @main(%half_angle: f64) -> (f64, f64) {
    %fov = "vyoma.call"(%half_angle) <{arg_names = ["half_angle"], callee = "FOV::Circular"}> : (f64) -> !vyoma.fov
    %sensor = "vyoma.construct"(%fov) <{arg_names = ["fov"]}> : (!vyoma.fov) -> !vyoma.sensor
    %range = "vyoma.get_field"(%sensor) <{field = "range_limit"}> : (!vyoma.sensor) -> f64
    %none = "vyoma.symbol"() <{name = "Sensor::None"}> : () -> !vyoma.sensor
    %none_range = "vyoma.get_field"(%none) <{field = "range_limit"}> : (!vyoma.sensor) -> f64
    %att = "vyoma.symbol"() <{name = "AttitudeLaw::SunPointing"}> : () -> !vyoma.attitude_law
    "vyoma.call"(%att) <{arg_names = [""], callee = "consume_att"}> : (!vyoma.attitude_law) -> ()
    return %range, %none_range : f64, f64
  }
}
