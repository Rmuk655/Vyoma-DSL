module {
  func.func private @consume_string(!llvm.struct<(ptr, i64)>)

  func.func @main() {
    %text = "vyoma.const_string"() <{value = "Vyoma"}> : () -> !vyoma.string
    "vyoma.call"(%text) <{arg_names = [""], callee = "consume_string"}>
      : (!vyoma.string) -> ()
    return
  }
}
