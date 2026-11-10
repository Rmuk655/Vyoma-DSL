module {
  func.func @main(%c: memref<?x16xf64>, %g: memref<?x5xf64>, %arr: memref<?xf64>) -> (i64, i64, i64) {
    %s1 = "vyoma.get_field"(%c) <{field = "size"}> : (memref<?x16xf64>) -> i64
    %s2 = "vyoma.get_field"(%g) <{field = "size"}> : (memref<?x5xf64>) -> i64
    %s3 = "vyoma.get_field"(%arr) <{field = "size"}> : (memref<?xf64>) -> i64
    return %s1, %s2, %s3 : i64, i64, i64
  }
}
