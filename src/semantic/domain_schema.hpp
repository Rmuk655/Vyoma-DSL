// Field schemas of the domain record types (Satellite, GroundStation, Target,
// Sensor). The checker uses them to type-check struct literals and to fill in
// missing optional fields with default expressions.

#pragma once

#include "../parser/ast.hpp"
#include "types.hpp"
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vyoma {
namespace semantic {

struct FieldSchema {
    std::string name;
    TypeKind expected_kind;
    bool is_mandatory;
    // Builds the default value for an omitted field (args: variable name, line,
    // col); nullptr for mandatory fields.
    std::function<ExprNode*(const std::string&, int, int)> default_fn;
    FrameKind expected_frame = FrameKind::Unknown;
};

struct StructSchema {
    std::string type_name;
    std::vector<FieldSchema> fields;
};

class DomainSchemaContext {
public:
    // Schema for a type name, or nullptr if it is not a domain record.
    static const StructSchema* find_schema(const std::string& name) {
        static const std::unordered_map<std::string, StructSchema> schemas = {
            {"Satellite", {
                "Satellite",
                {
                    {"orbit", TypeKind::Orbit, true, nullptr},
                    {"label", TypeKind::String, false, [](const std::string& var_name, int l, int c) {
                        return new LiteralNode(var_name, "String", l, c);
                    }},
                    {"mass", TypeKind::Double, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("100.0", "Double", l, c);
                    }},
                    {"drag_coefficient", TypeKind::Double, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("2.2", "Double", l, c);
                    }},
                    {"primary_sensor", TypeKind::Sensor, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new IdentifierNode("Sensor::None", l, c);
                    }},
                    {"attitude", TypeKind::AttitudeLaw, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new IdentifierNode("AttitudeLaw::NadirPointing", l, c);
                    }}
                }
            }},
            {"GroundStation", {
                "GroundStation",
                {
                    {"latitude", TypeKind::Angle, true, nullptr},
                    {"longitude", TypeKind::Angle, true, nullptr},
                    {"altitude", TypeKind::Distance, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("0.0m", "Distance", l, c);
                    }},
                    {"min_elevation", TypeKind::Angle, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("10.0deg", "Angle", l, c);
                    }},
                    {"label", TypeKind::String, false, [](const std::string& var_name, int l, int c) {
                        return new LiteralNode(var_name, "String", l, c);
                    }}
                }
            }},
            {"Target", {
                "Target",
                {
                    {"latitude", TypeKind::Angle, true, nullptr},
                    {"longitude", TypeKind::Angle, true, nullptr},
                    {"altitude", TypeKind::Distance, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("0.0m", "Distance", l, c);
                    }},
                    {"label", TypeKind::String, false, [](const std::string& var_name, int l, int c) {
                        return new LiteralNode(var_name, "String", l, c);
                    }}
                }
            }},
            {"Sensor", {
                "Sensor",
                {
                    {"fov", TypeKind::FOV, true, nullptr},
                    {"boresight", TypeKind::SpatialVector, false, [](const std::string&, int l, int c) -> ExprNode* {
                        auto* t = new TypeNode("SpatialVector", {new TypeNode("Frame::Body", l, c)}, l, c);
                        return new TypeConstructorNode(t, {
                            new Argument("x", new LiteralNode("0.0", "Double", l, c)),
                            new Argument("y", new LiteralNode("0.0", "Double", l, c)),
                            new Argument("z", new LiteralNode("1.0", "Double", l, c)),
                        }, l, c);
                    }, FrameKind::Body},
                    {"range_limit", TypeKind::Distance, false, [](const std::string& /*var_name*/, int l, int c) {
                        return new LiteralNode("10000.0km", "Distance", l, c);
                    }}
                }
            }}
        };

        auto it = schemas.find(name);
        return it != schemas.end() ? &it->second : nullptr;
    }
};

} // namespace semantic
} // namespace vyoma