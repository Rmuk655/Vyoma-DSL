// Controlled Lipschitz metric: exact equality at t=4 and the final endpoint t=8.
// This tests the lowering independently of the physical-orbit matcher.
module {
  func.func @vyoma_main() -> i32 {
    %zero = arith.constant 0.0 : f64
    %end = arith.constant 8.0 : f64
    %step = arith.constant 1.0 : f64
    %rate = arith.constant 0.125 : f64
    %mask = arith.constant 0.5 : f64
    %grid = "vyoma.timegrid"(%zero, %end, %step) : (f64, f64, f64) -> !vyoma.timegrid
    "vyoma.sweep"(%grid) <{has_print, has_time, n_axes = 0 : i64}> ({
    ^bb0(%t: f64):
      %el = arith.mulf %t, %rate {skip_metric} : f64
      %visible = arith.cmpf oge, %el, %mask : f64
      scf.if %visible {
        "vyoma.print"(%t) <{type_name = "val"}> : (f64) -> ()
      } {skip_guard}
      vyoma.yield
    }) {skip_min_el = 0.5 : f64, skip_rate = 0.125 : f64} : (!vyoma.timegrid) -> ()
    %rc = arith.constant 0 : i32
    return %rc : i32
  }
}
