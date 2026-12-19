#pragma once

#include "../parser/ast.hpp"
#include "../parser/visitor.hpp"
#include "diag.hpp"
#include "domain_schema.hpp"
#include "symtab.hpp"
#include "types.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <regex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace vyoma {
namespace semantic {

class SemanticAnalyzer : public ASTVisitor {
private:
    enum class Phase { Declare, Type, Flow };
    Phase phase_ = Phase::Type;
    TypeContext types_;
    SymbolTable symtab_;
    Diagnostics diag_;
    std::unordered_map<const ExprNode*, const Type*> expr_types_;
    bool in_sweep_ = false;
    int sweep_depth_ = 0;
    std::unordered_map<Symbol*, int> sym_depth_;
    std::unordered_set<Symbol*> defined_symbols_;
    std::unordered_map<Symbol*, std::size_t> literal_length_;
    std::vector<std::pair<ArrayIndexNode*, Symbol*>> pending_index_checks_;
    // Matrix shapes known at compile time: rows and columns of an
    // Array<Array<Double>> variable declared with a literal or a matrix
    // expression of known shape (columns 0: rows of different lengths).
    std::unordered_map<Symbol*, std::pair<std::size_t, std::size_t>> matrix_shape_;
    // Variables whose shape may change: assigned whole or by row, passed to a
    // function, or copied into another variable.
    std::unordered_set<Symbol*> matrix_shape_unknown_;
    // Variables a recorded shape was computed from (`let b = a.transpose()`).
    std::unordered_map<Symbol*, std::vector<Symbol*>> matrix_shape_sources_;
    struct PendingMatrixCheck {
        int line;
        int col;
        std::string message;
        std::vector<Symbol*> symbols;
    };
    std::vector<PendingMatrixCheck> pending_matrix_checks_;
    std::string current_decl_var_name_ = "";
    std::unordered_map<VarDeclNode*, Symbol*> declared_vars_;
    std::unordered_set<VarDeclNode*> top_level_declarations_;
    std::unordered_set<std::string> flow_axis_names_;

    Symbol* root_symbol(ExprNode* node) const {
        if (auto id = dynamic_cast<IdentifierNode*>(node)) return id->resolved_symbol;
        if (auto attr = dynamic_cast<AttributeAccessNode*>(node)) return root_symbol(attr->object);
        if (auto index = dynamic_cast<ArrayIndexNode*>(node)) return root_symbol(index->array_obj);
        return nullptr;
    }

    static bool frame_argument(const ExprNode* node, FrameKind& frame) {
        auto id = dynamic_cast<const IdentifierNode*>(node);
        if (!id || id->name.rfind("Frame::", 0) != 0) return false;
        frame = frame_from_string(id->name.substr(7));
        return frame != FrameKind::Unknown;
    }

    // Value in degrees of a constant Angle literal such as 45deg, 0.5rad or -10deg.
    static bool constant_angle_degrees(const ExprNode* node, double& degrees) {
        if (auto unary = dynamic_cast<const UnaryExprNode*>(node)) {
            if (unary->op == UnOp::Neg && constant_angle_degrees(unary->operand, degrees)) {
                degrees = -degrees;
                return true;
            }
            return false;
        }
        auto literal = dynamic_cast<const LiteralNode*>(node);
        if (!literal || literal->literal_type != "Angle") return false;
        std::size_t used = 0;
        double v = 0.0;
        try {
            v = std::stod(literal->value, &used);
        } catch (...) {
            return false;
        }
        const std::string unit = literal->value.substr(used);
        if (unit == "deg") degrees = v;
        else if (unit == "rad") degrees = v * 180.0 / 3.14159265358979323846;
        else return false;
        return true;
    }

    static bool constant_value(const ExprNode* node, double& value) {
        if (!node) return false;
        if (auto literal = dynamic_cast<const LiteralNode*>(node)) {
            if (literal->literal_type == "Int" || literal->literal_type == "Double" ||
                literal->literal_type == "Distance" || literal->literal_type == "Angle" ||
                literal->literal_type == "Duration") {
                try {
                    value = std::stod(literal->value);
                    return true;
                } catch (...) {
                    return false;
                }

            }
        }
        if (auto unary = dynamic_cast<const UnaryExprNode*>(node)) {
            if (unary->op == UnOp::Neg && constant_value(unary->operand, value)) {
                value = -value;
                return true;
            }
        }
        if (node->constant_value &&
            (node->constant_value->kind == ConstVal::Kind::Integer ||
             node->constant_value->kind == ConstVal::Kind::Real ||
             node->constant_value->kind == ConstVal::Kind::Quantity ||
             node->constant_value->kind == ConstVal::Kind::Epoch)) {
            value = node->constant_value->value;
            return true;
        }
        return false;
    }

    static bool literal_matrix_shape(const ExprNode* node, std::size_t& rows, std::size_t& cols) {
        auto matrix = dynamic_cast<const ArrayLiteralNode*>(node);
        if (!matrix || matrix->elements.empty()) return false;
        rows = matrix->elements.size();
        cols = 0;
        for (const auto* row_expr : matrix->elements) {
            auto row = dynamic_cast<const ArrayLiteralNode*>(row_expr);
            if (!row) return false;
            if (cols == 0) cols = row->elements.size();
            if (row->elements.size() != cols) return false;
        }
        return cols != 0;
    }

    // Rows of an Array<Array<Double>> literal; columns 0 when the rows have
    // different lengths.
    static bool literal_matrix_rows(const ExprNode* node, std::size_t& rows, std::size_t& cols) {
        auto matrix = dynamic_cast<const ArrayLiteralNode*>(node);
        if (!matrix || matrix->elements.empty()) return false;
        for (const auto* row_expr : matrix->elements)
            if (!dynamic_cast<const ArrayLiteralNode*>(row_expr)) return false;
        if (literal_matrix_shape(node, rows, cols)) return true;
        rows = matrix->elements.size();
        cols = 0;
        return true;
    }

    // Shape of a matrix expression when it is known at compile time: a
    // literal, a variable with a recorded shape, or transpose/inverse/mult of
    // those. `symbols` collects the variables the answer depends on.
    bool static_matrix_shape(const ExprNode* node, std::size_t& rows, std::size_t& cols,
                             std::vector<Symbol*>& symbols) {
        if (literal_matrix_rows(node, rows, cols)) return true;
        if (auto id = dynamic_cast<const IdentifierNode*>(node)) {
            Symbol* sym = symtab_.lookup(id->name);
            auto known = sym ? matrix_shape_.find(sym) : matrix_shape_.end();
            if (known == matrix_shape_.end()) return false;
            rows = known->second.first;
            cols = known->second.second;
            symbols.push_back(sym);
            const auto& sources = matrix_shape_sources_[sym];
            symbols.insert(symbols.end(), sources.begin(), sources.end());
            return true;
        }
        auto call = dynamic_cast<const MethodCallNode*>(node);
        if (!call) return false;
        std::size_t object_rows = 0, object_cols = 0;
        if (!static_matrix_shape(call->object, object_rows, object_cols, symbols) ||
            object_cols == 0)
            return false;
        if (call->method_name == "transpose" && call->args.empty()) {
            rows = object_cols;
            cols = object_rows;
            return true;
        }
        if (call->method_name == "inverse" && call->args.empty() && object_rows == object_cols) {
            rows = object_rows;
            cols = object_cols;
            return true;
        }
        if (call->method_name == "mult" && call->args.size() == 1 && call->args[0]) {
            std::size_t arg_rows = 0, arg_cols = 0;
            if (static_matrix_shape(call->args[0]->value, arg_rows, arg_cols, symbols) &&
                arg_cols != 0 && object_cols == arg_rows) {
                rows = object_rows;
                cols = arg_cols;
                return true;
            }
        }
        return false;
    }

    // The variable an array assignment can reshape: `m = ...` or `m[i] = ...`.
    static bool is_double_matrix(const Type* type) {
        return type && type->kind == TypeKind::Array && type->elem_type &&
               type->elem_type->kind == TypeKind::Array && type->elem_type->elem_type &&
               type->elem_type->elem_type->kind == TypeKind::Double;
    }

    // A matrix variable handed to other code (call argument, `x = m`) may be
    // reshaped there.
    void matrix_escapes(const ExprNode* node) {
        if (phase_ != Phase::Type) return;
        if (auto id = dynamic_cast<const IdentifierNode*>(node))
            if (Symbol* sym = symtab_.lookup(id->name)) matrix_shape_unknown_.insert(sym);
    }

    static const IdentifierNode* reshaped_array(const ExprNode* lvalue) {
        if (auto id = dynamic_cast<const IdentifierNode*>(lvalue)) return id;
        if (auto index = dynamic_cast<const ArrayIndexNode*>(lvalue))
            return dynamic_cast<const IdentifierNode*>(index->array_obj);
        return nullptr;
    }

    static bool epoch_literal(const ExprNode* node, std::string& value) {
        auto constructor = dynamic_cast<const TypeConstructorNode*>(node);
        if (!constructor || !constructor->construct_type ||
            constructor->construct_type->type_name != "Epoch" ||
            constructor->args.size() != 1) return false;
        auto literal = dynamic_cast<const LiteralNode*>(constructor->args[0]->value);
        if (!literal || literal->literal_type != "String") return false;
        value = literal->value;
        return true;
    }

    static bool valid_epoch_string(const std::string& value) {
        static const std::regex format(
            R"(^([0-9]{4})-([0-9]{2})-([0-9]{2})T([0-9]{2}):([0-9]{2}):([0-9]{2})Z$)");
        std::smatch match;
        if (!std::regex_match(value, match, format)) return false;
        const int month = std::stoi(match[2]);
        const int day = std::stoi(match[3]);
        const int hour = std::stoi(match[4]);
        const int minute = std::stoi(match[5]);
        const int second = std::stoi(match[6]);
        const int year = std::stoi(match[1]);
        if (month < 1 || month > 12) return false;
        const bool leap = year % 400 == 0 || (year % 4 == 0 && year % 100 != 0);
        static const int days_in_month[] = {
            31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
        };
        const int max_day = month == 2 && leap ? 29 : days_in_month[month - 1];
        return day <= max_day && hour <= 23 && minute <= 59 && second <= 59;
    }

    void declare_top_level(ProgramNode* node) {
        for (auto stmt : node->statements) {
            auto decl = dynamic_cast<VarDeclNode*>(stmt);
            if (!decl) continue;
            top_level_declarations_.insert(decl);
            const Type* type = resolve_type_node(decl->type);
            Symbol* sym = symtab_.declare(decl->var_name, SymbolKind::Variable, type,
                                          decl->line, decl->col);
            if (!sym) {
                diag_.error(decl->line, decl->col,
                            "redeclaration of variable '" + decl->var_name + "'");
            } else {
                declared_vars_[decl] = sym;
                decl->resolved_symbol = sym;
                sym_depth_[sym] = 0;
            }
        }

    }
    void run_annotation_pass(ProgramNode* node);
    void set_type(ExprNode* node, const Type* type) {
        expr_types_[node] = type;
        node->semantic_type = type;
    }

    const Type* get_type(const ExprNode* node) const {
        auto it = expr_types_.find(node);
        if (it != expr_types_.end()) {
            return it->second;
        }
        return types_.error_type();
    }

