module {
  func.func @vyoma_main() -> i32 {
    %c0_i32 = arith.constant 0 : i32
    %cst = arith.constant 1.000000e+01 : f64
    %cst_0 = arith.constant 0.17364817766693033 : f64
    %cst_1 = arith.constant 1.000000e+00 : f64
    %cst_2 = arith.constant 1.4002776588750507 : f64
    %cst_3 = arith.constant 0.23945917337362202 : f64
    %cst_4 = arith.constant 2.200000e+00 : f64
    %cst_5 = arith.constant 1.000000e+02 : f64
    %cst_6 = arith.constant 0.000000e+00 : f64
    %cst_7 = arith.constant 1.7139133254584316 : f64
    %cst_8 = arith.constant 1.000000e-03 : f64
    %cst_9 = arith.constant 7.000000e+06 : f64
    %alloca = memref.alloca() : memref<f64>
    %alloca_10 = memref.alloca() : memref<f64>
    %0 = "vyoma.call"(%cst_9, %cst_8, %cst_7, %cst_6, %cst_6, %cst_6) <{arg_names = ["a", "e", "i", "raan", "argp", "nu"], callee = "Keplerian", ecc_class = 1 : i64}> : (f64, f64, f64, f64, f64, f64) -> !vyoma.orbit
    %1 = "vyoma.const_string"() <{value = "sat1"}> : () -> !vyoma.string
    %2 = "vyoma.symbol"() <{name = "Sensor::None"}> : () -> !vyoma.sensor
    %3 = "vyoma.symbol"() <{name = "AttitudeLaw::NadirPointing"}> : () -> !vyoma.attitude_law
    %4 = "vyoma.construct"(%0, %1, %cst_5, %cst_4, %2, %3) <{arg_names = ["orbit", "label", "mass", "drag_coefficient", "primary_sensor", "attitude"]}> : (!vyoma.orbit, !vyoma.string, f64, f64, !vyoma.sensor, !vyoma.attitude_law) -> !vyoma.satellite
    %5 = "vyoma.const_string"() <{value = "shar"}> : () -> !vyoma.string
    %6 = "vyoma.construct"(%cst_3, %cst_2, %cst_1, %cst_0, %5) <{arg_names = ["latitude", "longitude", "altitude", "min_elevation", "label"]}> : (f64, f64, f64, f64, !vyoma.string) -> !vyoma.ground_station
    %7 = "vyoma.make_array"(%4) : (!vyoma.satellite) -> !vyoma.array<satellite>
    %8 = "vyoma.cast"(%7) : (!vyoma.array<satellite>) -> !vyoma.constellation
    %9 = "vyoma.make_array"(%6) : (!vyoma.ground_station) -> !vyoma.array<ground_station>
    %10 = "vyoma.cast"(%9) : (!vyoma.array<ground_station>) -> !vyoma.ground_network
    %11 = "vyoma.const_string"() <{value = "2026-10-01T00:00:00Z"}> : () -> !vyoma.string
    %12 = "vyoma.construct"(%11) <{arg_names = [""]}> : (!vyoma.string) -> f64
    %13 = "vyoma.const_string"() <{value = "2026-10-02T00:00:00Z"}> : () -> !vyoma.string
    %14 = "vyoma.construct"(%13) <{arg_names = [""]}> : (!vyoma.string) -> f64
    %15 = "vyoma.timegrid"(%12, %14, %cst) : (f64, f64, f64) -> !vyoma.timegrid
    "vyoma.sweep"(%8, %10, %15) <{has_print, has_time, n_axes = 2 : i64, schedule_order = [0, 1, 2]}> ({
    ^bb0(%arg0: !vyoma.satellite, %arg1: !vyoma.ground_asset, %arg2: f64):
      %16 = "vyoma.orbit_prep"(%arg0) {schedule_level = 0 : i64} : (!vyoma.satellite) -> !vyoma.orbit_prep
      %17 = "vyoma.station_position"(%arg1) {schedule_level = 1 : i64} : (!vyoma.ground_asset) -> !vyoma.vector<ecef>
      %18 = "vyoma.orbit_eval"(%16, %arg2) {schedule_level = 2 : i64} : (!vyoma.orbit_prep, f64) -> !vyoma.vector<eci>
      %19 = "vyoma.frame_matrix"(%arg2) {schedule_level = 2 : i64} : (f64) -> !vyoma.matrix
      %20 = "vyoma.rotate"(%19, %18) {schedule_level = 2 : i64} : (!vyoma.matrix, !vyoma.vector<eci>) -> !vyoma.vector<ecef>
      %21 = "vyoma.sin_elevation"(%20, %arg1) {schedule_level = 2 : i64} : (!vyoma.vector<ecef>, !vyoma.ground_asset) -> f64
      memref.store %21, %alloca_10[] {schedule_level = 2 : i64} : memref<f64>
      %22 = memref.load %alloca_10[] {schedule_level = 2 : i64} : memref<f64>
      %23 = arith.cmpf oge, %22, %cst_0 {schedule_level = 2 : i64} : f64
      scf.if %23 {
        %24 = "vyoma.distance"(%20, %17) : (!vyoma.vector<ecef>, !vyoma.vector<ecef>) -> f64
        memref.store %24, %alloca[] : memref<f64>
        "vyoma.print"(%arg2) <{type_name = "val"}> : (f64) -> ()
        %25 = memref.load %alloca[] : memref<f64>
        "vyoma.print"(%25) <{type_name = "val"}> : (f64) -> ()
      } {schedule_level = 2 : i64}
      vyoma.yield
    }) : (!vyoma.constellation, !vyoma.ground_network, !vyoma.timegrid) -> ()
    return %c0_i32 : i32
  }
}

