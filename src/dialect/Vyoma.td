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
    OptionalAttr<UnitAttr>:$has_print,
    OptionalAttr<I64ArrayAttr>:$schedule_order
  );

  let regions = (region AnyRegion:$body);

  let hasVerifier = 1;
}

// Sweep terminator
def Vyoma_YieldOp : Vyoma_Op<"yield", [Terminator]> {
  let summary = "terminator for a Vyoma sweep region";
  let assemblyFormat = "attr-dict";
}

// Satellite position (composite)
def Vyoma_SatPositionOp : Vyoma_Op<"sat_position", [Pure]> {
  let summary = "propagate a satellite to an epoch";

  let arguments = (ins
    AnyType:$satellite,
    AnyType:$epoch,
    OptionalAttr<I64Attr>:$ecc_class,
    OptionalAttr<StrAttr>:$solver_mode
  );

  let results = (outs AnyType:$position);
}

// O3: Orbit preparation (satellite-invariant constants: n, J2 rates, e-trig)
def Vyoma_OrbitPrepOp : Vyoma_Op<"orbit_prep", [Pure]> {
  let summary = "precompute orbit constants and J2 secular rates for a satellite";

  let arguments = (ins
    AnyType:$satellite,
    OptionalAttr<I64Attr>:$ecc_class
  );
  let results = (outs AnyType:$prep);
}

// O3: Orbit evaluation (time update and anomaly solve)
def Vyoma_OrbitEvalOp : Vyoma_Op<"orbit_eval", [Pure]> {
  let summary = "evaluate satellite position from precomputed orbit constants at epoch t";

  let arguments = (ins
    AnyType:$prep,
    AnyType:$epoch,
    OptionalAttr<StrAttr>:$solver_mode
  );

  let results = (outs AnyType:$position);
}

// O1: Earth rotation matrix (depends ONLY on epoch t)
def Vyoma_FrameMatrixOp : Vyoma_Op<"frame_matrix", [Pure]> {
  let summary = "compute ECI to ECEF rotation matrix at epoch t";

  let arguments = (ins AnyType:$epoch);
  let results = (outs AnyType:$matrix);
}

// O1: Vector rotation
def Vyoma_RotateOp : Vyoma_Op<"rotate", [Pure]> {
  let summary = "rotate a SpatialVector using a frame matrix";

  let arguments = (ins
    AnyType:$matrix,
    AnyType:$vector
  );

  let results = (outs AnyType:$result);
}

// O2: Static ground station / target ECEF position
def Vyoma_StationPositionOp : Vyoma_Op<"station_position", [Pure]> {
  let summary = "compute static ECEF position for a ground station or target";

  let arguments = (ins AnyType:$station);
  let results = (outs AnyType:$position);
}

// O4: Static ground station / target local vertical unit vector
def Vyoma_StationUpVectorOp : Vyoma_Op<"station_up_vector", [Pure]> {
  let summary = "compute static local vertical unit vector for a ground station or target";

  let arguments = (ins AnyType:$station);
  let results = (outs AnyType:$up_vector);
}

// Elevation: position + station
def Vyoma_ElevationOp : Vyoma_Op<"elevation", [Pure]> {
  let summary = "compute elevation above a ground asset";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station
  );

  let results = (outs AnyType:$elevation);
}

// O4: Optimized elevation operation (sine of elevation without asin)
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
  let hasVerifier = 1;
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
def Vyoma_GetFieldOp : Vyoma_Op<"get_field", [MemoryEffects<[MemRead]>]> {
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
def Vyoma_IndexOp : Vyoma_Op<"index", [MemoryEffects<[MemRead]>]> {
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

// Field assignment / mutation
def Vyoma_SetFieldOp : Vyoma_Op<"set_field", [MemoryEffects<[MemWrite]>]> {
  let summary = "write a field to a Vyoma domain aggregate";

  let arguments = (ins
    AnyType:$object,
    StrAttr:$field,
    AnyType:$value
  );
}

// Array element assignment
def Vyoma_SetIndexOp : Vyoma_Op<"set_index", [MemoryEffects<[MemWrite]>]> {
  let summary = "store an element into a Vyoma array";

  let arguments = (ins
    AnyType:$array,
    AnyType:$index,
    AnyType:$value,
    OptionalAttr<UnitAttr>:$no_bounds_check
  );
}

// Line of sight query
def Vyoma_HasLosOp : Vyoma_Op<"has_los", [Pure]> {
  let summary = "evaluate line-of-sight visibility above station mask";

  let arguments = (ins
    AnyType:$position,
    AnyType:$station,
    Optional<AnyType>:$epoch
  );

  let results = (outs AnyType:$result);
}

// SpatialVector distance
def Vyoma_DistanceOp : Vyoma_Op<"distance", [Pure]> {
  let summary = "compute Euclidean distance between two spatial vectors";

  let arguments = (ins
    AnyType:$lhs,
    AnyType:$rhs
  );

  let results = (outs AnyType:$distance);
}

// O2: Per-axis tabulation buffer creation and fill
def Vyoma_TabulateOp : Vyoma_Op<"tabulate", [Pure]> {
  let summary = "tabulate an invariant inner-axis expression across an axis domain";

  let arguments = (ins
    Variadic<AnyType>:$operands,
    I64Attr:$axis_index,
    OptionalAttr<I64Attr>:$element_count,
    OptionalAttr<StrAttr>:$tabulated_op,
    OptionalAttr<UnitAttr>:$has_dynamic_count,
    OptionalAttr<UnitAttr>:$time_axis
  );

  let regions = (region AnyRegion:$body);
  let results = (outs AnyType:$buffer);
  let hasVerifier = 1;
}

def Vyoma_TabulateYieldOp : Vyoma_Op<"tabulate_yield", [Terminator]> {
  let summary = "yield one computed value from a tabulation entry";
  let arguments = (ins AnyType:$value);
}

// O2: Per-axis lookup from tabulated buffer
def Vyoma_LookupOp : Vyoma_Op<"lookup", [Pure]> {
  let summary = "lookup a precomputed value from a tabulation buffer";

  let arguments = (ins
    AnyType:$buffer,
    AnyType:$index,
    OptionalAttr<UnitAttr>:$bounds_check,
    OptionalAttr<I64Attr>:$upper_bound
  );

  let results = (outs AnyType:$result);
  let hasVerifier = 1;
}

// Side-effecting domain print
def Vyoma_PrintOp : Vyoma_Op<"print"> {
  let summary = "print a value to stdout";

  let arguments = (ins
    AnyType:$value,
    StrAttr:$type_name
  );
}

// Typed specialized print operations
def Vyoma_PrintI64Op : Vyoma_Op<"print_i64"> {
  let summary = "print a 64-bit integer to stdout";
  let arguments = (ins AnyType:$value);
}

def Vyoma_PrintF64Op : Vyoma_Op<"print_f64"> {
  let summary = "print a 64-bit float to stdout";
  let arguments = (ins AnyType:$value);
}

def Vyoma_PrintBoolOp : Vyoma_Op<"print_bool"> {
  let summary = "print a boolean to stdout";
  let arguments = (ins AnyType:$value);
}

def Vyoma_PrintStrOp : Vyoma_Op<"print_str"> {
  let summary = "print a string to stdout";
  let arguments = (ins AnyType:$value);
}