    const Type* resolve_type_node(const TypeNode* node) {
        if (!node) return types_.error_type();
        const std::string& name = node->type_name;

        if (name == "Int") return types_.int_type();
        if (name == "Double") return types_.double_type();
        if (name == "Void") return types_.void_type();
        if (name == "Boolean") return types_.bool_type();
        if (name == "String") return types_.string_type();
        if (name == "Distance") return types_.distance_type();
        if (name == "Angle") return types_.angle_type();
        if (name == "Duration") return types_.duration_type();
        if (name == "Epoch") return types_.epoch_type();
        if (name == "TimeGrid") return types_.timegrid_type();
        if (name == "Frame") return types_.frame_type();
        if (name == "Orbit") return types_.orbit_type();
        if (name == "FOV") return types_.fov_type();
        if (name == "Sensor") return types_.sensor_type();
        if (name == "AttitudeLaw") return types_.attitudelaw_type();
        if (name == "Satellite") return types_.satellite_type();
        if (name == "GroundStation") return types_.groundstation_type();
        if (name == "Target") return types_.target_type();
        if (name == "Constellation") return types_.constellation_type();
        if (name == "GroundNetwork") return types_.groundnetwork_type();

        if (name == "Array") {
            if (node->type_params.empty()) {
                diag_.error(node->line, node->col, "Array type requires an element type parameter (e.g. Array<T>)");
                return types_.error_type();
            }
            const Type* elem = resolve_type_node(node->type_params[0]);
            return types_.get_array(elem);
        }

        if (name == "SpatialVector") {
            if (node->type_params.empty()) {
                diag_.error(node->line, node->col, "SpatialVector requires a frame parameter (e.g. SpatialVector<Frame::ECI>)");
                return types_.error_type();
            }
            std::string frame_str = node->type_params[0]->type_name;
            if (frame_str.rfind("Frame::", 0) == 0) {
                std::string sub = frame_str.substr(7);
                FrameKind fk = frame_from_string(sub);
                if (fk == FrameKind::Unknown) {
                    diag_.error(node->line, node->col, "unknown frame '" + sub + "' (valid frames: ECI, ECEF, ENU, Body)");
                    return types_.error_type();
                }
                return types_.get_spatial_vector(fk);
            }
            diag_.error(node->line, node->col, "invalid frame specification for SpatialVector");
            return types_.error_type();
        }

        diag_.error(node->line, node->col, "unknown type '" + name + "'");
        return types_.error_type();
    }

    void register_builtins() {
        // Builtin functions and constructors
        symtab_.declare("print", SymbolKind::Builtin, types_.void_type(), 0, 0);
        symtab_.declare("Keplerian", SymbolKind::Builtin, types_.orbit_type(), 0, 0);
        symtab_.declare("CartesianState", SymbolKind::Builtin, types_.orbit_type(), 0, 0);
        symtab_.declare("LoadTLE", SymbolKind::Builtin, types_.constellation_type(), 0, 0);
        symtab_.declare("LoadGroundStations", SymbolKind::Builtin, types_.groundnetwork_type(), 0, 0);
        symtab_.declare("WalkerDelta", SymbolKind::Builtin, types_.constellation_type(), 0, 0);
    }

public:
    SemanticAnalyzer() {
        register_builtins();
    }

    Diagnostics& diagnostics() { return diag_; }
    TypeContext& types() { return types_; }

    bool analyze(ProgramNode* root) {
        if (!root) return false;
        phase_ = Phase::Declare;
        root->accept(this);
        phase_ = Phase::Type;
        root->accept(this);
        phase_ = Phase::Flow;
        root->accept(this);
        // A warning, not an error: the program stays valid and the run-time
        // bounds check reports the access (only literal indexing is a hard error).
        for (const auto& check : pending_index_checks_) {
            if (!check.second->is_mutated) {
                std::cerr << check.first->line << ":" << check.first->col
                          << ": warning: array index is out of bounds for '"
                          << check.second->name << "'; the run-time bounds check will stop the program\n";
            }
        }
        pending_index_checks_.clear();
        // A shape taken from a variable holds only if nothing can change it.
        for (const auto& check : pending_matrix_checks_) {
            bool shape_holds = true;
            for (Symbol* sym : check.symbols)
                if (matrix_shape_unknown_.count(sym)) shape_holds = false;
            if (shape_holds) diag_.error(check.line, check.col, check.message);
        }
        pending_matrix_checks_.clear();
        phase_ = Phase::Type;
        run_annotation_pass(root);
        return !diag_.has_errors();
    }

    // --- Statements ---

    void visit(ProgramNode* node) override {
        if (phase_ == Phase::Declare) {
            declare_top_level(node);
            return;
        }
        for (auto stmt : node->statements) {
            if (stmt) {
                stmt->accept(this);
            }
        }
    }

    void visit(BlockNode* node) override {
        symtab_.push_scope();
        for (auto stmt : node->statements) {
            if (stmt) {
                stmt->accept(this);
            }
        }
        symtab_.pop_scope();
    }

    void visit(VarDeclNode* node) override {
        if (phase_ == Phase::Flow) return;
        const Type* decl_type = resolve_type_node(node->type);
        if (decl_type->kind == TypeKind::Void) {
            diag_.error(node->line, node->col,
                        "variables cannot have type 'Void'");
        }

        if (!node->initializer && phase_ == Phase::Type && !decl_type->is_error()) {
            switch (decl_type->kind) {
                case TypeKind::Int: case TypeKind::Double: case TypeKind::Boolean:
                case TypeKind::Distance: case TypeKind::Angle: case TypeKind::Duration:
                case TypeKind::Epoch: case TypeKind::Void:
                    break;  // scalars start at zero
                default:
                    diag_.error(node->line, node->col,
                                "variable '" + node->var_name + "' of type " + node->type->type_name +
                                " requires an initializer");
            }
        }

        if (node->initializer) {
            current_decl_var_name_ = node->var_name;
            node->initializer->accept(this);
            current_decl_var_name_ = "";
            const Type* init_type = get_type(node->initializer);

            auto* lit = dynamic_cast<ArrayLiteralNode*>(node->initializer);
            if (lit && lit->elements.empty() && decl_type->kind == TypeKind::Array) {
                // Code generation needs an element count and values; `[]` gives neither.
                diag_.error(node->line, node->col,
                            "empty array literal '[]' is not supported for '" + node->var_name +
                            "'; use Array<T>(size, value)");
            } else if (!types_.is_assignable(decl_type, init_type)) {
                diag_.error(node->line, node->col,
                            "cannot initialize variable '" + node->var_name + "' of type '" +
                            decl_type->to_string() + "' with value of type '" +
                            init_type->to_string() + "'");
            }
        }

        if (symtab_.current_scope() == symtab_.global_scope()) {
            if (top_level_declarations_.find(node) == top_level_declarations_.end()) {
                Symbol* sym = symtab_.declare(node->var_name, SymbolKind::Variable,
                                              decl_type, node->line, node->col);
                if (!sym) {
                    diag_.error(node->line, node->col,
                                "redeclaration of variable '" + node->var_name + "'");
                } else {
                    node->resolved_symbol = sym;
                }
            }
        } else {
            Symbol* sym = symtab_.declare(node->var_name, SymbolKind::Variable,
                                          decl_type, node->line, node->col);
            if (!sym) {
                diag_.error(node->line, node->col,
                            "redeclaration of variable '" + node->var_name + "'");
            } else {
                node->resolved_symbol = sym;
            }
        }
        if (node->resolved_symbol) {
            sym_depth_[node->resolved_symbol] = sweep_depth_;
            if (phase_ == Phase::Type) defined_symbols_.insert(node->resolved_symbol);
            auto* init_literal = dynamic_cast<ArrayLiteralNode*>(node->initializer);
            if (phase_ == Phase::Type && init_literal && decl_type->kind == TypeKind::Array) {
                literal_length_[node->resolved_symbol] = init_literal->elements.size();
            }
            std::size_t rows = 0, cols = 0;
            std::vector<Symbol*> sources;
            if (phase_ == Phase::Type && is_double_matrix(decl_type) &&
                static_matrix_shape(node->initializer, rows, cols, sources)) {
                matrix_shape_[node->resolved_symbol] = {rows, cols};
                matrix_shape_sources_[node->resolved_symbol] = sources;
                // `let b = a` shares a's rows: a change to either reshapes both.
                if (dynamic_cast<IdentifierNode*>(node->initializer)) {
                    matrix_shape_unknown_.insert(node->resolved_symbol);
                    for (Symbol* source : sources) matrix_shape_unknown_.insert(source);
                }
            }
        }
    }

    void visit(AssignNode* node) override {
        if (phase_ == Phase::Flow) {
            Symbol* sym = root_symbol(node->lvalue);
            if (in_sweep_ && sym) {
                bool is_outer = (sym_depth_.find(sym) != sym_depth_.end() && sym_depth_[sym] < sweep_depth_);
                if (sym->kind == SymbolKind::AxisVar || sym->is_readonly) {
                    diag_.error(node->line, node->col,
                                "cannot assign to read-only variable '" + sym->name + "'");
                } else if (is_outer && node->op != AssignOp::Add && node->op != AssignOp::Mul) {
                    diag_.error(node->line, node->col,
                                "cannot assign to outer variable '" + sym->name +
                                "' inside a sweep");
                } else if (is_outer &&
                           (sym->type->kind != TypeKind::Int &&
                            sym->type->kind != TypeKind::Double)) {
                    diag_.error(node->line, node->col,
                                "sweep reductions require an outer Int or Double variable");
                } else if (is_outer) {
                    sym->is_reduction = true;
                }
            }
            return;
        }
        if (!node->lvalue) return;

        if (phase_ == Phase::Type) {
            if (auto target = reshaped_array(node->lvalue))
                if (Symbol* sym = symtab_.lookup(target->name)) matrix_shape_unknown_.insert(sym);
            matrix_escapes(node->rvalue);
        }

        // Check lvalue validity (S-A1)
        bool valid_lvalue = false;
        std::string var_name = "";

        if (auto id = dynamic_cast<IdentifierNode*>(node->lvalue)) {
            valid_lvalue = true;
            var_name = id->name;
        } else if (dynamic_cast<AttributeAccessNode*>(node->lvalue) ||
                   dynamic_cast<ArrayIndexNode*>(node->lvalue)) {
            valid_lvalue = true;
        }

        if (!valid_lvalue) {
            diag_.error(node->line, node->col,
                        "invalid assignment target; target must be a variable, member access, or array element");
            return;
        }

        // Check if assigned variable is read-only (e.g. sweep axis var)
        if (!var_name.empty()) {
            Symbol* sym = symtab_.lookup(var_name);
            if (phase_ != Phase::Flow && sym && sym->is_readonly &&
                !(in_sweep_ && phase_ == Phase::Type)) {
                diag_.error(node->line, node->col, "cannot assign to read-only variable '" + var_name + "'");
            } else if (sym) {
                sym->is_mutated = true;
            }
        }

        // Check read-only attribute mutation
        if (phase_ != Phase::Flow) {
        if (auto attr = dynamic_cast<AttributeAccessNode*>(node->lvalue)) {
            if (attr->object) {
                attr->object->accept(this);
                const Type* obj_t = get_type(attr->object);

                if (obj_t->kind == TypeKind::Orbit) {
                    diag_.error(node->line, node->col, "cannot assign to read-only attribute '" + attr->field + "' of Orbit");
                } else if (obj_t->kind == TypeKind::SpatialVector) {
                    diag_.error(node->line, node->col, "cannot assign to read-only attribute '" + attr->field + "' of SpatialVector");
                } else if (obj_t->kind == TypeKind::FOV) {
                    diag_.error(node->line, node->col, "cannot assign to read-only attribute '" + attr->field + "' of FOV");
                } else if ((obj_t->kind == TypeKind::Constellation || obj_t->kind == TypeKind::GroundNetwork) &&
                           (attr->field == "size" || attr->field == "label")) {
                    diag_.error(node->line, node->col, "cannot assign to read-only collection attribute '" + attr->field + "'");
                } else if ((obj_t->kind == TypeKind::Satellite || obj_t->kind == TypeKind::Target ||
                            is_ground_asset_kind(obj_t->kind)) && attr->field == "label") {
                    diag_.error(node->line, node->col, "cannot assign to read-only attribute 'label' of " +
                                obj_t->to_string());
                }
            }
            }
        }

        node->lvalue->accept(this);
        const Type* target_type = get_type(node->lvalue);

        // Prevent mutation of collection membership (Whitepaper §2.4).
        // Checked after the lvalue is visited, so the collection's type is known.
        if (auto arr_idx = dynamic_cast<ArrayIndexNode*>(node->lvalue)) {
            if (arr_idx->array_obj) {
                const Type* arr_t = get_type(arr_idx->array_obj);
                if (arr_t->kind == TypeKind::Constellation || arr_t->kind == TypeKind::GroundNetwork) {
                    diag_.error(node->line, node->col, "collection membership is immutable");
                    return;
                }
            }
        }

        if (node->rvalue) {
            node->rvalue->accept(this);
            const Type* val_type = get_type(node->rvalue);

            if (!types_.is_assignable(target_type, val_type)) {
                diag_.error(node->line, node->col,
                            "cannot assign value of type '" + val_type->to_string() +
                            "' to target of type '" + target_type->to_string() + "'");
            }
        }
    }

