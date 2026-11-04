module {
  func.func @vyoma_main() -> i32 {
    %alloca = memref.alloca() : memref<f64>
    %cst = arith.constant 7.000000e+06 : f64
    %cst_0 = arith.constant 1.000000e-03 : f64
    %cst_1 = arith.constant 1.7139133254584316 : f64
    %cst_2 = arith.constant 0.000000e+00 : f64
    %cst_3 = arith.constant 0.000000e+00 : f64
    %cst_4 = arith.constant 0.000000e+00 : f64
    %0 = "vyoma.call"(%cst, %cst_0, %cst_1, %cst_2, %cst_3, %cst_4) <{arg_names = ["a", "e", "i", "raan", "argp", "nu"], callee = "Keplerian"}> : (f64, f64, f64, f64, f64, f64) -> !vyoma.orbit
    %1 = "vyoma.const_string"() <{value = "sat1"}> : () -> !vyoma.string
    %cst_5 = arith.constant 1.000000e+02 : f64
    %cst_6 = arith.constant 2.200000e+00 : f64
    %2 = "vyoma.symbol"() <{name = "Sensor::None"}> : () -> !vyoma.sensor
    %3 = "vyoma.symbol"() <{name = "AttitudeLaw::NadirPointing"}> : () -> !vyoma.attitude_law
    %4 = "vyoma.construct"(%0, %1, %cst_5, %cst_6, %2, %3) <{arg_names = ["orbit", "label", "mass", "drag_coefficient", "primary_sensor", "attitude"]}> : (!vyoma.orbit, !vyoma.string, f64, f64, !vyoma.sensor, !vyoma.attitude_law) -> !vyoma.satellite
    %cst_7 = arith.constant 0.23945917337362202 : f64
    %cst_8 = arith.constant 1.4002776588750507 : f64
    %cst_9 = arith.constant 1.000000e+00 : f64
    %cst_10 = arith.constant 0.17453292519943295 : f64
    %5 = "vyoma.const_string"() <{value = "shar"}> : () -> !vyoma.string
    %6 = "vyoma.construct"(%cst_7, %cst_8, %cst_9, %cst_10, %5) <{arg_names = ["latitude", "longitude", "altitude", "min_elevation", "label"]}> : (f64, f64, f64, f64, !vyoma.string) -> !vyoma.ground_station
    %7 = "vyoma.make_array"(%4) : (!vyoma.satellite) -> !vyoma.array<satellite>
    %8 = "vyoma.cast"(%7) : (!vyoma.array<satellite>) -> !vyoma.constellation
    %9 = "vyoma.make_array"(%6) : (!vyoma.ground_station) -> !vyoma.array<ground_station>
    %10 = "vyoma.cast"(%9) : (!vyoma.array<ground_station>) -> !vyoma.ground_network
    %11 = "vyoma.const_string"() <{value = "2026-10-01T00:00:00Z"}> : () -> !vyoma.string
    %12 = "vyoma.construct"(%11) <{arg_names = [""]}> : (!vyoma.string) -> f64
    %13 = "vyoma.const_string"() <{value = "2026-10-02T00:00:00Z"}> : () -> !vyoma.string
    %14 = "vyoma.construct"(%13) <{arg_names = [""]}> : (!vyoma.string) -> f64
    %cst_11 = arith.constant 6.000000e+01 : f64
    %15 = "vyoma.timegrid"(%12, %14, %cst_11) : (f64, f64, f64) -> !vyoma.timegrid
    "vyoma.sweep"(%8, %10, %15) <{has_print, has_time, n_axes = 2 : i64}> ({
    ^bb0(%arg0: !vyoma.satellite, %arg1: !vyoma.ground_asset, %arg2: f64):
      %16 = "vyoma.sat_position"(%arg0, %arg2) : (!vyoma.satellite, f64) -> !vyoma.vector<eci>
      %17 = "vyoma.symbol"() <{name = "Frame::ECEF"}> : () -> !vyoma.frame
      %18 = "vyoma.frame_matrix"(%arg2) : (f64) -> !vyoma.matrix
      %19 = "vyoma.rotate"(%18, %16) : (!vyoma.matrix, !vyoma.vector<eci>) -> !vyoma.vector<ecef>
      %20 = "vyoma.elevation"(%19, %arg1, %arg2) : (!vyoma.vector<ecef>, !vyoma.ground_asset, f64) -> f64
      memref.store %20, %alloca[] : memref<f64>
      %21 = memref.load %alloca[] : memref<f64>
      %22 = "vyoma.get_field"(%arg1) <{field = "min_elevation"}> : (!vyoma.ground_asset) -> f64
      %23 = arith.cmpf oge, %21, %22 : f64
      scf.if %23 {
        %24 = memref.load %alloca[] : memref<f64>
        "vyoma.print"(%24) <{type_name = "val"}> : (f64) -> ()
      }
      vyoma.yield
    }) : (!vyoma.constellation, !vyoma.ground_network, !vyoma.timegrid) -> ()
    %c0_i32 = arith.constant 0 : i32
    return %c0_i32 : i32
  }
}

