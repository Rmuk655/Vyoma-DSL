// Formal operation definitions for the domain-level Vyoma IR.
include "mlir/IR/OpBase.td"
include "mlir/Interfaces/SideEffectInterfaces.td"

def Vyoma_Dialect : Dialect {
  let name = "vyoma";
  let cppNamespace = "vyoma::dialect";
  let useDefaultAttributePrinterParser = 1;
  let useDefaultTypePrinterParser = 1;
}

class Vyoma_Op<string mnemonic, list<Trait> traits = []>
    : Op<Vyoma_Dialect, mnemonic, traits>;

def Vyoma_SweepOp : Vyoma_Op<"sweep"> {
  let summary = "multi-axis Vyoma sweep region";
  let arguments = (ins
    Variadic<AnyType>:$operands,
    DefaultValuedAttr<I64Attr, "0">:$n_axes,
    OptionalAttr<UnitAttr>:$has_time,
    OptionalAttr<UnitAttr>:$parallel_safe,
    OptionalAttr<UnitAttr>:$has_reduction,
    OptionalAttr<UnitAttr>:$has_print
  );
  let regions = (region AnyRegion:$body);
  let hasVerifier = 1;
}

def Vyoma_YieldOp : Vyoma_Op<"yield", [Terminator, Pure]> {
  let summary = "terminator for a Vyoma sweep region";
  let assemblyFormat = "attr-dict";
}

def Vyoma_SatPositionOp : Vyoma_Op<"sat_position", [Pure]> {
  let summary = "propagate a satellite to an epoch";
  let arguments = (ins AnyType:$satellite, AnyType:$epoch);
  let results = (outs AnyType:$position);
}

def Vyoma_StationPositionOp : Vyoma_Op<"station_position", [Pure]> {
  let summary = "compute a ground asset position in ECEF";
  let arguments = (ins AnyType:$station);
  let results = (outs AnyType:$position);
}

def Vyoma_ElevationOp : Vyoma_Op<"elevation", [Pure]> {
  let summary = "compute elevation above a ground asset";
  let arguments = (ins AnyType:$position, AnyType:$station);
  let results = (outs AnyType:$elevation);
}

def Vyoma_SinElevationOp : Vyoma_Op<"sin_elevation", [Pure]> {
  let summary = "compute sine of elevation without asin";
  let arguments = (ins AnyType:$position, AnyType:$station);
  let results = (outs AnyType:$elevation);
}

def Vyoma_HasLineOfSightOp : Vyoma_Op<"has_line_of_sight", [Pure]> {
  let summary = "test whether a position is visible from a ground asset";
  let arguments = (ins AnyType:$position, AnyType:$station, AnyType:$epoch);
  let results = (outs AnyType:$visible);
}

def Vyoma_DistanceOp : Vyoma_Op<"distance", [Pure]> {
  let summary = "compute distance between two positions";
  let arguments = (ins AnyType:$lhs, AnyType:$rhs);
  let results = (outs AnyType:$distance);
}

def Vyoma_TimeGridOp : Vyoma_Op<"timegrid", [Pure]> {
  let summary = "construct a time grid";
  let arguments = (ins AnyType:$start, AnyType:$end, AnyType:$step);
  let results = (outs AnyType:$grid);
}

def Vyoma_MakeGridOp : Vyoma_Op<"make_grid", [Pure]> {
  let summary = "construct a lowered time grid value";
  let arguments = (ins AnyType:$start, AnyType:$end, AnyType:$step);
  let results = (outs AnyType:$grid);
}

def Vyoma_CallOp : Vyoma_Op<"call"> {
  let summary = "call a Vyoma builtin or domain method";
  let arguments = (ins
    Variadic<AnyType>:$operands,
    StrAttr:$callee,
    OptionalAttr<ArrayAttr>:$arg_names,
    OptionalAttr<StrAttr>:$method
  );
  let results = (outs Variadic<AnyType>:$results);
}

def Vyoma_ConstructOp : Vyoma_Op<"construct"> {
  let summary = "construct a Vyoma domain value";
  let arguments = (ins
    Variadic<AnyType>:$operands,
    OptionalAttr<ArrayAttr>:$arg_names
  );
  let results = (outs AnyType:$result);
}

def Vyoma_GetFieldOp : Vyoma_Op<"get_field", [Pure]> {
  let summary = "read a field from a Vyoma domain value";
  let arguments = (ins AnyType:$object, StrAttr:$field);
  let results = (outs AnyType:$result);
}

def Vyoma_SymbolOp : Vyoma_Op<"symbol", [Pure]> {
  let summary = "materialize a named Vyoma symbol";
  let results = (outs AnyType:$result);
  let arguments = (ins StrAttr:$name);
}

def Vyoma_MakeArrayOp : Vyoma_Op<"make_array", [Pure]> {
  let summary = "construct an array from its elements";
  let arguments = (ins Variadic<AnyType>:$elements);
  let results = (outs AnyType:$array);
}

def Vyoma_IndexOp : Vyoma_Op<"index", [Pure]> {
  let summary = "index a Vyoma array";
  let arguments = (ins AnyType:$array, AnyType:$index);
  let results = (outs AnyType:$element);
}

def Vyoma_ConstStringOp : Vyoma_Op<"const_string", [Pure]> {
  let summary = "materialize an immutable string constant";
  let results = (outs AnyType:$string);
  let arguments = (ins StrAttr:$value);
}

def Vyoma_CastOp : Vyoma_Op<"cast", [Pure]> {
  let summary = "convert between compatible Vyoma domain types";
  let arguments = (ins AnyType:$input);
  let results = (outs AnyType:$output);
}

def Vyoma_OrbitPrepOp : Vyoma_Op<"orbit_prep", [Pure]> {
  let summary = "prepare satellite orbit constants";
  let arguments = (ins AnyType:$satellite);
  let results = (outs AnyType:$prepared);
}

def Vyoma_OrbitEvalOp : Vyoma_Op<"orbit_eval", [Pure]> {
  let summary = "evaluate a prepared orbit at an epoch";
  let arguments = (ins AnyType:$prepared, AnyType:$epoch);
  let results = (outs AnyType:$position);
}

def Vyoma_FrameMatrixOp : Vyoma_Op<"frame_matrix", [Pure]> {
  let summary = "compute the time-dependent frame rotation";
  let arguments = (ins AnyType:$epoch);
  let results = (outs AnyType:$matrix);
}

def Vyoma_RotateOp : Vyoma_Op<"rotate", [Pure]> {
  let summary = "rotate a spatial vector by a frame matrix";
  let arguments = (ins AnyType:$matrix, AnyType:$vector);
  let results = (outs AnyType:$result);
}