    void visit(ExprStmtNode* node) override {
        if (phase_ == Phase::Flow) return;
        if (node->expr) {
            node->expr->accept(this);
        }
    }

    void visit(SweepStmtNode* node) override {
        if (phase_ == Phase::Flow) {
            bool previous = in_sweep_;
            in_sweep_ = true;
            sweep_depth_++;
            for (auto axis : node->iteration_axes) {
                if (axis) flow_axis_names_.insert(axis->var_name);
            }
            if (node->temporal_axis) flow_axis_names_.insert(node->temporal_axis->var_name);
            if (node->body) node->body->accept(this);
            for (auto axis : node->iteration_axes) {
                if (axis) flow_axis_names_.erase(axis->var_name);
            }
            if (node->temporal_axis) flow_axis_names_.erase(node->temporal_axis->var_name);
            in_sweep_ = previous;
            sweep_depth_--;
            return;
        }
        bool prev_in_sweep = in_sweep_;
        in_sweep_ = true;
        sweep_depth_++;

        symtab_.push_scope(true /* is_sweep */);

        for (auto axis : node->iteration_axes) {
            if (!axis) continue;
            if (symtab_.lookup(axis->var_name)) {
                diag_.error(node->line, node->col, "sweep axis '" + axis->var_name + "' shadows an existing variable");
            }
            const Type* coll_type = types_.error_type();
            if (axis->collection) {
                axis->collection->accept(this);
                coll_type = get_type(axis->collection);
            }

            const Type* elem_type = types_.error_type();
            if (coll_type->kind == TypeKind::Constellation) {
                elem_type = types_.satellite_type();
            } else if (coll_type->kind == TypeKind::GroundNetwork) {
                elem_type = types_.groundasset_type();
            } else if (coll_type->kind == TypeKind::Array) {
                elem_type = coll_type->elem_type ? coll_type->elem_type : types_.error_type();
            } else if (!coll_type->is_error()) {
                diag_.error(node->line, node->col,
                            "sweep iteration axis requires Constellation, GroundNetwork, or Array, got '" +
                            coll_type->to_string() + "'");
            }

            Symbol* sym = symtab_.declare(axis->var_name, SymbolKind::AxisVar, elem_type, node->line, node->col, true /* is_readonly */);
            if (!sym) {
                diag_.error(node->line, node->col, "redeclaration of sweep axis variable '" + axis->var_name + "'");
            } else {
                sym_depth_[sym] = sweep_depth_;
            }
        }

        if (node->temporal_axis) {
            auto t_axis = node->temporal_axis;
            const Type* time_coll_type = types_.error_type();
            if (t_axis->collection) {
                t_axis->collection->accept(this);
                time_coll_type = get_type(t_axis->collection);
            }

            if (time_coll_type->kind != TypeKind::TimeGrid && !time_coll_type->is_error()) {
                diag_.error(node->line, node->col,
                            "sweep temporal axis requires TimeGrid, got '" + time_coll_type->to_string() + "'");
            }

            if (!symtab_.lookup_local(t_axis->var_name) && symtab_.lookup(t_axis->var_name)) {
                diag_.error(node->line, node->col, "sweep axis '" + t_axis->var_name + "' shadows an existing variable");
            }
            Symbol* sym = symtab_.declare(t_axis->var_name, SymbolKind::AxisVar, types_.epoch_type(),
                                          node->line, node->col, true /* is_readonly */);
            if (!sym) {
                diag_.error(node->line, node->col, "redeclaration of temporal sweep variable '" + t_axis->var_name + "'");
            } else {
                sym_depth_[sym] = sweep_depth_;
            }
        }

        if (node->body) {
            for (auto stmt : node->body->statements) {
                if (stmt) stmt->accept(this);
            }
        }

        symtab_.pop_scope();
        in_sweep_ = prev_in_sweep;
        sweep_depth_--;
    }

    void visit(WhenStmtNode* node) override {
        if (phase_ == Phase::Flow) {
            if (node->body) node->body->accept(this);
            return;
        }
        if (phase_ == Phase::Type && !in_sweep_) {
            diag_.error(node->line, node->col,
                        "when statement must be inside a sweep block");
        }
        if (node->condition) {
            node->condition->accept(this);
            const Type* cond_type = get_type(node->condition);
            if (cond_type->kind != TypeKind::Boolean && !cond_type->is_error()) {
                diag_.error(node->line, node->col,
                            "condition in when statement must be Boolean, got '" + cond_type->to_string() + "'");
            }
        }

        if (node->body) {
            node->body->accept(this);
        }
    }

    // --- Expressions ---

    void visit(LiteralNode* node) override {
        const std::string& lt = node->literal_type;
        if (lt == "Int") set_type(node, types_.int_type());
        else if (lt == "Double") set_type(node, types_.double_type());
        else if (lt == "String") set_type(node, types_.string_type());
        else if (lt == "Bool") set_type(node, types_.bool_type());
        else if (lt == "Distance") set_type(node, types_.distance_type());
        else if (lt == "Angle") set_type(node, types_.angle_type());
        else if (lt == "Duration") set_type(node, types_.duration_type());
        else set_type(node, types_.error_type());
    }

    void visit(IdentifierNode* node) override {
        if (phase_ == Phase::Flow) return;
        // Handle qualified names like Frame::ECI, AttitudeLaw::NadirPointing, etc.
        if (node->name.find("::") != std::string::npos) {
            if (node->name == "Frame::ECI" || node->name == "Frame::ECEF" ||
                node->name == "Frame::ENU" || node->name == "Frame::Body") {
                set_type(node, types_.frame_type());
                return;
            }
            if (node->name.rfind("AttitudeLaw::", 0) == 0) {
                set_type(node, types_.attitudelaw_type());
                return;
            }
            if (node->name == "Sensor::None") {
                set_type(node, types_.sensor_type());
                return;
            }
        }

        Symbol* sym = symtab_.lookup(node->name);
        if (!sym) {
            diag_.error(node->line, node->col, "use of undeclared identifier '" + node->name + "'");
            set_type(node, types_.error_type());
        } else {
            if (phase_ == Phase::Type && sym->kind == SymbolKind::Variable && defined_symbols_.find(sym) == defined_symbols_.end()) {
                diag_.error(node->line, node->col, "use of variable '" + node->name + "' before its declaration");
            }
            node->resolved_symbol = sym;
            set_type(node, sym->type);
        }
    }

    void visit(BinaryExprNode* node) override {
        node->left->accept(this);
        node->right->accept(this);

        const Type* lt = get_type(node->left);
        const Type* rt = get_type(node->right);

        if (lt->is_error() || rt->is_error()) {
            set_type(node, types_.error_type());
            return;
        }
        if (node->op == BinOp::Div || node->op == BinOp::Mod) {
            double divisor = 0.0;
            if (constant_value(node->right, divisor) && divisor == 0.0) {
                diag_.error(node->line, node->col,
                            "division by constant zero is not allowed");
                set_type(node, types_.error_type());
                return;
            }
        }

        switch (node->op) {
        case BinOp::Add:
        case BinOp::Sub: {
            // Int and Double arithmetic
            if (lt->kind == TypeKind::Int && rt->kind == TypeKind::Int) {
                set_type(node, types_.int_type());
                return;
            }
            if (lt->is_numeric() && rt->is_numeric()) {
                set_type(node, types_.double_type());
                return;
            }
            // Quantity ± Quantity (must be same quantity)
            if (lt->is_quantity() && rt->is_quantity()) {
                if (lt == rt) {
                    set_type(node, lt);
                    return;
                }
                diag_.error(node->line, node->col,
                            "cannot apply operator to mismatched units '" + lt->to_string() +
                            "' and '" + rt->to_string() + "'");
                set_type(node, types_.error_type());
                return;
            }
            // Epoch & Duration
            if (node->op == BinOp::Sub && lt->kind == TypeKind::Epoch && rt->kind == TypeKind::Epoch) {
                set_type(node, types_.duration_type());
                return;
            }
            if (node->op == BinOp::Add && lt->kind == TypeKind::Epoch && rt->kind == TypeKind::Epoch) {
                diag_.error(node->line, node->col, "cannot add two Epochs");
                set_type(node, types_.error_type());
                return;
            }
            if (lt->kind == TypeKind::Epoch && rt->kind == TypeKind::Duration) {
                set_type(node, types_.epoch_type());
                return;
            }
            if (node->op == BinOp::Add && lt->kind == TypeKind::Duration && rt->kind == TypeKind::Epoch) {
                set_type(node, types_.epoch_type());
                return;
            }
            if (lt->kind == TypeKind::Duration && rt->kind == TypeKind::Duration) {
                set_type(node, types_.duration_type());
                return;
            }
            // SpatialVector ± SpatialVector
            if (lt->kind == TypeKind::SpatialVector && rt->kind == TypeKind::SpatialVector) {
                if (lt->frame == rt->frame) {
                    set_type(node, lt);
                    return;
                }
                diag_.error(node->line, node->col,
                            "frame mismatch in vector operation: " + frame_to_string(lt->frame) +
                            " vs " + frame_to_string(rt->frame));
                set_type(node, types_.error_type());
                return;
            }
            break;
        }

        case BinOp::Mul: {
            if (lt->kind == TypeKind::Int && rt->kind == TypeKind::Int) {
                set_type(node, types_.int_type());
                return;
            }
            if (lt->is_numeric() && rt->is_numeric()) {
                set_type(node, types_.double_type());
                return;
            }
            // Scaling quantities: Quantity * Number or Number * Quantity -> Quantity
            if (lt->is_quantity() && rt->is_numeric()) {
                set_type(node, lt);
                return;
            }
            if (lt->is_numeric() && rt->is_quantity()) {
                set_type(node, rt);
                return;
            }
            // Duration * Number or Number * Duration -> Duration
            if (lt->kind == TypeKind::Duration && rt->is_numeric()) {
                set_type(node, types_.duration_type());
                return;
            }
            if (lt->is_numeric() && rt->kind == TypeKind::Duration) {
                set_type(node, types_.duration_type());
                return;
            }
            // SpatialVector * Number or Number * SpatialVector -> SpatialVector
            if (lt->kind == TypeKind::SpatialVector && rt->is_numeric()) {
                set_type(node, lt);
                return;
            }
            if (lt->is_numeric() && rt->kind == TypeKind::SpatialVector) {
                set_type(node, rt);
                return;
            }
            break;
        }

        case BinOp::Div: {
            if (lt->is_numeric() && rt->is_numeric()) {
                set_type(node, (lt->kind == TypeKind::Int && rt->kind == TypeKind::Int) ? types_.int_type() : types_.double_type());
                return;
            }
            // Quantity / Number -> Quantity
            if (lt->is_quantity() && rt->is_numeric()) {
                set_type(node, lt);
                return;
            }
            // Quantity / Quantity (same) -> Double
            if (lt->is_quantity() && rt->is_quantity() && lt == rt) {
                set_type(node, types_.double_type());
                return;
            }
            // Duration / Number -> Duration
            if (lt->kind == TypeKind::Duration && rt->is_numeric()) {
                set_type(node, types_.duration_type());
                return;
            }
            // Duration / Duration -> Double
            if (lt->kind == TypeKind::Duration && rt->kind == TypeKind::Duration) {
                set_type(node, types_.double_type());
                return;
            }
            // SpatialVector / Number -> SpatialVector
            if (lt->kind == TypeKind::SpatialVector && rt->is_numeric()) {
                set_type(node, lt);
                return;
            }
            break;
        }

        case BinOp::Mod: {
            if (lt->kind == TypeKind::Int && rt->kind == TypeKind::Int) {
                set_type(node, types_.int_type());
                return;
            }
            diag_.error(node->line, node->col, "modulo operator '%' requires Int operands");
            set_type(node, types_.error_type());
            return;
        }

        case BinOp::Eq:
        case BinOp::Neq: {
            bool comparable = false;
            if (lt->is_numeric() && rt->is_numeric()) {
                comparable = true;
            } else if (lt == rt) {
                TypeKind k = lt->kind;
                if (k == TypeKind::Int || k == TypeKind::Double || k == TypeKind::Boolean || 
                    k == TypeKind::String || k == TypeKind::Distance || k == TypeKind::Angle || 
                    k == TypeKind::Duration || k == TypeKind::Epoch || k == TypeKind::Frame) {
                    comparable = true;
                }
            }
            if (comparable) {
                set_type(node, types_.bool_type());
                return;
            }
            diag_.error(node->line, node->col, "equality operators require comparable types");
            set_type(node, types_.error_type());
            break;
        }

        case BinOp::Lt:
        case BinOp::Le:
        case BinOp::Gt:
        case BinOp::Ge: {
            if ((lt->is_numeric() && rt->is_numeric()) ||
                (lt->is_quantity() && rt->is_quantity() && lt == rt) ||
                (lt->kind == TypeKind::Epoch && rt->kind == TypeKind::Epoch) ||
                (lt->kind == TypeKind::Duration && rt->kind == TypeKind::Duration)) {
                set_type(node, types_.bool_type());
                return;
            }
            break;
        }

        case BinOp::And:
        case BinOp::Or: {
            if (lt->kind == TypeKind::Boolean && rt->kind == TypeKind::Boolean) {
                set_type(node, types_.bool_type());
                return;
            }
            diag_.error(node->line, node->col, "logical operators require Boolean operands");
            set_type(node, types_.error_type());
            return;
        }
        }

        diag_.error(node->line, node->col,
                    "invalid binary operation between '" + lt->to_string() + "' and '" + rt->to_string() + "'");
        set_type(node, types_.error_type());
    }

