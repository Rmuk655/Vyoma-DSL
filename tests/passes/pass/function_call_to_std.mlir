module {
  func.func private @orbit_kernel(i64) -> i64

  func.func @main(%value: i64) -> i64 {
    %result = "vyoma.call"(%value) <{arg_names = ["value"], callee = "orbit_kernel"}>
      : (i64) -> i64
    return %result : i64
  }
}
