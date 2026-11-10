module {
  func.func @main() -> f64 {
    %text = "vyoma.const_string"() <{value = "2000-01-01T12:00:00Z"}>
      : () -> !vyoma.string
    "vyoma.print"(%text) <{type_name = "val"}> : (!vyoma.string) -> ()
    "vyoma.print_str"(%text) : (!vyoma.string) -> ()
    %epoch = "vyoma.construct"(%text) <{arg_names = [""]}>
      : (!vyoma.string) -> f64
    return %epoch : f64
  }
}