    void visit(UnaryExprNode* node) override {
        node->operand->accept(this);
        const Type* ot = get_type(node->operand);

        if (ot->is_error()) {
            set_type(node, types_.error_type());
            return;
        }

        if (node->op == UnOp::Neg) {
            if (ot->is_numeric() || ot->is_quantity() || ot->kind == TypeKind::SpatialVector) {
                set_type(node, ot);
                return;
            }
            diag_.error(node->line, node->col, "cannot apply unary negation to type '" + ot->to_string() + "'");
            set_type(node, types_.error_type());
        } else if (node->op == UnOp::Not) {
            if (ot->kind == TypeKind::Boolean) {
                set_type(node, types_.bool_type());
                return;
            }
            diag_.error(node->line, node->col, "operand of '!' must be Boolean, got '" + ot->to_string() + "'");
            set_type(node, types_.error_type());
        }
    }

    static bool is_ground_asset_kind(TypeKind k) {
        return k == TypeKind::GroundStation || k == TypeKind::Target || k == TypeKind::GroundAsset;
    }

    void visit(ArrayLiteralNode* node) override {
        if (node->elements.empty()) {
            // Empty array literal: type will be inferred from context if available, else default to Error or Any
            set_type(node, types_.get_array(types_.error_type()));
            return;
        }

        const Type* common_type = nullptr;
        for (auto elem : node->elements) {
            if (!elem) continue;
            elem->accept(this);
            const Type* et = get_type(elem);
            if (!common_type) {
                common_type = et;
            } else if (common_type != et) {
                if (common_type->is_numeric() && et->is_numeric()) {
                    common_type = types_.double_type();
                } else if (is_ground_asset_kind(common_type->kind) && is_ground_asset_kind(et->kind)) {
                    // GroundStation and Target mix into a GroundNetwork (whitepaper 2.4)
                    common_type = types_.groundasset_type();
                } else if (!common_type->is_error() && !et->is_error()) {
                    diag_.error(node->line, node->col,
                                "array elements must have consistent types: " +
                                common_type->to_string() + " vs " + et->to_string());
                }
            }
        }
        set_type(node, types_.get_array(common_type ? common_type : types_.error_type()));
    }

    void visit(ArrayIndexNode* node) override {
        node->array_obj->accept(this);
        node->index->accept(this);

        const Type* at = get_type(node->array_obj);
        const Type* it = get_type(node->index);

        if (it->kind != TypeKind::Int && !it->is_error()) {
            diag_.error(node->line, node->col, "array index must be Int, got '" + it->to_string() + "'");
        }
        double index = 0.0;
        auto literal_array = dynamic_cast<ArrayLiteralNode*>(node->array_obj);
        if (literal_array && constant_value(node->index, index) &&
            index >= 0.0 && index >= literal_array->elements.size()) {
            diag_.error(node->line, node->col, "array index is out of bounds for this literal");
        }
        if (literal_array && constant_value(node->index, index) && index < 0.0) {
            diag_.error(node->line, node->col, "array index is out of bounds for this literal");
        }
        // A variable declared with an array literal keeps that length unless the
        // whole variable is assigned again; checked after all phases, once
        // is_mutated is known.
        if (phase_ == Phase::Type && !literal_array && constant_value(node->index, index)) {
            if (auto id = dynamic_cast<IdentifierNode*>(node->array_obj)) {
                Symbol* sym = symtab_.lookup(id->name);
                auto known = sym ? literal_length_.find(sym) : literal_length_.end();
                if (known != literal_length_.end() &&
                    (index < 0.0 || index >= static_cast<double>(known->second))) {
                    const std::pair<ArrayIndexNode*, Symbol*> check{node, sym};
                    if (std::find(pending_index_checks_.begin(), pending_index_checks_.end(), check) ==
                        pending_index_checks_.end()) {
                        pending_index_checks_.push_back(check);
                    }
                }
            }
        }

        if (at->kind == TypeKind::Array) {
            set_type(node, at->elem_type ? at->elem_type : types_.error_type());
        } else if (at->kind == TypeKind::Constellation) {
            set_type(node, types_.satellite_type());
        } else if (at->kind == TypeKind::GroundNetwork) {
            set_type(node, types_.groundasset_type());
        } else if (!at->is_error()) {
            diag_.error(node->line, node->col, "cannot index into non-indexable type '" + at->to_string() + "'");
            set_type(node, types_.error_type());
        } else {
            set_type(node, types_.error_type());
        }
    }

    void visit(AttributeAccessNode* node) override {
        node->object->accept(this);
        const Type* ot = get_type(node->object);

        if (ot->is_error()) {
            set_type(node, types_.error_type());
            return;
        }

        const std::string& field = node->field;

        // SpatialVector
        if (ot->kind == TypeKind::SpatialVector) {
            if (field == "x" || field == "y" || field == "z") {
                set_type(node, types_.double_type());
                return;
            }
            if (field == "frame") {
                set_type(node, types_.frame_type());
                return;
            }
        }

        // Satellite
        if (ot->kind == TypeKind::Satellite) {
            if (field == "orbit") { set_type(node, types_.orbit_type()); return; }
            if (field == "mass" || field == "drag_coefficient") { set_type(node, types_.double_type()); return; }
            if (field == "primary_sensor") { set_type(node, types_.sensor_type()); return; }
            if (field == "attitude") { set_type(node, types_.attitudelaw_type()); return; }
            if (field == "label") { set_type(node, types_.string_type()); return; }
        }

        // GroundStation
        if (ot->kind == TypeKind::GroundStation || ot->kind == TypeKind::GroundAsset) {
            if (field == "latitude" || field == "longitude" || field == "min_elevation") {
                set_type(node, types_.angle_type()); return;
            }
            if (field == "altitude") { set_type(node, types_.distance_type()); return; }
            if (field == "label") { set_type(node, types_.string_type()); return; }
        }

        // Target
        if (ot->kind == TypeKind::Target) {
            if (field == "latitude" || field == "longitude") { set_type(node, types_.angle_type()); return; }
            if (field == "altitude") { set_type(node, types_.distance_type()); return; }
            if (field == "label") { set_type(node, types_.string_type()); return; }
        }

        // Collections size
        if (ot->kind == TypeKind::Constellation || ot->kind == TypeKind::GroundNetwork) {
            if (field == "size") { set_type(node, types_.int_type()); return; }
            // Whitepaper 2.4: label defaults to the variable name.
            if (field == "label") {
                if (!dynamic_cast<IdentifierNode*>(node->object)) {
                    diag_.error(node->line, node->col,
                                "'label' of a collection needs a named variable");
                    set_type(node, types_.error_type()); return;
                }
                set_type(node, types_.string_type()); return;
            }
        }

        // Orbit
        if (ot->kind == TypeKind::Orbit) {
            if (field == "a") { set_type(node, types_.distance_type()); return; }
            if (field == "e") { set_type(node, types_.double_type()); return; }
            if (field == "i" || field == "raan" || field == "argp" || field == "nu") {
                set_type(node, types_.angle_type());
                return;
            }
            if (field == "pos" || field == "vel") {
                set_type(node, types_.get_spatial_vector(FrameKind::ECI));
                return;
            }
        }

        if (ot->kind == TypeKind::FOV) {
            if (field == "half_angle" || field == "azimuth" || field == "elevation") {
                set_type(node, types_.angle_type());
                return;
            }
        }

        if (ot->kind == TypeKind::Sensor) {
            if (field == "fov") { set_type(node, types_.fov_type()); return; }
            if (field == "boresight") { set_type(node, types_.get_spatial_vector(FrameKind::Body)); return; }
            if (field == "range_limit") { set_type(node, types_.distance_type()); return; }
        }

        diag_.error(node->line, node->col, "type '" + ot->to_string() + "' has no attribute '" + field + "'");
        set_type(node, types_.error_type());
    }

