// Formal operation definitions for the domain-level Vyoma IR.
include "mlir/IR/OpBase.td"
include "mlir/Interfaces/SideEffectInterfaces.td"

def Vyoma_Dialect : Dialect {
  let name = "vyoma";
  let cppNamespace = "vyoma::dialect";
}

class Vyoma_Op<string mnemonic, list<Trait> traits = []>
    : Op<Vyoma_Dialect, mnemonic, traits>;

// Sweep region
def Vyoma_SweepOp : Vyoma_Op<"sweep"> {
  let summary = "multi-axis Vyoma sweep region";

  let arguments = (ins
    Variadic<AnyType>:$operands,
    I64Attr:$n_axes,
    OptionalAttr<UnitAttr>:$has_time,
    OptionalAttr<UnitAttr>:$parallel_safe,
    OptionalAttr<UnitAttr>:$has_reduction,
    OptionalAttr<UnitAttr>:$has_print
  );

  let regions = (region AnyRegion:$body);

  let hasVerifier = 1;
}

// Sweep terminator
def Vyoma_YieldOp : Vyoma_Op<"yield", [Terminator]> {
  let summary = "terminator for a Vyoma sweep region";
  let assemblyFormat = "attr-dict";
}

// Satellite position
def Vyoma_SatPositionOp : Vyoma_Op<"sat_position", [Pure]> {
  let summary = "propagate a satellite to an epoch";

  let arguments = (ins
    AnyType:$satellite,
    AnyType:$epoch
  );

  let results = (outs AnyType:$position);
}

// Orbit preparation: precomputes invariant orbital parameters (mean motion, J2 rates, etc.)
def Vyoma_OrbitPrepOp : Vyoma_Op<"orbit_prep", [Pure]> {
  let summary = "precompute orbit constants and J2 secular rates for a satellite";

  let arguments = (ins AnyType:$satellite);
  let results = (outs AnyType:$prep);
}

// Orbit evaluation: evaluates orbit position given precomputed parameters and epoch
def Vyoma_OrbitEvalOp : Vyoma_Op<"orbit_eval", [Pure]> {
  let summary = "evaluate satellite position from precomputed orbit constants at epoch t";

  let arguments = (ins
    AnyType:$prep,
    AnyType:$epoch
  );

  let results = (outs AnyType:$position);
}

// Frame matrix: ECI to ECEF rotation matrix at epoch t
def Vyoma_FrameMatrixOp : Vyoma_Op<"frame_matrix", [Pure]> {
  let summary = "compute ECI to ECEF rotation matrix at epoch t";

  let arguments = (ins AnyType:$epoch);
  let results = (outs AnyType:$matrix);
}

// Rotate: rotate a vector by a frame matrix
def Vyoma_RotateOp : Vyoma_Op<"rotate", [Pure]> {
  let summary = "rotate a SpatialVector using a frame matrix";

  let arguments = (ins
    AnyType:$matrix,
    AnyType:$vector
  );

  let results = (outs AnyType:$result);
}

// Ground station / target position: static ECEF position
def Vyoma_StationPositionOp : Vyoma_Op<"station_position", [Pure]> {
  let summary = "compute static ECEF position for a ground station or target";

  let arguments = (ins AnyType:$station);
  let results = (outs AnyType:$position);
}

// Elevation: position + station + optional epoch
def Vyoma_ElevationOp : Vyoma_Op<"elevation", [Pure]> {
  let summary = "compute elevation above a ground asset";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station,
    Optional<AnyType>:$epoch
  );

  let results = (outs AnyType:$elevation);
}

// Optimized elevation operation (sine of elevation without asin)
def Vyoma_SinElevationOp : Vyoma_Op<"sin_elevation", [Pure]> {
  let summary = "compute sine of elevation without asin";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station,
    Optional<AnyType>:$epoch
  );

  let results = (outs AnyType:$elevation);
}

// Time grid
def Vyoma_TimeGridOp : Vyoma_Op<"timegrid", [Pure]> {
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

  let arguments = (ins
    Variadic<AnyType>:$operands,
    StrAttr:$callee,
    ArrayAttr:$arg_names,
    OptionalAttr<UnitAttr>:$method,
    OptionalAttr<I64Attr>:$ecc_class
  );
  let results = (outs Variadic<AnyType>:$results);
}

// Domain object construction
def Vyoma_ConstructOp : Vyoma_Op<"construct", [Pure]> {
  let summary = "construct a Vyoma domain value";

  let arguments = (ins
    Variadic<AnyType>:$operands,
    ArrayAttr:$arg_names
  );
  let results = (outs AnyType:$result);
}

// Field access
def Vyoma_GetFieldOp : Vyoma_Op<"get_field", [Pure]> {
  let summary = "read a field from a Vyoma domain value";

  let arguments = (ins
    AnyType:$object,
    StrAttr:$field
  );
  let results = (outs AnyType:$result);
}

// Named symbols
def Vyoma_SymbolOp : Vyoma_Op<"symbol", [Pure]> {
  let summary = "materialize a named Vyoma symbol";

  let arguments = (ins StrAttr:$name);
  let results = (outs AnyType:$result);
}

// Array construction
def Vyoma_MakeArrayOp : Vyoma_Op<"make_array", [Pure]> {
  let summary = "construct an array from its elements";

  let arguments = (ins Variadic<AnyType>:$elements);
  let results = (outs AnyType:$array);
}

// Array indexing
def Vyoma_IndexOp : Vyoma_Op<"index", [Pure]> {
  let summary = "index a Vyoma array";

  let arguments = (ins
    AnyType:$array,
    AnyType:$index,
    OptionalAttr<UnitAttr>:$no_bounds_check
  );

  let results = (outs AnyType:$element);
}

// String constant
def Vyoma_ConstStringOp : Vyoma_Op<"const_string", [Pure]> {
  let summary = "materialize an immutable string constant";

  let arguments = (ins StrAttr:$value);
  let results = (outs AnyType:$string);
}

// Domain type conversion
def Vyoma_CastOp : Vyoma_Op<"cast", [Pure]> {
  let summary = "convert between compatible Vyoma domain types";

  let arguments = (ins AnyType:$input);
  let results = (outs AnyType:$output);
}