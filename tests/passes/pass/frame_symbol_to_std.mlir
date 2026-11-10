module {
  func.func private @consume_frame(i32)

  func.func @main() {
    %eci = "vyoma.symbol"() <{name = "Frame::ECI"}> : () -> !vyoma.frame
    %ecef = "vyoma.symbol"() <{name = "Frame::ECEF"}> : () -> !vyoma.frame
    %enu = "vyoma.symbol"() <{name = "Frame::ENU"}> : () -> !vyoma.frame
    %body = "vyoma.symbol"() <{name = "Frame::Body"}> : () -> !vyoma.frame
    "vyoma.call"(%eci) <{arg_names = [""], callee = "consume_frame"}> : (!vyoma.frame) -> ()
    "vyoma.call"(%ecef) <{arg_names = [""], callee = "consume_frame"}> : (!vyoma.frame) -> ()
    "vyoma.call"(%enu) <{arg_names = [""], callee = "consume_frame"}> : (!vyoma.frame) -> ()
    "vyoma.call"(%body) <{arg_names = [""], callee = "consume_frame"}> : (!vyoma.frame) -> ()
    return
  }
}