    void visit(MethodCallNode* node) override {
        node->object->accept(this);
        const Type* ot = get_type(node->object);

        const bool matrix_method = node->method_name == "transpose" ||
                                   node->method_name == "inverse" ||
                                   node->method_name == "det" || node->method_name == "mult";
        for (auto arg : node->args) {
            if (arg && arg->value) {
                arg->value->accept(this);
                if (!matrix_method) matrix_escapes(arg->value);
            }
        }

        if (ot->is_error()) {
            set_type(node, types_.error_type());
            return;
        }

        const std::string& method = node->method_name;
        size_t argc = node->args.size();

        // 1. SpatialVector methods
        if (ot->kind == TypeKind::SpatialVector) {
            if (method == "magnitude") {
                if (argc != 0) diag_.error(node->line, node->col, "magnitude() takes 0 arguments");
                set_type(node, types_.double_type());
                return;
            }
            if (method == "unit") {
                if (argc != 0) diag_.error(node->line, node->col, "unit() takes 0 arguments");
                set_type(node, ot);
                return;
            }
            if (method == "dot" || method == "cross" || method == "distance") {
                if (argc != 1) {
                    diag_.error(node->line, node->col, method + "() takes exactly 1 SpatialVector argument");
                    set_type(node, types_.error_type());
                    return;
                }
                const Type* arg_t = get_type(node->args[0]->value);
                const bool ground_arg = arg_t->kind == TypeKind::GroundStation ||
                                        arg_t->kind == TypeKind::Target ||
                                        arg_t->kind == TypeKind::GroundAsset;
                if (method == "distance" && ground_arg) {
                    // Distance to a ground entity uses its ECEF position.
                    if (ot->frame != FrameKind::ECEF) {
                        diag_.error(node->line, node->col,
                                    "distance() to a ground entity requires receiver to be SpatialVector<Frame::ECEF>");
                    }
                } else if (arg_t->kind != TypeKind::SpatialVector && !arg_t->is_error()) {
                    diag_.error(node->line, node->col, method + "() expects a SpatialVector argument");
                } else if (arg_t->kind == TypeKind::SpatialVector && arg_t->frame != ot->frame) {
                    diag_.error(node->line, node->col,
                                "frame mismatch in " + method + "(): " + frame_to_string(ot->frame) +
                                " vs " + frame_to_string(arg_t->frame));
                }

                if (method == "dot") set_type(node, types_.double_type());
                else if (method == "cross") set_type(node, ot);
                else set_type(node, types_.distance_type());
                return;
            }
            if (method == "elevation" || method == "has_line_of_sight") {
                // receiver must be ECEF
                if (ot->frame != FrameKind::ECEF) {
                    diag_.error(node->line, node->col, method + "() requires receiver to be SpatialVector<Frame::ECEF>");
                }
                if (argc != 2) {
                    diag_.error(node->line, node->col, method + "() takes 2 arguments: (GroundStation/Target, Epoch)");
                } else {
                    const Type* t0 = get_type(node->args[0]->value);
                    const Type* t1 = get_type(node->args[1]->value);
                    if (t0->kind != TypeKind::GroundStation && t0->kind != TypeKind::Target && t0->kind != TypeKind::GroundAsset && !t0->is_error()) {
                        diag_.error(node->line, node->col, "first argument to " + method + "() must be GroundStation or Target");
                    }
                    if (t1->kind != TypeKind::Epoch && !t1->is_error()) {
                        diag_.error(node->line, node->col, "second argument to " + method + "() must be Epoch");
                    }
                }
                set_type(node, method == "elevation" ? types_.angle_type() : types_.bool_type());
                return;
            }
            if (method == "in_frame") {
                if (argc < 1 || argc > 3) {
                    diag_.error(node->line, node->col,
                                "in_frame() expects a target Frame, then a GroundStation or Target, an AttitudeLaw or an Epoch as the conversion needs");
                    set_type(node, types_.error_type());
                    return;
                }
                FrameKind target = FrameKind::Unknown;
                if (!frame_argument(node->args[0]->value, target)) {
                    diag_.error(node->line, node->col,
                                "first argument to in_frame() must be Frame::ECI, Frame::ECEF, Frame::ENU, or Frame::Body");
                    set_type(node, types_.error_type());
                    return;
                }
                if (target == FrameKind::Body) {
                    // Attitude and the Body frame are out of scope (decision I12)
                    diag_.error(node->line, node->col,
                                "in_frame(Frame::Body, ...) is not supported: the Body frame is out of scope");
                    set_type(node, types_.error_type());
                    return;
                }
                const FrameKind source = ot->frame;
                if (source != FrameKind::ECI && source != FrameKind::ECEF &&
                    source != FrameKind::ENU) {
                    diag_.error(node->line, node->col,
                                "in_frame() needs a SpatialVector in Frame::ECI, Frame::ECEF or Frame::ENU, got '" +
                                ot->to_string() + "'");
                    set_type(node, types_.error_type());
                    return;
                }
                // Arguments after the target frame, in order: a GroundStation or
                // Target when exactly one side is ENU, an AttitudeLaw (accepted only
                // by ECI to ECEF), and an Epoch when exactly one side is ECI.
                const bool needs_station = (source == FrameKind::ENU) != (target == FrameKind::ENU);
                const bool needs_epoch = (source == FrameKind::ECI) != (target == FrameKind::ECI);
                const std::string conversion =
                    frame_to_string(source) + "-to-" + frame_to_string(target);
                size_t next = 1;
                if (needs_station) {
                    const std::string form = target == FrameKind::ENU
                        ? "in_frame(Frame::ENU, ...)"
                        : conversion + " in_frame()";
                    if (next >= argc) {
                        diag_.error(node->line, node->col,
                                    form + " expects a GroundStation or Target as its second argument");
                    } else {
                        const Type* anchor = get_type(node->args[next]->value);
                        if (!is_ground_asset_kind(anchor->kind) && !anchor->is_error()) {
                            diag_.error(node->line, node->col,
                                        "second argument to " + form +
                                        " must be GroundStation or Target, got '" +
                                        anchor->to_string() + "'");
                        }
                        ++next;
                    }
                }
                if (next < argc && get_type(node->args[next]->value)->kind == TypeKind::AttitudeLaw) {
                    if (source != FrameKind::ECI || target != FrameKind::ECEF) {
                        diag_.error(node->line, node->col,
                                    "an AttitudeLaw argument is accepted only by the ECI-to-ECEF in_frame() conversion");
                    }
                    ++next;
                }
                if (needs_epoch) {
                    if (next >= argc) {
                        diag_.error(node->line, node->col,
                                    conversion + " in_frame() conversion requires an Epoch argument");
                    } else {
                        const Type* epoch = get_type(node->args[next]->value);
                        if (epoch->kind != TypeKind::Epoch && !epoch->is_error()) {
                            diag_.error(node->line, node->col,
                                        "argument " + std::to_string(next + 1) + " to " + conversion +
                                        " in_frame() must be Epoch, got '" + epoch->to_string() + "'");
                        }
                        ++next;
                    }
                }
                if (next < argc) {
                    diag_.error(node->line, node->col,
                                "too many arguments to in_frame() for the " + conversion + " conversion");
                }
                set_type(node, types_.get_spatial_vector(target));
                return;
            }
        }

        // 2. Satellite methods
        if (ot->kind == TypeKind::Satellite) {
            if (method == "position") {
                if (argc != 1) {
                    diag_.error(node->line, node->col, "Satellite.position() requires 1 Epoch argument");
                } else {
                    const Type* epoch_t = get_type(node->args[0]->value);
                    if (epoch_t->kind != TypeKind::Epoch && !epoch_t->is_error()) {
                        diag_.error(node->line, node->col, "Satellite.position() argument must be Epoch");
                    }
                }
                set_type(node, types_.get_spatial_vector(FrameKind::ECI));
                return;
            }
        }

        // 3. GroundStation & Target position() methods
        if (ot->kind == TypeKind::GroundStation || ot->kind == TypeKind::Target || ot->kind == TypeKind::GroundAsset) {
            if (method == "position") {
                if (argc != 0) {
                    diag_.error(node->line, node->col, ot->to_string() + ".position() takes 0 arguments");
                }
                set_type(node, types_.get_spatial_vector(FrameKind::ECEF));
                return;
            }
        }

        // 4. Matrix methods on Array<Array<Double>>
        if (ot->kind == TypeKind::Array && ot->elem_type && ot->elem_type->kind == TypeKind::Array) {
            if (!ot->elem_type->elem_type ||
                ot->elem_type->elem_type->kind != TypeKind::Double) {
                diag_.error(node->line, node->col,
                            "matrix methods require Array<Array<Double>>");
                set_type(node, types_.error_type());
                return;
            }
            std::size_t rows = 0, cols = 0;
            std::vector<Symbol*> shape_symbols;
            bool known_shape = static_matrix_shape(node->object, rows, cols, shape_symbols);
            // A shape that depends on variables is confirmed after all phases,
            // once every assignment to them has been seen.
            auto shape_error = [&](const std::string& message, const std::vector<Symbol*>& symbols) {
                if (symbols.empty()) {
                    diag_.error(node->line, node->col, message);
                } else if (phase_ == Phase::Type &&
                           std::none_of(pending_matrix_checks_.begin(), pending_matrix_checks_.end(),
                                        [&](const PendingMatrixCheck& check) {
                                            return check.line == node->line && check.col == node->col;
                                        })) {
                    pending_matrix_checks_.push_back({node->line, node->col, message, symbols});
                }
            };
            if (known_shape && cols == 0) {
                shape_error(method + "() requires a matrix whose rows all have the same length",
                            shape_symbols);
                known_shape = false;
            }
            if (method == "transpose" || method == "inverse") {
                if (argc != 0) diag_.error(node->line, node->col, method + "() takes 0 arguments");
                if (method == "inverse" && known_shape && rows != cols)
                    shape_error("inverse() requires a square matrix", shape_symbols);
                set_type(node, ot);
                return;
            }
            if (method == "det") {
                if (argc != 0) diag_.error(node->line, node->col, "det() takes 0 arguments");
                if (known_shape && rows != cols)
                    shape_error("det() requires a square matrix", shape_symbols);
                set_type(node, types_.double_type());
                return;
            }
            if (method == "mult") {
                if (argc != 1) {
                    diag_.error(node->line, node->col, "mult() requires 1 argument");
                    set_type(node, types_.error_type());
                    return;
                }
                const Type* arg = get_type(node->args[0]->value);
                if (arg->kind == TypeKind::SpatialVector) {
                    if (known_shape && (rows != 3 || cols != 3))
                        shape_error("mult() with a SpatialVector requires a 3x3 matrix", shape_symbols);
                    set_type(node, arg);
                    return;
                }
                if (arg->kind != TypeKind::Array ||
                    !arg->elem_type || arg->elem_type->kind != TypeKind::Array ||
                    !arg->elem_type->elem_type ||
                    arg->elem_type->elem_type->kind != TypeKind::Double) {
                    diag_.error(node->line, node->col,
                                "mult() expects Array<Array<Double>> or SpatialVector");
                    set_type(node, types_.error_type());
                    return;
                }
                std::size_t arg_rows = 0, arg_cols = 0;
                std::vector<Symbol*> arg_symbols = shape_symbols;
                const bool known_arg =
                    static_matrix_shape(node->args[0]->value, arg_rows, arg_cols, arg_symbols);
                if (known_arg && arg_cols == 0) {
                    shape_error("mult() requires a matrix whose rows all have the same length",
                                arg_symbols);
                } else if (known_shape && known_arg && cols != arg_rows) {
                    shape_error("matrix dimensions are incompatible for mult()", arg_symbols);
                    if (arg_symbols.empty()) {
                        set_type(node, types_.error_type());
                        return;
                    }
                }
                set_type(node, ot);
                return;
            }
        }

        if (ot->kind == TypeKind::Orbit && method == "propagate") {
            if (argc != 3) {
                diag_.error(node->line, node->col,
                            "propagate() requires start, duration, and step");
            } else {
                const Type* start = get_type(node->args[0]->value);
                const Type* duration = get_type(node->args[1]->value);
                const Type* step = get_type(node->args[2]->value);
                if (start->kind != TypeKind::Epoch && !start->is_error())
                    diag_.error(node->line, node->col, "propagate start must be Epoch");
                if (duration->kind != TypeKind::Duration && !duration->is_error())
                    diag_.error(node->line, node->col, "propagate duration must be Duration");
                if (step->kind != TypeKind::Duration && !step->is_error())
                    diag_.error(node->line, node->col, "propagate step must be Duration");
            }
            set_type(node, types_.get_array(types_.orbit_type()));
            return;
        }

        diag_.error(node->line, node->col, "type '" + ot->to_string() + "' has no method named '" + method + "'");
        set_type(node, types_.error_type());
    }

