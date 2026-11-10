module {
  func.func @main() -> f64 {
    %sats = arith.constant 24 : i64
    %planes = arith.constant 6 : i64
    %inc = arith.constant 9.250000e-01 : f64
    %alt = arith.constant 5.500000e+05 : f64
    %walker = "vyoma.call"(%alt, %inc, %planes, %sats) <{arg_names = ["alt", "inc", "planes", "sats"], callee = "WalkerDelta"}> : (f64, f64, i64, i64) -> !vyoma.constellation
    %tle_path = "vyoma.const_string"() <{value = "fleet.tle"}> : () -> !vyoma.string
    %tle = "vyoma.call"(%tle_path) <{arg_names = [""], callee = "LoadTLE"}> : (!vyoma.string) -> !vyoma.constellation
    %station_path = "vyoma.const_string"() <{value = "stations.csv"}> : () -> !vyoma.string
    %stations = "vyoma.call"(%station_path) <{arg_names = [""], callee = "LoadGroundStations"}> : (!vyoma.string) -> !vyoma.ground_network
    %zero = arith.constant 0 : i64
    %first_sat = "vyoma.index"(%walker, %zero) : (!vyoma.constellation, i64) -> !vyoma.satellite
    %sat_mass = "vyoma.get_field"(%first_sat) <{field = "mass"}> : (!vyoma.satellite) -> f64
    %first_tle_sat = "vyoma.index"(%tle, %zero) : (!vyoma.constellation, i64) -> !vyoma.satellite
    %tle_mass = "vyoma.get_field"(%first_tle_sat) <{field = "mass"}> : (!vyoma.satellite) -> f64
    %first_station = "vyoma.index"(%stations, %zero) : (!vyoma.ground_network, i64) -> !vyoma.ground_asset
    %station_latitude = "vyoma.get_field"(%first_station) <{field = "latitude"}> : (!vyoma.ground_asset) -> f64
    %masses = arith.addf %sat_mass, %tle_mass : f64
    %total = arith.addf %masses, %station_latitude : f64
    return %total : f64
  }
}
