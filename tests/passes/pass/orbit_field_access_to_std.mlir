module {
  func.func @main(%orb: vector<7xf64>) -> (f64, f64, f64, f64) {
    %fa = "vyoma.get_field"(%orb) <{field = "a"}> : (vector<7xf64>) -> f64
    %fe = "vyoma.get_field"(%orb) <{field = "e"}> : (vector<7xf64>) -> f64
    %fi = "vyoma.get_field"(%orb) <{field = "i"}> : (vector<7xf64>) -> f64
    %fraan = "vyoma.get_field"(%orb) <{field = "raan"}> : (vector<7xf64>) -> f64
    return %fa, %fe, %fi, %fraan : f64, f64, f64, f64
  }
}