    void visit(FunctionCallNode* node) override {
        std::string func_name = "";
        if (auto id = dynamic_cast<IdentifierNode*>(node->function)) {
            func_name = id->name;
        }

        for (auto arg : node->args) {
            if (arg && arg->value) {
                arg->value->accept(this);
                matrix_escapes(arg->value);
            }
        }

        if (func_name == "print") {
            if (node->args.empty()) {
                diag_.error(node->line, node->col, "print() requires at least one argument");
                set_type(node, types_.void_type());
                return;
            }
            static const TypeKind printable[] = {
                TypeKind::Int, TypeKind::Double, TypeKind::Boolean, TypeKind::String,
                TypeKind::Distance, TypeKind::Angle, TypeKind::Duration, TypeKind::Epoch
            };
            for (auto arg : node->args) {
                const Type* arg_type = get_type(arg->value);
                bool allowed = std::find(std::begin(printable), std::end(printable), arg_type->kind)
                               != std::end(printable);
                if (!allowed && !arg_type->is_error()) {
                    diag_.error(node->line, node->col,
                                "print() does not support values of type '" + arg_type->to_string() + "'");
                }
            }
            set_type(node, types_.void_type());
            return;
        }
        if (func_name == "Epoch") {
            set_type(node, types_.epoch_type());
            if (node->args.size() != 1) {
                diag_.error(node->line, node->col, "Epoch requires 1 String argument");
                return;
            }
            const Type* arg_type = get_type(node->args[0]->value);
            if (arg_type->kind != TypeKind::String && !arg_type->is_error()) {
                diag_.error(node->line, node->col, "Epoch argument must be String");
                return;
            }
            auto literal = dynamic_cast<LiteralNode*>(node->args[0]->value);
            if (literal && literal->literal_type == "String") {
                static const std::regex format(
                    R"(^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$)");
                if (!std::regex_match(literal->value, format) || !valid_epoch_string(literal->value)) {
                    diag_.error(node->line, node->col,
                                "Epoch string must match YYYY-MM-DDTHH:MM:SSZ");
                }
            }
            return;
        }
        if (func_name == "FOV::Circular" || func_name == "FOV::Rectangular") {
            set_type(node, types_.fov_type());
            const bool circular = func_name == "FOV::Circular";
            const std::vector<std::string> expected = circular
                ? std::vector<std::string>{"half_angle"}
                : std::vector<std::string>{"azimuth", "elevation"};
            if (node->args.size() != expected.size()) {
                diag_.error(node->line, node->col,
                            func_name + " requires " + std::to_string(expected.size()) + " named argument(s)");
                return;
            }
            std::unordered_set<std::string> seen;
            for (auto arg : node->args) {
                if (!arg || arg->name.empty() ||
                    std::find(expected.begin(), expected.end(), arg->name) == expected.end()) {
                    diag_.error(node->line, node->col,
                                "unknown or unnamed argument in " + func_name);
                    continue;
                }
                if (!seen.insert(arg->name).second) {
                    diag_.error(node->line, node->col,
                                "duplicate argument '" + arg->name + "' in " + func_name);
                }
                const Type* arg_type = get_type(arg->value);
                if (arg_type->kind != TypeKind::Angle && !arg_type->is_error()) {
                    diag_.error(node->line, node->col,
                                "argument '" + arg->name + "' in " + func_name + " must be Angle");
                }
            }
            for (const auto& name : expected) {
                if (!seen.count(name))
                    diag_.error(node->line, node->col,
                                "missing argument '" + name + "' in " + func_name);
            }
            return;
        }
        if (func_name == "Keplerian") {
            set_type(node, types_.orbit_type());
            if (node->args.size() != 6) {
                diag_.error(node->line, node->col, "Keplerian requires 6 parameters (a, e, i, raan, argp, nu)");
            } else {
                std::unordered_map<std::string, const ExprNode*> named_map;
                for (size_t idx = 0; idx < node->args.size(); ++idx) {
                    auto a = node->args[idx];
                    if (!a) continue;
                    if (!a->name.empty()) {
                        named_map[a->name] = a->value;
                    } else {
                        static const char* kPosNames[] = {"a", "e", "i", "raan", "argp", "nu"};
                        named_map[kPosNames[idx]] = a->value;
                    }
                }

                auto check_param = [&](const std::string& p_name, TypeKind expected_kind, const std::string& exp_str) {
                    auto it = named_map.find(p_name);
                    if (it == named_map.end() || !it->second) {
                        diag_.error(node->line, node->col, "missing parameter '" + p_name + "' in Keplerian");
                        return;
                    }
                    const Type* pt = get_type(it->second);
                    if (expected_kind == TypeKind::Double) {
                        if (!pt->is_numeric() && !pt->is_error()) {
                            diag_.error(node->line, node->col, "parameter '" + p_name + "' in Keplerian must be " + exp_str);
                        }
                    } else if (pt->kind != expected_kind && !pt->is_error()) {
                        diag_.error(node->line, node->col, "parameter '" + p_name + "' in Keplerian must be " + exp_str);
                    }
                };

                check_param("a", TypeKind::Distance, "Distance");
                check_param("e", TypeKind::Double, "Double");
                check_param("i", TypeKind::Angle, "Angle");
                check_param("raan", TypeKind::Angle, "Angle");
                check_param("argp", TypeKind::Angle, "Angle");
                check_param("nu", TypeKind::Angle, "Angle");
                double value = 0.0;
                if (constant_value(named_map["e"], value) && (value < 0.0 || value >= 1.0))
                    diag_.error(node->line, node->col, "Keplerian eccentricity e must satisfy 0 <= e < 1");
                if (constant_value(named_map["a"], value) && value <= 0.0)
                    diag_.error(node->line, node->col, "Keplerian semi-major axis a must be greater than zero");
            }
            return;
        }
        if (func_name == "CartesianState") {
            set_type(node, types_.orbit_type());
            if (node->args.size() != 2) {
                diag_.error(node->line, node->col, "CartesianState requires 2 arguments (pos, vel)");
                return;
            }

            const ExprNode* pos_expr = nullptr;
            const ExprNode* vel_expr = nullptr;

            for (size_t idx = 0; idx < node->args.size(); ++idx) {
                auto a = node->args[idx];
                if (!a) continue;
                if (a->name == "pos" || (a->name.empty() && idx == 0)) pos_expr = a->value;
                else if (a->name == "vel" || (a->name.empty() && idx == 1)) vel_expr = a->value;
                else diag_.error(node->line, node->col, "unknown argument '" + a->name + "' in CartesianState");
            }

            if (!pos_expr) {
                diag_.error(node->line, node->col, "missing 'pos' argument in CartesianState");
            } else {
                const Type* pos_t = get_type(pos_expr);
                if (pos_t->kind != TypeKind::SpatialVector || pos_t->frame != FrameKind::ECI) {
                    diag_.error(node->line, node->col, "pos argument of CartesianState must be SpatialVector<Frame::ECI>");
                }
            }

            if (!vel_expr) {
                diag_.error(node->line, node->col, "missing 'vel' argument in CartesianState");
            } else {
                const Type* vel_t = get_type(vel_expr);
                if (vel_t->kind != TypeKind::SpatialVector || vel_t->frame != FrameKind::ECI) {
                    diag_.error(node->line, node->col, "vel argument of CartesianState must be SpatialVector<Frame::ECI>");
                }
            }

            auto constant_vector = [](const ExprNode* expr, double values[3]) {
                auto vector = dynamic_cast<const TypeConstructorNode*>(expr);
                if (!vector || vector->args.size() != 3) return false;
                bool found[3] = {false, false, false};
                for (const Argument* arg : vector->args) {
                    if (!arg || !arg->value) return false;
                    unsigned index = arg->name == "x" ? 0 :
                                     arg->name == "y" ? 1 :
                                     arg->name == "z" ? 2 : 3;
                    if (index == 3 || found[index] ||
                        !constant_value(arg->value, values[index]))
                        return false;
                    found[index] = true;
                }
                return found[0] && found[1] && found[2];
            };
            double position[3];
            double velocity[3];
            if (pos_expr && vel_expr && constant_vector(pos_expr, position) &&
                constant_vector(vel_expr, velocity)) {
                const double mu = 3.986004418e14;
                bool valid = true;
                for (unsigned index = 0; index < 3; ++index)
                    valid = valid && std::isfinite(position[index]) &&
                            std::isfinite(velocity[index]);

                double radiusSquared = position[0] * position[0] +
                                       position[1] * position[1] +
                                       position[2] * position[2];
                double speedSquared = velocity[0] * velocity[0] +
                                      velocity[1] * velocity[1] +
                                      velocity[2] * velocity[2];
                double hx = position[1] * velocity[2] - position[2] * velocity[1];
                double hy = position[2] * velocity[0] - position[0] * velocity[2];
                double hz = position[0] * velocity[1] - position[1] * velocity[0];
                double angularMomentumSquared = hx * hx + hy * hy + hz * hz;
                valid = valid && std::isfinite(radiusSquared) && radiusSquared > 0.0 &&
                        std::isfinite(speedSquared) &&
                        std::isfinite(angularMomentumSquared) &&
                        angularMomentumSquared > 0.0;
                if (valid) {
                    double radius = std::sqrt(radiusSquared);
                    double energy = 0.5 * speedSquared - mu / radius;
                    double ex = (velocity[1] * hz - velocity[2] * hy) / mu -
                                position[0] / radius;
                    double ey = (velocity[2] * hx - velocity[0] * hz) / mu -
                                position[1] / radius;
                    double ez = (velocity[0] * hy - velocity[1] * hx) / mu -
                                position[2] / radius;
                    double eccentricitySquared = ex * ex + ey * ey + ez * ez;
                    valid = std::isfinite(energy) && energy < 0.0 &&
                            std::isfinite(eccentricitySquared) &&
                            eccentricitySquared >= 0.0 && eccentricitySquared < 1.0;
                }
                if (!valid)
                    diag_.error(node->line, node->col,
                                "constant CartesianState must describe a finite non-radial bound ellipse");
            }
            return;
        }
        if (func_name == "AttitudeLaw::TargetTracking") {
            set_type(node, types_.attitudelaw_type());
            if (node->args.size() != 1) {
                diag_.error(node->line, node->col, "AttitudeLaw::TargetTracking requires exactly 1 argument (target)");
                return;
            }
            auto arg = node->args[0];
            if (arg && !arg->name.empty() && arg->name != "target") {
                diag_.error(node->line, node->col, "unknown argument '" + arg->name + "' in AttitudeLaw::TargetTracking (expected 'target')");
            }
            const Type* target_t = get_type(arg->value);
            if (!target_t->is_error() &&
                target_t->kind != TypeKind::GroundStation &&
                target_t->kind != TypeKind::Target &&
                target_t->kind != TypeKind::GroundAsset) {
                diag_.error(node->line, node->col, "AttitudeLaw::TargetTracking expects GroundStation or Target");
            }
            return;
        }
        if (func_name == "LoadTLE") {
            set_type(node, types_.constellation_type());
            if (node->args.size() != 1) {
                diag_.error(node->line, node->col, "LoadTLE requires 1 String argument");
            } else {
                const Type* arg_t = get_type(node->args[0]->value);
                if (arg_t->kind != TypeKind::String && !arg_t->is_error()) {
                    diag_.error(node->line, node->col, "LoadTLE argument must be String, got '" + arg_t->to_string() + "'");
                }
            }
            return;
        }
        if (func_name == "WalkerDelta") {
            set_type(node, types_.constellation_type());
            if (node->args.size() != 4) {
                diag_.error(node->line, node->col, "WalkerDelta requires 4 arguments (sats, planes, inc, alt)");
            } else {
                std::unordered_map<std::string, const ExprNode*> named_map;
                for (size_t idx = 0; idx < node->args.size(); ++idx) {
                    auto a = node->args[idx];
                    if (!a) continue;
                    if (!a->name.empty()) {
                        named_map[a->name] = a->value;
                    } else {
                        static const char* kPosNames[] = {"sats", "planes", "inc", "alt"};
                        named_map[kPosNames[idx]] = a->value;
                    }
                }

                auto check_param = [&](const std::string& p_name, TypeKind expected_kind, const std::string& exp_str) {
                    auto it = named_map.find(p_name);
                    if (it == named_map.end() || !it->second) {
                        diag_.error(node->line, node->col, "missing parameter '" + p_name + "' in WalkerDelta");
                        return;
                    }
                    const Type* pt = get_type(it->second);
                    if (pt->kind != expected_kind && !pt->is_error()) {
                        diag_.error(node->line, node->col, "parameter '" + p_name + "' in WalkerDelta must be " + exp_str);
                    }
                };

                check_param("sats", TypeKind::Int, "Int");
                check_param("planes", TypeKind::Int, "Int");
                check_param("inc", TypeKind::Angle, "Angle");
                check_param("alt", TypeKind::Distance, "Distance");
                // A constellation needs at least one satellite, one plane and
                // an altitude above the surface.
                for (const char* positive : {"sats", "planes", "alt"}) {
                    double v = 0.0;
                    if (constant_value(named_map[positive], v) && v <= 0.0) {
                        diag_.error(node->line, node->col,
                                    std::string("WalkerDelta ") + positive + " must be positive");
                    }
                }
                double sats = 0.0, planes = 0.0;
                if (constant_value(named_map["sats"], sats) &&
                    constant_value(named_map["planes"], planes) &&
                    planes != 0.0 && std::fmod(sats, planes) != 0.0) {
                    diag_.error(node->line, node->col,
                                "WalkerDelta sats must be a multiple of planes");
                }
            }
            return;
        }
        if (func_name == "LoadGroundStations") {
            set_type(node, types_.groundnetwork_type());
            if (node->args.size() != 1) {
                diag_.error(node->line, node->col, "LoadGroundStations requires 1 String argument");
            } else {
                const Type* arg_t = get_type(node->args[0]->value);
                if (arg_t->kind != TypeKind::String && !arg_t->is_error()) {
                    diag_.error(node->line, node->col, "LoadGroundStations argument must be String, got '" + arg_t->to_string() + "'");
                }
            }
            return;
        }

        // Any other callee name: nothing declares a function symbol (the language
        // has no function definitions), so these checks report an error.
        Symbol* sym = symtab_.lookup(func_name);
        if (!sym && !func_name.empty()) {
            diag_.error(node->line, node->col, "call to undeclared function '" + func_name + "'");
            set_type(node, types_.error_type());
            return;
        }

        if (!sym) {
            diag_.error(node->line, node->col, "call target must be a function name");
            set_type(node, types_.error_type());
            return;
        }

        if (sym->kind != SymbolKind::Function) {
            diag_.error(node->line, node->col, "'" + func_name + "' is not a function");
            set_type(node, types_.error_type());
            return;
        }

        if (node->args.size() != sym->parameter_types.size()) {
            diag_.error(node->line, node->col,
                        "function '" + func_name + "' expects " +
                        std::to_string(sym->parameter_types.size()) + " argument(s), got " +
                        std::to_string(node->args.size()));
        }

        std::vector<bool> assigned(sym->parameter_types.size(), false);
        size_t next_positional = 0;
        bool saw_named = false;
        for (auto argument : node->args) {
            if (!argument || !argument->value) continue;

            size_t parameter_index = sym->parameter_types.size();
            if (!argument->name.empty()) {
                saw_named = true;
                for (size_t i = 0; i < sym->parameter_names.size(); ++i) {
                    if (sym->parameter_names[i] == argument->name) {
                        parameter_index = i;
                        break;
                    }
                }
                if (parameter_index == sym->parameter_types.size()) {
                    diag_.error(node->line, node->col,
                                "unknown argument '" + argument->name + "' in function '" + func_name + "'");
                    continue;
                }
            } else {
                if (saw_named) {
                    diag_.error(node->line, node->col,
                                "positional argument cannot follow named argument in function '" + func_name + "'");
                }
                while (next_positional < assigned.size() && assigned[next_positional]) {
                    ++next_positional;
                }
                parameter_index = next_positional++;
                if (parameter_index >= sym->parameter_types.size()) continue;
            }

            if (assigned[parameter_index]) {
                diag_.error(node->line, node->col,
                            "duplicate argument for parameter '" +
                            sym->parameter_names[parameter_index] + "' in function '" + func_name + "'");
                continue;
            }
            assigned[parameter_index] = true;

            const Type* argument_type = get_type(argument->value);
            const Type* parameter_type = sym->parameter_types[parameter_index];
            if (!types_.is_assignable(parameter_type, argument_type)) {
                diag_.error(node->line, node->col,
                            "argument '" + sym->parameter_names[parameter_index] + "' of function '" +
                            func_name + "' expects '" + parameter_type->to_string() +
                            "', got '" + argument_type->to_string() + "'");
            }
        }

        for (size_t i = 0; i < assigned.size(); ++i) {
            if (!assigned[i]) {
                diag_.error(node->line, node->col,
                            "missing argument '" + sym->parameter_names[i] +
                            "' in function '" + func_name + "'");
            }
        }

        set_type(node, sym->type);
    }

