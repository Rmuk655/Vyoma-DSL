module {
  func.func @main(%latitude: f64, %longitude: f64, %altitude: f64,
                  %min_elevation: f64, %label: !vyoma.string,
                  %updated_altitude: f64) -> f64 {
    %station = "vyoma.construct"(%latitude, %longitude, %altitude,
                                   %min_elevation, %label)
      <{arg_names = ["latitude", "longitude", "altitude", "min_elevation", "label"]}>
      : (f64, f64, f64, f64, !vyoma.string) -> !vyoma.ground_station
    %target = "vyoma.construct"(%latitude, %longitude, %altitude, %label)
      <{arg_names = ["latitude", "longitude", "altitude", "label"]}>
      : (f64, f64, f64, !vyoma.string) -> !vyoma.target

    "vyoma.set_field"(%station, %updated_altitude) <{field = "altitude"}>
      : (!vyoma.ground_station, f64) -> ()
    %station_latitude = "vyoma.get_field"(%station) <{field = "latitude"}>
      : (!vyoma.ground_station) -> f64
    %station_longitude = "vyoma.get_field"(%station) <{field = "longitude"}>
      : (!vyoma.ground_station) -> f64
    %station_altitude = "vyoma.get_field"(%station) <{field = "altitude"}>
      : (!vyoma.ground_station) -> f64
    %station_min_elevation = "vyoma.get_field"(%station) <{field = "min_elevation"}>
      : (!vyoma.ground_station) -> f64
    %target_altitude = "vyoma.get_field"(%target) <{field = "altitude"}>
      : (!vyoma.target) -> f64
    %target_min_elevation = "vyoma.get_field"(%target) <{field = "min_elevation"}>
      : (!vyoma.target) -> f64

    %sum0 = arith.addf %station_latitude, %station_longitude : f64
    %sum1 = arith.addf %sum0, %station_altitude : f64
    %sum2 = arith.addf %sum1, %station_min_elevation : f64
    %sum3 = arith.addf %sum2, %target_altitude : f64
    %result = arith.addf %sum3, %target_min_elevation : f64
    return %result : f64
  }
}
