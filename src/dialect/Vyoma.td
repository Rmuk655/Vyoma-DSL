// Formal operation definitions for the domain-level Vyoma IR.
include "mlir/IR/OpBase.td"

def Vyoma_Dialect : Dialect {
  let name = "vyoma";
  let cppNamespace = "vyoma::dialect";
}

class Vyoma_Op<string mnemonic, list<Trait> traits = []>
    : Op<Vyoma_Dialect, mnemonic, traits>;

def Vyoma_SweepOp : Vyoma_Op<"sweep"> {
  let summary = "multi-axis Vyoma sweep region";
  let arguments = (ins Variadic<AnyType>:$operands);
  let regions = (region AnyRegion:$body);
}

def Vyoma_YieldOp : Vyoma_Op<"yield"> {
  let summary = "terminator for a Vyoma sweep region";
  let assemblyFormat = "attr-dict";
}

def Vyoma_SatPositionOp : Vyoma_Op<"sat_position"> {
  let summary = "propagate a satellite to an epoch";
  let arguments = (ins AnyType:$satellite, AnyType:$epoch);
  let results = (outs AnyType:$position);
}

def Vyoma_ElevationOp : Vyoma_Op<"elevation"> {
  let summary = "compute elevation above a ground asset";
  let arguments = (ins AnyType:$position, AnyType:$station);
  let results = (outs AnyType:$elevation);
}

def Vyoma_SinElevationOp : Vyoma_Op<"sin_elevation"> {
  let summary = "compute sine of elevation without asin";
  let arguments = (ins AnyType:$position, AnyType:$station);
  let results = (outs AnyType:$elevation);
}

def Vyoma_TimeGridOp : Vyoma_Op<"timegrid"> {
  let summary = "construct a time grid";
  let arguments = (ins AnyType:$start, AnyType:$end, AnyType:$step);
  let results = (outs AnyType:$grid);
}

def Vyoma_CallOp : Vyoma_Op<"call"> {
  let summary = "call a Vyoma builtin or domain method";
  let arguments = (ins Variadic<AnyType>:$operands);
  let results = (outs Variadic<AnyType>:$results);
}

def Vyoma_ConstructOp : Vyoma_Op<"construct"> {
  let summary = "construct a Vyoma domain value";
  let arguments = (ins Variadic<AnyType>:$operands);
  let results = (outs AnyType:$result);
}

def Vyoma_GetFieldOp : Vyoma_Op<"get_field"> {
  let summary = "read a field from a Vyoma domain value";
  let arguments = (ins AnyType:$object);
  let results = (outs AnyType:$result);
}

def Vyoma_SymbolOp : Vyoma_Op<"symbol"> {
  let summary = "materialize a named Vyoma symbol";
  let results = (outs AnyType:$result);
}

def Vyoma_MakeArrayOp : Vyoma_Op<"make_array"> {
  let summary = "construct an array from its elements";
  let arguments = (ins Variadic<AnyType>:$elements);
  let results = (outs AnyType:$array);
}

def Vyoma_IndexOp : Vyoma_Op<"index"> {
  let summary = "index a Vyoma array";
  let arguments = (ins AnyType:$array, AnyType:$index);
  let results = (outs AnyType:$element);
}

def Vyoma_ConstStringOp : Vyoma_Op<"const_string"> {
  let summary = "materialize an immutable string constant";
  let results = (outs AnyType:$string);
}

def Vyoma_CastOp : Vyoma_Op<"cast"> {
  let summary = "convert between compatible Vyoma domain types";
  let arguments = (ins AnyType:$input);
  let results = (outs AnyType:$output);
}