    void visit(TypeConstructorNode* node) override {
        const Type* t = resolve_type_node(node->construct_type);
        set_type(node, t);

        for (auto arg : node->args) {
            if (arg && arg->value) arg->value->accept(this);
        }

        if (t->is_error()) return;

        if (t->kind == TypeKind::Epoch) {
            if (node->args.size() != 1) {
                diag_.error(node->line, node->col, "Epoch requires 1 String argument");
                return;
            }
            const Type* arg_type = get_type(node->args[0]->value);
            if (arg_type->kind != TypeKind::String && !arg_type->is_error()) {
                diag_.error(node->line, node->col, "Epoch argument must be String");
                return;
            }
            auto literal = dynamic_cast<LiteralNode*>(node->args[0]->value);
            if (literal && literal->literal_type == "String") {
                static const std::regex format(
                    R"(^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$)");
                if (!std::regex_match(literal->value, format) || !valid_epoch_string(literal->value)) {
                    diag_.error(node->line, node->col,
                                "Epoch string must match YYYY-MM-DDTHH:MM:SSZ");
                }
            }
            return;
        }

        // Array<T>(size, fill_value)
        if (t->kind == TypeKind::Array) {
            if (node->args.size() != 2) {
                diag_.error(node->line, node->col,
                            "Array constructor requires 2 arguments: (size: Int, fill: " +
                            (t->elem_type ? t->elem_type->to_string() : "T") + "), got " +
                            std::to_string(node->args.size()));
                return;
            }
            const Type* size_type = get_type(node->args[0]->value);
            const Type* fill_type = get_type(node->args[1]->value);

            if (size_type->kind != TypeKind::Int && !size_type->is_error()) {
                diag_.error(node->line, node->col,
                            "first argument to Array constructor (size) must be Int, got '" + size_type->to_string() + "'");
            }
            if (t->elem_type && !types_.is_assignable(t->elem_type, fill_type)) {
                diag_.error(node->line, node->col,
                            "second argument to Array constructor must match element type '" +
                            t->elem_type->to_string() + "', got '" + fill_type->to_string() + "'");
            }
            return;
        }

        // SpatialVector<Frame::X>(x, y, z)
        if (t->kind == TypeKind::SpatialVector) {
            if (node->args.size() != 3) {
                diag_.error(node->line, node->col,
                            "SpatialVector constructor requires 3 components (x, y, z), got " +
                            std::to_string(node->args.size()));
                return;
            }
            std::unordered_set<std::string> component_names;
            for (size_t i = 0; i < node->args.size(); ++i) {
                auto arg = node->args[i];
                if (!arg || !arg->value) continue;
                if (arg->name.empty() ||
                    (arg->name != "x" && arg->name != "y" && arg->name != "z")) {
                    diag_.error(node->line, node->col,
                                "SpatialVector components must be named x, y, and z");
                } else if (!component_names.insert(arg->name).second) {
                    diag_.error(node->line, node->col,
                                "duplicate SpatialVector component '" + arg->name + "'");
                }
                const Type* comp_type = get_type(arg->value);
                if (!comp_type->is_numeric() && !comp_type->is_error()) {
                    diag_.error(node->line, node->col,
                                "SpatialVector component must be numeric (Double/Int), got '" + comp_type->to_string() + "'");
                }
            }
            return;
        }
        diag_.error(node->line, node->col, "type '" + t->to_string() + "' does not have a constructor");
        set_type(node, types_.error_type());
    }

    void visit(StructInitNode* node) override {
        const Type* t = resolve_type_node(node->struct_type);
        set_type(node, t);

        if (t->is_error()) return;

        std::string type_name = node->struct_type->type_name;
        const StructSchema* schema = DomainSchemaContext::find_schema(type_name);

        if (!schema) {
            diag_.error(node->line, node->col,
                        "cannot use block initializer on non-domain type '" + type_name + "'");
            set_type(node, types_.error_type());
            return;
        }

        std::unordered_map<std::string, bool> provided_fields;

        // 1. Validate fields supplied by user
        for (auto field : node->fields) {
            if (!field) continue;

            if (provided_fields.find(field->name) != provided_fields.end()) {
                diag_.error(node->line, node->col,
                            "duplicate field '" + field->name + "' in initialization of " + type_name);
                continue;
            }
            provided_fields[field->name] = true;

            auto it = std::find_if(schema->fields.begin(), schema->fields.end(),
                [&](const FieldSchema& fs) { return fs.name == field->name; });

            if (it == schema->fields.end()) {
                diag_.error(node->line, node->col,
                            "type '" + type_name + "' has no field named '" + field->name + "'");
                continue;
            }

            if (field->value) {
                field->value->accept(this);
                const Type* val_type = get_type(field->value);

                const bool int_to_double = val_type->kind == TypeKind::Int &&
                                           it->expected_kind == TypeKind::Double;
                if (!val_type->is_error() && val_type->kind != it->expected_kind && !int_to_double) {
                    auto kind_name = [](TypeKind k) {
                        switch(k) {
                            case TypeKind::Int: return "Int"; case TypeKind::Double: return "Double";
                            case TypeKind::Boolean: return "Boolean"; case TypeKind::String: return "String";
                            case TypeKind::Distance: return "Distance"; case TypeKind::Angle: return "Angle";
                            case TypeKind::Duration: return "Duration"; case TypeKind::Epoch: return "Epoch";
                            case TypeKind::Frame: return "Frame"; case TypeKind::Orbit: return "Orbit";
                            case TypeKind::FOV: return "FOV"; case TypeKind::Sensor: return "Sensor";
                            case TypeKind::AttitudeLaw: return "AttitudeLaw"; case TypeKind::Satellite: return "Satellite";
                            case TypeKind::GroundStation: return "GroundStation"; case TypeKind::Target: return "Target";
                            case TypeKind::Constellation: return "Constellation"; case TypeKind::GroundNetwork: return "GroundNetwork";
                            case TypeKind::GroundAsset: return "GroundAsset"; case TypeKind::Array: return "Array";
                            case TypeKind::SpatialVector: return "SpatialVector"; default: return "Unknown";
                        }
                    };
                    diag_.error(node->line, node->col,
                                "field '" + field->name + "' in " + type_name +
                                " expects type '" + std::string(kind_name(it->expected_kind)) +
                                "', but got '" + val_type->to_string() + "'");
                }
                else if (!val_type->is_error() && val_type->kind == TypeKind::Angle &&
                         (field->name == "latitude" || field->name == "min_elevation" ||
                          field->name == "longitude")) {
                    // Constant angles only; values known at run time are not checked.
                    // Longitude wraps, so both the -180..180 and the 0..360 conventions
                    // (and negative turns such as -280deg) are valid; only a value past a
                    // full turn is rejected.
                    double degrees = 0.0;
                    const double limit = field->name == "longitude" ? 360.0 : 90.0;
                    if (constant_angle_degrees(field->value, degrees) && std::fabs(degrees) > limit) {
                        const std::string bound = field->name == "longitude" ? "360deg" : "90deg";
                        diag_.error(node->line, node->col,
                                    "field '" + field->name + "' in " + type_name +
                                    " must be within -" + bound + " and " + bound);
                    }
                }
                else if (!val_type->is_error() && it->expected_frame != FrameKind::Unknown &&
                         val_type->frame != it->expected_frame) {
                    diag_.error(node->line, node->col,
                                "field '" + field->name + "' in " + type_name +
                                " expects SpatialVector<Frame::" + frame_to_string(it->expected_frame) +
                                ">, but got '" + val_type->to_string() + "'");
                }
            }
        }

        // 2. Check missing mandatory fields & desugar defaults
        for (const auto& fs : schema->fields) {
            if (provided_fields.find(fs.name) == provided_fields.end()) {
                if (fs.is_mandatory) {
                    diag_.error(node->line, node->col,
                                "missing mandatory field '" + fs.name + "' in " + type_name + " initialization");
                } else if (fs.default_fn) {
                    ExprNode* default_node = fs.default_fn(current_decl_var_name_, node->line, node->col);
                    default_node->accept(this);
                    node->fields.push_back(new FieldInit(fs.name, default_node));
                }
            }
        }
    }

    void visit(TimeGridNode* node) override {
        node->start_epoch->accept(this);
        node->end_epoch->accept(this);
        node->step_duration->accept(this);

        const Type* st = get_type(node->start_epoch);
        const Type* et = get_type(node->end_epoch);
        const Type* dt = get_type(node->step_duration);

        if (st->kind != TypeKind::Epoch && !st->is_error()) {
            diag_.error(node->line, node->col, "TimeGrid start must be Epoch, got '" + st->to_string() + "'");
        }
        if (et->kind != TypeKind::Epoch && !et->is_error()) {
            diag_.error(node->line, node->col, "TimeGrid end must be Epoch, got '" + et->to_string() + "'");
        }
        if (dt->kind != TypeKind::Duration && !dt->is_error()) {
            diag_.error(node->line, node->col, "TimeGrid step must be Duration, got '" + dt->to_string() + "'");
        }
        double step = 0.0;
        if (dt->kind == TypeKind::Duration && constant_value(node->step_duration, step) && step <= 0.0) {
            diag_.error(node->line, node->col, "TimeGrid step must be greater than zero");
        }
        std::string start, end;
        if (epoch_literal(node->start_epoch, start) && epoch_literal(node->end_epoch, end) &&
            valid_epoch_string(start) && valid_epoch_string(end) && start >= end) {
            diag_.error(node->line, node->col, "TimeGrid start must be earlier than end");
        }

        set_type(node, types_.timegrid_type());
    }

    void visit(TypeNode*) override {
        // TypeNodes do not evaluate to expression values directly
    }

    void visit(Argument* node) override {
        if (node && node->value) node->value->accept(this);
    }

