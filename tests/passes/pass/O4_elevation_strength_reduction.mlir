module {
  func.func @test_elevation_reduction(%pos: !vyoma.vector<ecef>, %stn: !vyoma.ground_asset, %t: f64) -> i32 {
    %thresh = arith.constant 0.17453292519943295 : f64
    %el = "vyoma.elevation"(%pos, %stn) : (!vyoma.vector<ecef>, !vyoma.ground_asset) -> f64
    %cmp = arith.cmpf oge, %el, %thresh : f64
    scf.if %cmp {
      "vyoma.print"(%t) <{type_name = "val"}> : (f64) -> ()
    }
    %c0_i32 = arith.constant 0 : i32
    return %c0_i32 : i32
  }
}
