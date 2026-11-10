module {
  func.func @main(%count: i64, %value: f64, %visible: i1) {
    "vyoma.print_i64"(%count) : (i64) -> ()
    "vyoma.print_f64"(%value) : (f64) -> ()
    "vyoma.print_bool"(%visible) : (i1) -> ()
    return
  }
}
