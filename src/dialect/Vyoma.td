include "mlir/IR/OpBase.td"

def Vyoma_Dialect : Dialect {
  let name = "vyoma";
  let cppNamespace = "vyoma::dialect";
}

class Vyoma_Op<string mnemonic, list<Trait> traits = []>
    : Op<Vyoma_Dialect, mnemonic, traits>;

// Sweep region
def Vyoma_SweepOp : Vyoma_Op<"sweep"> {
  let summary = "multi-axis Vyoma sweep region";

  let arguments = (ins Variadic<AnyType>:$operands);

  let attributes = (ins
    I64Attr:$n_axes,
    OptionalAttr<UnitAttr>:$has_time,
    OptionalAttr<UnitAttr>:$parallel_safe,
    OptionalAttr<UnitAttr>:$has_reduction,
    OptionalAttr<UnitAttr>:$has_print
  );

  let regions = (region AnyRegion:$body);
}

// Sweep terminator
def Vyoma_YieldOp : Vyoma_Op<"yield", [Terminator]> {
  let summary = "terminator for a Vyoma sweep region";
  let assemblyFormat = "attr-dict";
}

// Satellite position
def Vyoma_SatPositionOp : Vyoma_Op<"sat_position"> {
  let summary = "propagate a satellite to an epoch";

  let arguments = (ins
    AnyType:$satellite,
    AnyType:$epoch
  );

  let results = (outs AnyType:$position);
}

// Elevation: position + station + epoch
def Vyoma_ElevationOp : Vyoma_Op<"elevation"> {
  let summary = "compute elevation above a ground asset";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station,
    AnyType:$epoch
  );

  let results = (outs AnyType:$elevation);
}

// Optimized elevation operation
def Vyoma_SinElevationOp : Vyoma_Op<"sin_elevation"> {
  let summary = "compute sine of elevation without asin";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station,
    AnyType:$epoch
  );

  let results = (outs AnyType:$elevation);
}

// Time grid
def Vyoma_TimeGridOp : Vyoma_Op<"timegrid"> {
  let summary = "construct a time grid";

  let arguments = (ins
    AnyType:$start,
    AnyType:$end,
    AnyType:$step
  );

  let results = (outs AnyType:$grid);
}

// Function and method calls
def Vyoma_CallOp : Vyoma_Op<"call"> {
  let summary = "call a Vyoma builtin or domain method";

  let arguments = (ins Variadic<AnyType>:$operands);
  let results = (outs Variadic<AnyType>:$results);

  let attributes = (ins
    StrAttr:$callee,
    ArrayAttr:$arg_names,
    OptionalAttr<UnitAttr>:$method,
    OptionalAttr<I64Attr>:$ecc_class
  );
}

// Domain object construction
def Vyoma_ConstructOp : Vyoma_Op<"construct"> {
  let summary = "construct a Vyoma domain value";

  let arguments = (ins Variadic<AnyType>:$operands);
  let results = (outs AnyType:$result);

  let attributes = (ins ArrayAttr:$arg_names);
}

// Field access
def Vyoma_GetFieldOp : Vyoma_Op<"get_field"> {
  let summary = "read a field from a Vyoma domain value";

  let arguments = (ins AnyType:$object);
  let results = (outs AnyType:$result);

  let attributes = (ins StrAttr:$field);
}

// Named symbols
def Vyoma_SymbolOp : Vyoma_Op<"symbol"> {
  let summary = "materialize a named Vyoma symbol";

  let results = (outs AnyType:$result);

  let attributes = (ins StrAttr:$name);
}

// Array construction
def Vyoma_MakeArrayOp : Vyoma_Op<"make_array"> {
  let summary = "construct an array from its elements";

  let arguments = (ins Variadic<AnyType>:$elements);
  let results = (outs AnyType:$array);
}

// Array indexing
def Vyoma_IndexOp : Vyoma_Op<"index"> {
  let summary = "index a Vyoma array";

  let arguments = (ins
    AnyType:$array,
    AnyType:$index
  );

  let results = (outs AnyType:$element);

  let attributes = (ins
    OptionalAttr<UnitAttr>:$no_bounds_check
  );
}

// String constant
def Vyoma_ConstStringOp : Vyoma_Op<"const_string"> {
  let summary = "materialize an immutable string constant";

  let results = (outs AnyType:$string);

  let attributes = (ins StrAttr:$value);
}

// Domain type conversion
def Vyoma_CastOp : Vyoma_Op<"cast"> {
  let summary = "convert between compatible Vyoma domain types";

  let arguments = (ins AnyType:$input);
  let results = (outs AnyType:$output);
}
