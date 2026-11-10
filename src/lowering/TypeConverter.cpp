#include "TypeConverter.h"

#include "mlir/Dialect/LLVMIR/LLVMTypes.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/BuiltinTypes.h"

namespace vyoma::lowering {

VyomaTypeConverter::VyomaTypeConverter() {
    // 1. Identity conversion for standard types
    addConversion([](mlir::Type type) { return type; });

    // 2. Opaque Vyoma types conversion
    addConversion([this](mlir::OpaqueType type) -> mlir::Type {
        if (type.getDialectNamespace() != "vyoma") return type;

        llvm::StringRef data = type.getTypeData();
        mlir::MLIRContext* ctx = type.getContext();
        mlir::Builder b(ctx);

        // SpatialVector: !vyoma.vector<frame> -> vector<3xf64>
        if (data.starts_with("vector<")) {
            return mlir::VectorType::get({3}, b.getF64Type());
        }

        // Orbit: [a, e, i, raan, argp, M0, t0] -> vector<7xf64>
        if (data == "orbit") {
            return mlir::VectorType::get({7}, b.getF64Type());
        }

        // Orbit preparation: propagation inputs and precomputed constants -> vector<13xf64>
        if (data == "orbit_prep") {
            return mlir::VectorType::get({13}, b.getF64Type());
        }

        // TimeGrid: [start, end, step] -> vector<3xf64>
        if (data == "timegrid") {
            return mlir::VectorType::get({3}, b.getF64Type());
        }

        // Frame: enum value -> i32
        if (data == "frame") {
            return b.getI32Type();
        }

        // Field of view: [kind, a, b] -> vector<3xf64>
        if (data == "fov") {
            return mlir::VectorType::get({3}, b.getF64Type());
        }

        // Attitude law: [kind, target index] -> vector<2xf64>
        if (data == "attitude_law") {
            return mlir::VectorType::get({2}, b.getF64Type());
        }

        // Matrix: 3x3 ECI-to-ECEF rotation matrix -> vector<9xf64>
        if (data == "matrix") {
            return mlir::VectorType::get({9}, b.getF64Type());
        }

        // Satellite aggregate: memref<16xf64>
        if (data == "satellite") {
            return mlir::MemRefType::get({16}, b.getF64Type());
        }

        // Sensor aggregate: memref<8xf64>
        if (data == "sensor") {
            return mlir::MemRefType::get({8}, b.getF64Type());
        }

        // GroundStation / Target aggregate: memref<5xf64>
        if (data == "ground_station" || data == "target" || data == "ground_asset") {
            return mlir::MemRefType::get({5}, b.getF64Type());
        }

        // Constellation: one 16-field satellite row per element
        if (data == "constellation" || data == "array<satellite>") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic, 16}, b.getF64Type());
        }

        // GroundNetwork: one 5-field ground-asset row per element
        if (data == "ground_network" || data == "array<ground_station>" ||
            data == "array<target>" || data == "array<ground_asset>") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic, 5}, b.getF64Type());
        }

        // Scalar arrays: dynamically sized one-dimensional memrefs
        if (data == "array<f64>") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic}, b.getF64Type());
        }

        if (data == "array<i64>") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic}, b.getI64Type());
        }

        if (data == "array<i1>") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic}, b.getI1Type());
        }

        // Matrix: dynamically sized two-dimensional memref
        if (data == "array<array<f64>>") {
            return mlir::MemRefType::get(
                {mlir::ShapedType::kDynamic, mlir::ShapedType::kDynamic}, b.getF64Type());
        }

        if (data == "array<orbit>") {
            // Orbit collections: one seven-field row per element
            return mlir::MemRefType::get(
                {mlir::ShapedType::kDynamic, 7}, b.getF64Type());
        }

        // Tabulation buffer: memref<?xf64>
        if (data == "tabulation_buffer") {
            return mlir::MemRefType::get({mlir::ShapedType::kDynamic}, b.getF64Type());
        }

        // String: pointer + length
        if (data == "string") {
            auto ptrTy = mlir::LLVM::LLVMPointerType::get(ctx);
            auto i64Ty = b.getI64Type();
            return mlir::LLVM::LLVMStructType::getLiteral(ctx, {ptrTy, i64Ty});
        }

        // Reject unmapped Vyoma types during conversion.
        return mlir::Type();
    });
}

} // namespace vyoma::lowering
