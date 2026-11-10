module {
  func.func @main() {
    %path = "vyoma.const_string"() <{value = "fleet.tle"}> : () -> !vyoma.string
    %fleet = "vyoma.call"(%path) <{arg_names = [""], callee = "LoadTLE"}> : (!vyoma.string) -> !vyoma.constellation
    "vyoma.sweep"(%fleet) <{n_axes = 1 : i64}> ({
    ^bb0(%satellite: !vyoma.satellite):
      %mass = "vyoma.get_field"(%satellite) <{field = "mass"}> : (!vyoma.satellite) -> f64
      "vyoma.print_f64"(%mass) : (f64) -> ()
      vyoma.yield
    }) : (!vyoma.constellation) -> ()
    return
  }
}
