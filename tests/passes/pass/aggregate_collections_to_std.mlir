module {
  func.func private @consume_satellite(memref<16xf64, strided<[1], offset: ?>>)
  func.func private @consume_ground_asset(memref<5xf64, strided<[1], offset: ?>>)

  func.func @main(%satellite: memref<16xf64>, %ground_asset: memref<5xf64>) {
    %satellites = "vyoma.make_array"(%satellite)
      : (memref<16xf64>) -> !vyoma.array<satellite>
    %constellation = "vyoma.cast"(%satellites)
      : (!vyoma.array<satellite>) -> !vyoma.constellation
    %ground_assets = "vyoma.make_array"(%ground_asset)
      : (memref<5xf64>) -> !vyoma.array<ground_asset>
    %ground_network = "vyoma.cast"(%ground_assets)
      : (!vyoma.array<ground_asset>) -> !vyoma.ground_network

    "vyoma.sweep"(%constellation, %ground_network) <{n_axes = 2 : i64}> ({
    ^bb0(%sat: !vyoma.satellite, %asset: !vyoma.ground_asset):
      "vyoma.call"(%sat) <{arg_names = [""], callee = "consume_satellite"}>
        : (!vyoma.satellite) -> ()
      "vyoma.call"(%asset) <{arg_names = [""], callee = "consume_ground_asset"}>
        : (!vyoma.ground_asset) -> ()
      vyoma.yield
    }) : (!vyoma.constellation, !vyoma.ground_network) -> ()
    return
  }
}