    void visit(FieldInit* node) override {
        if (node && node->value) node->value->accept(this);
    }

    void visit(SweepAxis* node) override {
        if (node && node->collection) node->collection->accept(this);
    }
};

class SemanticAnnotationPass : public ASTVisitor {
private:
    std::uint32_t next_axis_ = 0;
    std::vector<SweepStmtNode*> sweep_stack_;
    std::vector<std::unordered_map<std::string, std::uint32_t>> axis_scopes_;

    static void clear_constant(ExprNode* node) {
        delete node->constant_value;
        node->constant_value = nullptr;
    }

    static void set_constant(ExprNode* node, vyoma::semantic::ConstVal value) {
        clear_constant(node);
        node->constant_value = new vyoma::semantic::ConstVal(std::move(value));
        node->flags |= ExprConstant;
    }

    static bool constant_number(const ExprNode* node, double& value) {
        if (!node || !node->constant_value) return false;
        const auto kind = node->constant_value->kind;
        if (kind != vyoma::semantic::ConstVal::Kind::Integer &&
            kind != vyoma::semantic::ConstVal::Kind::Real &&
            kind != vyoma::semantic::ConstVal::Kind::Quantity) return false;
        value = node->constant_value->value;
        return true;
    }

    std::uint32_t dependencies(const ExprNode* node) const {
        return node ? node->dependencies : 0;
    }

    void mark(ExprNode* node, bool pure, std::uint32_t deps) {
        if (!node) return;
        node->dependencies = deps;
        if (pure) node->flags |= ExprPure;
        else node->flags &= ~ExprPure;
        if (deps == 0) node->flags |= ExprParallelSafe;
        else node->flags &= ~ExprParallelSafe;
    }

public:
    void visit(ProgramNode* node) override {
        for (auto stmt : node->statements) if (stmt) stmt->accept(this);
    }

    void visit(BlockNode* node) override {
        for (auto stmt : node->statements) if (stmt) stmt->accept(this);
    }

    void visit(VarDeclNode* node) override {
        if (node->initializer) node->initializer->accept(this);
        if (node->resolved_symbol && node->initializer)
            node->resolved_symbol->axis_deps = dependencies(node->initializer);
    }

    void visit(AssignNode* node) override {
        if (node->lvalue) node->lvalue->accept(this);
        if (node->rvalue) node->rvalue->accept(this);
        if (auto id = dynamic_cast<IdentifierNode*>(node->lvalue)) {
            if (id->resolved_symbol) id->resolved_symbol->is_mutated = true;
            if (!sweep_stack_.empty() && id->resolved_symbol && id->resolved_symbol->is_global)
                sweep_stack_.back()->has_reduction = true;
            else if (!sweep_stack_.empty() && id->resolved_symbol)
                id->resolved_symbol->axis_deps = ~0u;  // reassigned local: depends on every axis
        }
        if (node->lvalue) node->lvalue->flags &= ~ExprPure;
    }

    void visit(ExprStmtNode* node) override {
        if (node->expr) node->expr->accept(this);
    }

    void visit(SweepStmtNode* node) override {
        std::unordered_map<std::string, std::uint32_t> axes;
        for (auto axis : node->iteration_axes) {
            if (axis) axes[axis->var_name] = next_axis_++;
        }
        if (node->temporal_axis) axes[node->temporal_axis->var_name] = next_axis_++;
        axis_scopes_.push_back(std::move(axes));
        sweep_stack_.push_back(node);
        for (auto axis : node->iteration_axes) if (axis) axis->collection->accept(this);
        if (node->temporal_axis && node->temporal_axis->collection) {
            node->temporal_axis->collection->accept(this);
        }
        if (node->body) node->body->accept(this);
        node->parallel_safe = !node->has_print;
        sweep_stack_.pop_back();
        if (!sweep_stack_.empty()) {
            sweep_stack_.back()->has_print |= node->has_print;
            sweep_stack_.back()->has_reduction |= node->has_reduction;
        }
        axis_scopes_.pop_back();
    }

    void visit(WhenStmtNode* node) override {
        if (node->condition) node->condition->accept(this);
        if (node->body) node->body->accept(this);
    }

    void visit(LiteralNode* node) override {
        vyoma::semantic::ConstVal value;
        if (node->literal_type == "Int") {
            value.kind = vyoma::semantic::ConstVal::Kind::Integer;
            value.value = std::stod(node->value);
        } else if (node->literal_type == "Double") {
            value.kind = vyoma::semantic::ConstVal::Kind::Real;
            value.value = std::stod(node->value);
        } else if (node->literal_type == "Bool") {
            value.kind = vyoma::semantic::ConstVal::Kind::Boolean;
            value.value = node->value == "true" ? 1.0 : 0.0;
        } else if (node->literal_type == "Distance" || node->literal_type == "Angle" ||
                   node->literal_type == "Duration") {
            value.kind = vyoma::semantic::ConstVal::Kind::Quantity;
            value.unit = node->literal_type;
            value.value = std::stod(node->value);
        } else {
            return;
        }
        set_constant(node, value);
        mark(node, true, 0);
    }

    void visit(IdentifierNode* node) override {
        std::uint32_t deps = 0;
        for (auto it = axis_scopes_.rbegin(); it != axis_scopes_.rend(); ++it) {
            auto axis = it->find(node->name);
            if (axis != it->end() && axis->second < 32) deps |= (1u << axis->second);
        }
        if (node->resolved_symbol) deps |= node->resolved_symbol->axis_deps;
        mark(node, true, deps);
        if (node->resolved_symbol && node->resolved_symbol->is_readonly) {
            node->flags |= ExprReadOnlyPath;
        }
    }

    void visit(BinaryExprNode* node) override {
        node->left->accept(this);
        node->right->accept(this);
        bool pure = (node->left->flags & ExprPure) && (node->right->flags & ExprPure);
        const auto deps = dependencies(node->left) | dependencies(node->right);
        // Int `/` and `%` stop the program on a zero divisor, so they are pure
        // only when the divisor is a known non-zero constant.
        if ((node->op == BinOp::Div || node->op == BinOp::Mod) && node->semantic_type &&
            node->semantic_type->kind == TypeKind::Int) {
            double divisor = 0.0;
            if (!constant_number(node->right, divisor) || divisor == 0.0) pure = false;
        }
        double left = 0.0, right = 0.0;
        if (constant_number(node->left, left) && constant_number(node->right, right)) {
            vyoma::semantic::ConstVal value;
            value.kind = (node->op == BinOp::Eq || node->op == BinOp::Neq ||
                          node->op == BinOp::Lt || node->op == BinOp::Le ||
                          node->op == BinOp::Gt || node->op == BinOp::Ge ||
                          node->op == BinOp::And || node->op == BinOp::Or)
                         ? vyoma::semantic::ConstVal::Kind::Boolean
                         : vyoma::semantic::ConstVal::Kind::Real;
            switch (node->op) {
            case BinOp::Add: value.value = left + right; break;
            case BinOp::Sub: value.value = left - right; break;
            case BinOp::Mul: value.value = left * right; break;
            case BinOp::Div: if (right != 0.0) value.value = left / right; else { mark(node, pure, deps); return; } break;
            case BinOp::Eq: value.value = left == right; break;
            case BinOp::Neq: value.value = left != right; break;
            case BinOp::Lt: value.value = left < right; break;
            case BinOp::Le: value.value = left <= right; break;
            case BinOp::Gt: value.value = left > right; break;
            case BinOp::Ge: value.value = left >= right; break;
            case BinOp::And: value.value = left != 0.0 && right != 0.0; break;
            case BinOp::Or: value.value = left != 0.0 || right != 0.0; break;
            case BinOp::Mod: if (right != 0.0) { value.value = std::fmod(left, right); } else { mark(node, pure, deps); return; } break;
            }
            set_constant(node, value);
        }
        mark(node, pure, deps);
    }

    void visit(UnaryExprNode* node) override {
        node->operand->accept(this);
        double operand = 0.0;
        if (constant_number(node->operand, operand)) {
            vyoma::semantic::ConstVal value;
            value.kind = node->op == UnOp::Not
                       ? vyoma::semantic::ConstVal::Kind::Boolean
                       : vyoma::semantic::ConstVal::Kind::Real;
            value.value = node->op == UnOp::Not ? (operand == 0.0) : -operand;
            set_constant(node, value);
        }
        mark(node, (node->operand->flags & ExprPure) != 0,
             dependencies(node->operand));
    }

    void visit(ArrayLiteralNode* node) override {
        bool pure = true;
        std::uint32_t deps = 0;
        for (auto elem : node->elements) {
            elem->accept(this);
            pure = pure && (elem->flags & ExprPure);
            deps |= dependencies(elem);
        }
        mark(node, pure, deps);
    }

    void visit(ArrayIndexNode* node) override {
        node->array_obj->accept(this); node->index->accept(this);
        // An index can fail the run-time bounds check, so it is pure only when
        // it is a constant inside an array literal.
        bool in_bounds = false;
        double index = 0.0;
        if (auto literal = dynamic_cast<ArrayLiteralNode*>(node->array_obj)) {
            in_bounds = constant_number(node->index, index) && index >= 0.0 &&
                        index < static_cast<double>(literal->elements.size());
        }
        mark(node, in_bounds && (node->array_obj->flags & ExprPure) && (node->index->flags & ExprPure),
             dependencies(node->array_obj) | dependencies(node->index));
    }

    void visit(AttributeAccessNode* node) override {
        node->object->accept(this);
        node->dependencies = dependencies(node->object);
        node->flags |= node->object->flags & (ExprPure | ExprReadOnlyPath);
        if (node->object->flags & ExprReadOnlyPath) node->flags |= ExprReadOnlyPath;
    }

    void visit(MethodCallNode* node) override {
        node->object->accept(this);
        std::uint32_t deps = dependencies(node->object);
        bool pure = false; // Unknown methods may have side effects.
        for (auto arg : node->args) {
            if (!arg || !arg->value) continue;
            arg->value->accept(this);
            deps |= dependencies(arg->value);
        }
        mark(node, pure, deps);
    }

    void visit(FunctionCallNode* node) override {
        if (node->function) node->function->accept(this);
        if (!sweep_stack_.empty()) {
            auto fid = dynamic_cast<IdentifierNode*>(node->function);
            if (fid && fid->name == "print") sweep_stack_.back()->has_print = true;
        }
        std::uint32_t deps = dependencies(node->function);
        // A call is impure by default. Marking arbitrary calls pure based only
        // on their arguments is unsound; add verified pure-call summaries later.
        for (auto arg : node->args) {
            if (!arg || !arg->value) continue;
            arg->value->accept(this);
            deps |= dependencies(arg->value);
        }
        mark(node, false, deps);
    }

    void visit(TypeConstructorNode* node) override {
        bool pure = true; std::uint32_t deps = 0;
        for (auto arg : node->args) if (arg && arg->value) {
            arg->value->accept(this); deps |= dependencies(arg->value);
            pure = pure && (arg->value->flags & ExprPure);
        }
        mark(node, pure, deps);
    }

    void visit(StructInitNode* node) override {
        bool pure = true; std::uint32_t deps = 0;
        for (auto field : node->fields) if (field && field->value) {
            field->value->accept(this); deps |= dependencies(field->value);
            pure = pure && (field->value->flags & ExprPure);
        }
        mark(node, pure, deps);
    }

    void visit(TimeGridNode* node) override {
        node->start_epoch->accept(this); node->end_epoch->accept(this); node->step_duration->accept(this);
        mark(node, (node->start_epoch->flags & ExprPure) &&
                   (node->end_epoch->flags & ExprPure) &&
                   (node->step_duration->flags & ExprPure),
             dependencies(node->start_epoch) | dependencies(node->end_epoch) |
             dependencies(node->step_duration));
    }

    void visit(TypeNode*) override {}
    void visit(Argument* node) override { if (node && node->value) node->value->accept(this); }
    void visit(FieldInit* node) override { if (node && node->value) node->value->accept(this); }
    void visit(SweepAxis* node) override { if (node && node->collection) node->collection->accept(this); }
};

inline void SemanticAnalyzer::run_annotation_pass(ProgramNode* node) {
    SemanticAnnotationPass pass;
    node->accept(&pass);
}

} // namespace semantic
} // namespace vyoma
