// Semantic types. Each distinct type exists once in a TypeContext, so types
// are compared by pointer.

#pragma once

#include "diag.hpp"
#include <map>
#include <memory>
#include <string>
#include <vector>

class TypeNode;

namespace vyoma {
namespace semantic {

enum class TypeKind {
    Error,
    Void,
    Int,
    Double,
    Boolean,
    String,
    Distance,
    Angle,
    Duration,
    Epoch,
    TimeGrid,
    Frame,
    Orbit,
    FOV,
    Sensor,
    AttitudeLaw,
    Satellite,
    GroundStation,
    Target,
    Constellation,
    GroundNetwork,
    GroundAsset,
    Array,
    SpatialVector
};

// Reference frame tag carried by SpatialVector types.
enum class FrameKind {
    Unknown,
    ECI,
    ECEF,
    ENU,
    Body
};

inline std::string frame_to_string(FrameKind frame) {
    switch (frame) {
    case FrameKind::ECI: return "ECI";
    case FrameKind::ECEF: return "ECEF";
    case FrameKind::ENU: return "ENU";
    case FrameKind::Body: return "Body";
    default: return "Unknown";
    }
}

inline FrameKind frame_from_string(const std::string& name) {
    if (name == "ECI") return FrameKind::ECI;
    if (name == "ECEF") return FrameKind::ECEF;
    if (name == "ENU") return FrameKind::ENU;
    if (name == "Body") return FrameKind::Body;
    return FrameKind::Unknown;
}

struct Type {
    TypeKind kind;
    const Type* elem_type = nullptr; // for Array
    FrameKind frame = FrameKind::Unknown; // for SpatialVector

    bool is_error() const { return kind == TypeKind::Error; }
    bool is_numeric() const { return kind == TypeKind::Int || kind == TypeKind::Double; }
    bool is_quantity() const {
        return kind == TypeKind::Distance || kind == TypeKind::Angle || kind == TypeKind::Duration;
    }
    bool is_temporal() const {
        return kind == TypeKind::Epoch || kind == TypeKind::Duration || kind == TypeKind::TimeGrid;
    }

    std::string to_string() const {
        switch (kind) {
        case TypeKind::Error: return "<error>";
        case TypeKind::Void: return "Void";
        case TypeKind::Int: return "Int";
        case TypeKind::Double: return "Double";
        case TypeKind::Boolean: return "Boolean";
        case TypeKind::String: return "String";
        case TypeKind::Distance: return "Distance";
        case TypeKind::Angle: return "Angle";
        case TypeKind::Duration: return "Duration";
        case TypeKind::Epoch: return "Epoch";
        case TypeKind::TimeGrid: return "TimeGrid";
        case TypeKind::Frame: return "Frame";
        case TypeKind::Orbit: return "Orbit";
        case TypeKind::FOV: return "FOV";
        case TypeKind::Sensor: return "Sensor";
        case TypeKind::AttitudeLaw: return "AttitudeLaw";
        case TypeKind::Satellite: return "Satellite";
        case TypeKind::GroundStation: return "GroundStation";
        case TypeKind::Target: return "Target";
        case TypeKind::Constellation: return "Constellation";
        case TypeKind::GroundNetwork: return "GroundNetwork";
        case TypeKind::GroundAsset: return "GroundAsset";
        case TypeKind::Array:
            return "Array<" + (elem_type ? elem_type->to_string() : "<unknown>") + ">";
        case TypeKind::SpatialVector:
            return "SpatialVector<Frame::" + frame_to_string(frame) + ">";
        }
        return "<unknown>";
    }
};

// Owns and interns all types: one object per basic kind, per array element
// type and per vector frame.
class TypeContext {
private:
    std::vector<std::unique_ptr<Type>> all_types_;
    std::map<TypeKind, Type*> basic_types_;
    std::map<const Type*, Type*> array_types_;
    std::map<FrameKind, Type*> vector_types_;

    Type* make_type(TypeKind kind) {
        auto t = std::make_unique<Type>();
        t->kind = kind;
        Type* ptr = t.get();
        all_types_.push_back(std::move(t));
        return ptr;
    }

public:
    // Basic kinds are every TypeKind up to GroundAsset (Array and SpatialVector
    // are built on demand).
    TypeContext() {
        for (int k = static_cast<int>(TypeKind::Error); k <= static_cast<int>(TypeKind::GroundAsset); ++k) {
            auto kind = static_cast<TypeKind>(k);
            basic_types_[kind] = make_type(kind);
        }
    }

