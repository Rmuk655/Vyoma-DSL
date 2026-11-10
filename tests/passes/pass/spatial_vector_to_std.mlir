module {
  func.func private @consume_vector(vector<3xf64>)

  func.func @main(%x: f64, %y: f64, %z: f64) {
    %vector = "vyoma.construct"(%z, %x, %y) <{arg_names = ["z", "x", "y"]}>
      : (f64, f64, f64) -> !vyoma.vector<eci>
    "vyoma.call"(%vector) <{arg_names = [""], callee = "consume_vector"}>
      : (!vyoma.vector<eci>) -> ()
    return
  }
}
