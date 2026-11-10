module {
  func.func @main(%fov: vector<3xf64>) -> f64 {
    %angle = "vyoma.get_field"(%fov) <{field = "half_angle"}> : (vector<3xf64>) -> f64
    return %angle : f64
  }
}