    const Type* get_basic(TypeKind kind) const {
        auto it = basic_types_.find(kind);
        return it != basic_types_.end() ? it->second : nullptr;
    }

    const Type* error_type() const { return get_basic(TypeKind::Error); }
    const Type* int_type() const { return get_basic(TypeKind::Int); }
    const Type* double_type() const { return get_basic(TypeKind::Double); }
    const Type* void_type() const { return get_basic(TypeKind::Void); }
    const Type* bool_type() const { return get_basic(TypeKind::Boolean); }
    const Type* string_type() const { return get_basic(TypeKind::String); }
    const Type* distance_type() const { return get_basic(TypeKind::Distance); }
    const Type* angle_type() const { return get_basic(TypeKind::Angle); }
    const Type* duration_type() const { return get_basic(TypeKind::Duration); }
    const Type* epoch_type() const { return get_basic(TypeKind::Epoch); }
    const Type* timegrid_type() const { return get_basic(TypeKind::TimeGrid); }
    const Type* frame_type() const { return get_basic(TypeKind::Frame); }
    const Type* orbit_type() const { return get_basic(TypeKind::Orbit); }
    const Type* fov_type() const { return get_basic(TypeKind::FOV); }
    const Type* sensor_type() const { return get_basic(TypeKind::Sensor); }
    const Type* attitudelaw_type() const { return get_basic(TypeKind::AttitudeLaw); }
    const Type* satellite_type() const { return get_basic(TypeKind::Satellite); }
    const Type* groundstation_type() const { return get_basic(TypeKind::GroundStation); }
    const Type* target_type() const { return get_basic(TypeKind::Target); }
    const Type* constellation_type() const { return get_basic(TypeKind::Constellation); }
    const Type* groundnetwork_type() const { return get_basic(TypeKind::GroundNetwork); }
    const Type* groundasset_type() const { return get_basic(TypeKind::GroundAsset); }

    // Interned Array<elem>; an error element gives the error type.
    const Type* get_array(const Type* elem) {
        if (!elem || elem->is_error()) return error_type();
        auto it = array_types_.find(elem);
        if (it != array_types_.end()) {
            return it->second;
        }
        Type* t = make_type(TypeKind::Array);
        t->elem_type = elem;
        array_types_[elem] = t;
        return t;
    }

    const Type* get_spatial_vector(FrameKind frame) {
        if (frame == FrameKind::Unknown) return error_type();
        auto it = vector_types_.find(frame);
        if (it != vector_types_.end()) {
            return it->second;
        }
        Type* t = make_type(TypeKind::SpatialVector);
        t->frame = frame;
        vector_types_[frame] = t;
        return t;
    }

    // Whether a value of `source` type may be stored in a `target` slot.
    bool is_assignable(const Type* target, const Type* source) const {
        if (!target || !source) return false;
        // Error suppresses cascades
        if (target->is_error() || source->is_error()) return true;

        if (target == source) return true;

        // Implicit widening: Int -> Double (Rule S-T1, Decision D4)
        if (target->kind == TypeKind::Double && source->kind == TypeKind::Int) {
            return true;
        }

        // Constellation can receive Array<Satellite> (Rule S-T9)
        if (target->kind == TypeKind::Constellation &&
            source->kind == TypeKind::Array &&
            source->elem_type && source->elem_type->kind == TypeKind::Satellite) {
            return true;
        }

        // GroundNetwork can receive Array<GroundStation>, Array<Target>, Array<GroundAsset> (Rule S-T9)
        if (target->kind == TypeKind::GroundNetwork && source->kind == TypeKind::Array && source->elem_type) {
            if (source->elem_type->kind == TypeKind::GroundStation ||
                source->elem_type->kind == TypeKind::Target ||
                source->elem_type->kind == TypeKind::GroundAsset) {
                return true;
            }
        }

        // GroundAsset compatibility (Decision D5)
        if (target->kind == TypeKind::GroundAsset &&
            (source->kind == TypeKind::GroundStation || source->kind == TypeKind::Target)) {
            return true;
        }
        if ((target->kind == TypeKind::GroundStation || target->kind == TypeKind::Target) &&
            source->kind == TypeKind::GroundAsset) {
            return true;
        }

        return false;
    }
};

} // namespace semantic
} // namespace vyoma
