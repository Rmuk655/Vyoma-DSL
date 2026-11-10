module {
  func.func @main(%a: f64, %e: f64, %i: f64, %raan: f64, %argp: f64, %nu: f64) -> f64 {
    %orbit = "vyoma.call"(%a, %e, %i, %raan, %argp, %nu) <{arg_names = ["a", "e", "i", "raan", "argp", "nu"], callee = "Keplerian"}> : (f64, f64, f64, f64, f64, f64) -> !vyoma.orbit
    %label = "vyoma.const_string"() <{value = "satellite"}> : () -> !vyoma.string
    %mass = arith.constant 100.0 : f64
    %drag = arith.constant 2.2 : f64
    %sensor = "vyoma.symbol"() <{name = "Sensor::None"}> : () -> !vyoma.sensor
    %attitude = "vyoma.symbol"() <{name = "AttitudeLaw::NadirPointing"}> : () -> !vyoma.attitude_law
    %satellite = "vyoma.construct"(%orbit, %label, %mass, %drag, %sensor, %attitude) <{arg_names = ["orbit", "label", "mass", "drag_coefficient", "primary_sensor", "attitude"]}> : (!vyoma.orbit, !vyoma.string, f64, f64, !vyoma.sensor, !vyoma.attitude_law) -> !vyoma.satellite
    %stored_orbit = "vyoma.get_field"(%satellite) <{field = "orbit"}> : (!vyoma.satellite) -> !vyoma.orbit
    "vyoma.set_field"(%satellite, %stored_orbit) <{field = "orbit"}> : (!vyoma.satellite, !vyoma.orbit) -> ()
    "vyoma.set_field"(%satellite, %drag) <{field = "drag_coefficient"}> : (!vyoma.satellite, f64) -> ()
    %value = "vyoma.get_field"(%satellite) <{field = "mass"}> : (!vyoma.satellite) -> f64
    return %value : f64
  }
}
