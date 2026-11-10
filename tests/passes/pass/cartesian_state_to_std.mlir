module {
  func.func private @consume_orbit(vector<7xf64>)

  func.func @main(%position: vector<3xf64>, %velocity: vector<3xf64>) {
    %orbit = "vyoma.call"(%position, %velocity) <{arg_names = ["pos", "vel"], callee = "CartesianState"}>
      : (vector<3xf64>, vector<3xf64>) -> !vyoma.orbit
    "vyoma.call"(%orbit) <{arg_names = [""], callee = "consume_orbit"}>
      : (!vyoma.orbit) -> ()
    return
  }
}
