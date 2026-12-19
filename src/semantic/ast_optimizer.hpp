#pragma once

#include "../parser/ast.hpp"
#include "types.hpp"

#include <cmath>
#include <string>
#include <iomanip>
#include <sstream>
#include <limits>
#include <unordered_map>
#include <vector>

namespace vyoma::semantic {

class ASTOptimizer {
public:
    struct FoldError {
        int line;
        int col;
        std::string message;
    };

    // Constant Int expressions whose value does not fit in 64 bits.
    static std::vector<FoldError>& fold_errors() {
        static std::vector<FoldError> errors;
        return errors;
    }

private:
    static ExprNode* int_overflow(const ExprNode* expr) {
        fold_errors().push_back(
            {expr->line, expr->col, "Int overflow in constant expression"});
        return nullptr;
    }

    static bool numeric_literal(const ExprNode* expr, double& value) {
        const auto* literal = dynamic_cast<const LiteralNode*>(expr);
        if (!literal) return false;

        if (literal->literal_type != "Int" &&
            literal->literal_type != "Double") {
            return false;
        }

        try {
            value = std::stod(literal->value);
            return std::isfinite(value);
        } catch (...) {
            return false;
        }
    }

    static bool bool_literal(const ExprNode* expr, bool& value) {
        const auto* literal = dynamic_cast<const LiteralNode*>(expr);
        if (!literal || literal->literal_type != "Bool") return false;
        if (literal->value == "true" || literal->value == "1") {
            value = true;
            return true;
        }
        if (literal->value == "false" || literal->value == "0") {
            value = false;
            return true;
        }
        return false;
    }

    static ExprNode* make_bool(bool value, int line, int col) {
        auto* result = new LiteralNode(
            value ? "true" : "false", "Bool", line, col);
        result->flags = ExprPure | ExprConstant | ExprParallelSafe;
        return result;
    }

    static bool is_zero(const ExprNode* expr) {
        double value = 0.0;
        return numeric_literal(expr, value) && value == 0.0;
    }

    static bool is_one(const ExprNode* expr) {
        double value = 0.0;
        return numeric_literal(expr, value) && value == 1.0;
    }

    
    static ExprNode* fold_binary(BinaryExprNode* binary) {
        auto* lhs = dynamic_cast<LiteralNode*>(binary->left);
        auto* rhs = dynamic_cast<LiteralNode*>(binary->right);

        if (!lhs || !rhs)
            return nullptr;

        if (lhs->literal_type == "Bool" &&
            rhs->literal_type == "Bool") {
            bool a = false, b = false;
            if (!bool_literal(lhs, a) || !bool_literal(rhs, b))
                return nullptr;

            bool result;
            switch (binary->op) {
            case BinOp::And: result = a && b; break;
            case BinOp::Or:  result = a || b; break;
            case BinOp::Eq:  result = a == b; break;
            case BinOp::Neq: result = a != b; break;
            default: return nullptr;
            }

            auto* folded = make_bool(result, binary->line, binary->col);
            delete binary;
            return folded;
        }

        if ((lhs->literal_type != "Int" &&
             lhs->literal_type != "Double") ||
            (rhs->literal_type != "Int" &&
             rhs->literal_type != "Double"))
            return nullptr;

        // Preserve integer arithmetic when both operands are integers.
        const bool integer_arithmetic =
            binary->op == BinOp::Add || binary->op == BinOp::Sub ||
            binary->op == BinOp::Mul || binary->op == BinOp::Div ||
            binary->op == BinOp::Mod;

        if (lhs->literal_type == "Int" &&
            rhs->literal_type == "Int" && integer_arithmetic) {
            try {
                long long a = std::stoll(lhs->value);
                long long b = std::stoll(rhs->value);
                long long result = 0;

                switch (binary->op) {
                case BinOp::Add:
                    if (__builtin_add_overflow(a, b, &result))
                        return int_overflow(binary);
                    break;
                case BinOp::Sub:
                    if (__builtin_sub_overflow(a, b, &result))
                        return int_overflow(binary);
                    break;
                case BinOp::Mul:
                    if (__builtin_mul_overflow(a, b, &result))
                        return int_overflow(binary);
                    break;
                case BinOp::Div:
                    if (a == std::numeric_limits<long long>::min() && b == -1)
                        return int_overflow(binary);
                    if (b == 0)
                        return nullptr;
                    result = a / b;
                    break;

                case BinOp::Mod:
                    if (b == 0 ||
                        (a == std::numeric_limits<long long>::min() && b == -1))
                        return nullptr;
                    result = a % b;
                    break;
                default:
                    return nullptr;
                }

                auto* folded = new LiteralNode(
                    std::to_string(result), "Int",
                    binary->line, binary->col);

                folded->flags = ExprPure | ExprConstant |
                                ExprParallelSafe;

                delete binary;
                return folded;
            } catch (...) {
                return nullptr;
            }
        }

        // Compare Int constants as integers, not as doubles, so large values stay exact
        const bool comparison_op =
            binary->op == BinOp::Eq || binary->op == BinOp::Neq ||
            binary->op == BinOp::Lt || binary->op == BinOp::Le ||
            binary->op == BinOp::Gt || binary->op == BinOp::Ge;

        if (lhs->literal_type == "Int" && rhs->literal_type == "Int" && comparison_op) {
            try {
                long long a = std::stoll(lhs->value);
                long long b = std::stoll(rhs->value);
                bool result = false;

                switch (binary->op) {
                case BinOp::Eq:  result = a == b; break;
                case BinOp::Neq: result = a != b; break;
                case BinOp::Lt:  result = a < b; break;
                case BinOp::Le:  result = a <= b; break;
                case BinOp::Gt:  result = a > b; break;
                case BinOp::Ge:  result = a >= b; break;
                default: return nullptr;
                }

                auto* folded = make_bool(result, binary->line, binary->col);
                delete binary;
                return folded;
            } catch (...) {
                return nullptr;
            }
        }

        double a, b;
        if (!numeric_literal(lhs, a) ||
            !numeric_literal(rhs, b)) {
            return nullptr;
        }

        double result;

        switch (binary->op) {
        case BinOp::Add:
            result = a + b;
            break;
        case BinOp::Sub:
            result = a - b;
            break;
        case BinOp::Mul:
            result = a * b;
            break;
        case BinOp::Div:
            if (b == 0.0) return nullptr;
            result = a / b;
            break;
        case BinOp::Eq:  result = a == b; break;
        case BinOp::Neq: result = a != b; break;
        case BinOp::Lt:  result = a < b; break;
        case BinOp::Le:  result = a <= b; break;
        case BinOp::Gt:  result = a > b; break;
        case BinOp::Ge:  result = a >= b; break;
        case BinOp::And: result = a != 0.0 && b != 0.0; break;
        case BinOp::Or:  result = a != 0.0 || b != 0.0; break;
        default: return nullptr;
        }

        const bool comparison =
            binary->op == BinOp::Eq || binary->op == BinOp::Neq ||
            binary->op == BinOp::Lt || binary->op == BinOp::Le ||
            binary->op == BinOp::Gt || binary->op == BinOp::Ge ||
            binary->op == BinOp::And || binary->op == BinOp::Or;

        if (comparison) {
            auto* folded = make_bool(result != 0.0,
                                     binary->line, binary->col);
            delete binary;
            return folded;
        }

        if (!std::isfinite(result))
            return nullptr;

        std::ostringstream out;
        out << std::setprecision(
            std::numeric_limits<double>::max_digits10)
            << result;

        auto* folded = new LiteralNode(
            out.str(), "Double", binary->line, binary->col);

        folded->flags = ExprPure | ExprConstant |
                        ExprParallelSafe;

        delete binary;
        return folded;
    }

    // Transfer a child out of its owning parent before deleting the parent.
    // This prevents the parent's destructor from deleting the promoted child.
    static ExprNode* promote_left(BinaryExprNode* parent) {
        ExprNode* result = parent->left;
        parent->left = nullptr;
        delete parent;
        return result;
    }

    static ExprNode* promote_right(BinaryExprNode* parent) {
        ExprNode* result = parent->right;
        parent->right = nullptr;
        delete parent;
        return result;
    }

    static ExprNode* promote_operand(UnaryExprNode* parent) {
        ExprNode* result = parent->operand;
        parent->operand = nullptr;
        delete parent;
        return result;
    }

    // O1j support: size of every never-mutated array initialised from a literal.
    using ArraySizes = std::unordered_map<const vyoma::semantic::Symbol*, std::size_t>;
    static ArraySizes& known_array_sizes() {
        static ArraySizes sizes;
        return sizes;
    }

    static void collect_array_sizes(const std::vector<StmtNode*>& statements) {
        for (auto* stmt : statements) {
            if (auto* d = dynamic_cast<VarDeclNode*>(stmt)) {
                auto* lit = dynamic_cast<ArrayLiteralNode*>(d->initializer);
                if (lit && d->resolved_symbol && !d->resolved_symbol->is_mutated)
                    known_array_sizes()[d->resolved_symbol] = lit->elements.size();
            } else if (auto* b = dynamic_cast<BlockNode*>(stmt)) {
                collect_array_sizes(b->statements);
            } else if (auto* w = dynamic_cast<WhenStmtNode*>(stmt)) {
                if (w->body) collect_array_sizes(w->body->statements);
            } else if (auto* sw = dynamic_cast<SweepStmtNode*>(stmt)) {
                if (sw->body) collect_array_sizes(sw->body->statements);
            }
        }
    }

    static ExprNode* simplify(ExprNode* expr) {
        if (!expr) return nullptr;

        if (auto* binary = dynamic_cast<BinaryExprNode*>(expr)) {
            binary->left = simplify(binary->left);
            binary->right = simplify(binary->right);

            // Do not discard expressions that may have side effects.
            if (!(binary->flags & ExprPure) ||
                !binary->left || !binary->right) {
                return binary;
            }

            if (ExprNode* folded = fold_binary(binary))
                return folded;

            // An identity may drop an operand only if the kept operand already has
            // the node's type: `a + 0.0` with Int `a` is a Double, and dropping
            // `+ 0.0` would make it an Int (and `(a + 0.0) / 2` an Int division).
            auto keeps_type = [binary](const ExprNode* kept) {
                const auto* want = binary->semantic_type;
                const auto* have = kept->semantic_type;
                if (!want || !have) return true;
                return want->kind == have->kind;
            };

            switch (binary->op) {
            case BinOp::Add:
                if (is_zero(binary->right) && keeps_type(binary->left))
                    return promote_left(binary);
                if (is_zero(binary->left) && keeps_type(binary->right))
                    return promote_right(binary);
                break;

            case BinOp::Sub:
                if (is_zero(binary->right) && keeps_type(binary->left))
                    return promote_left(binary);
                break;

            case BinOp::Mul:
                if (is_one(binary->right) && keeps_type(binary->left))
                    return promote_left(binary);
                if (is_one(binary->left) && keeps_type(binary->right))
                    return promote_right(binary);
                break;

            case BinOp::Div:
                if (is_one(binary->right) && keeps_type(binary->left))
                    return promote_left(binary);
                break;

            default:
                break;
            }

            return binary;
        }

        if (auto* unary = dynamic_cast<UnaryExprNode*>(expr)) {
            unary->operand = simplify(unary->operand);

            if (unary->op == UnOp::Not &&
                (unary->flags & ExprPure)) {
                bool value = false;
                if (bool_literal(unary->operand, value)) {
                    auto* folded = make_bool(
                        !value, unary->line, unary->col);
                    delete unary;
                    return folded;
                }

                auto* inner =
                    dynamic_cast<UnaryExprNode*>(unary->operand);
                if (inner && inner->op == UnOp::Not &&
                    (inner->flags & ExprPure) && inner->operand) {
                    ExprNode* result = inner->operand;
                    inner->operand = nullptr;
                    delete inner;
                    unary->operand = nullptr;
                    delete unary;
                    return result;
                }
            }

            if (unary->op == UnOp::Neg &&
                (unary->flags & ExprPure)) {
                auto* literal =
                    dynamic_cast<LiteralNode*>(unary->operand);

                if (literal &&
                    (literal->literal_type == "Int" ||
                     literal->literal_type == "Double")) {
                    try {
                        if (literal->literal_type == "Int") {
                            long long value =
                                std::stoll(literal->value);

                            if (value !=
                                std::numeric_limits<long long>::min()) {
                                auto* folded = new LiteralNode(
                                    std::to_string(-value), "Int",
                                    unary->line, unary->col);

                                folded->flags =
                                    ExprPure | ExprConstant |
                                    ExprParallelSafe;

                                delete unary;
                                return folded;
                            }
                        } else {
                            double value =
                                std::stod(literal->value);

                            if (std::isfinite(value) &&
                                std::isfinite(-value)) {
                                std::ostringstream out;
                                out << std::setprecision(
                                    std::numeric_limits<double>::max_digits10)
                                    << -value;

                                auto* folded = new LiteralNode(
                                    out.str(), "Double",
                                    unary->line, unary->col);

                                folded->flags =
                                    ExprPure | ExprConstant |
                                    ExprParallelSafe;

                                delete unary;
                                return folded;
                            }
                        }
                    } catch (...) {
                        // Leave the original expression unchanged.
                    }
                }
            }

            if (unary->op == UnOp::Neg) {
                auto* inner =
                    dynamic_cast<UnaryExprNode*>(unary->operand);

                if (inner && inner->op == UnOp::Neg &&
                    (unary->flags & ExprPure) &&
                    (inner->flags & ExprPure)) {
                    ExprNode* result = inner->operand;
                    inner->operand = nullptr;
                    delete inner;
                    unary->operand = nullptr;
                    delete unary;
                    return result;
                }
            }

            return unary;
        }

        if (auto* array = dynamic_cast<ArrayLiteralNode*>(expr)) {
            for (auto*& element : array->elements)
                element = simplify(element);
            return array;
        }

        if (auto* index = dynamic_cast<ArrayIndexNode*>(expr)) {
            index->array_obj = simplify(index->array_obj);
            index->index = simplify(index->index);

            // Static bounds-check elimination: only mark accesses into a
            // literal array when the index is a known in-range integer.
            auto* array = dynamic_cast<ArrayLiteralNode*>(index->array_obj);
            auto* subscript = dynamic_cast<LiteralNode*>(index->index);
            if (array && subscript && subscript->literal_type == "Int" &&
                (index->flags & ExprPure) &&
                (array->flags & ExprPure) &&
                (index->index->flags & ExprPure)) {
                try {
                    long long i = std::stoll(subscript->value);
                    if (i >= 0 &&
                        static_cast<unsigned long long>(i) < array->elements.size()) {
                        index->no_bounds_check = true;
                        ExprNode* result = array->elements[static_cast<std::size_t>(i)];
                        if (result && (result->flags & ExprPure)) {
                            array->elements[static_cast<std::size_t>(i)] = nullptr;
                            index->array_obj = nullptr;
                            index->index = nullptr;
                            delete index;
                            delete array;
                            delete subscript;
                            return result;
                        }
                    } else {
                        index->no_bounds_check = false;
                    }
                } catch (...) {
                    index->no_bounds_check = false;
                }
            } else {
                index->no_bounds_check = false;
                // Constant in-range index into a named, never-mutated array.
                auto* named = dynamic_cast<IdentifierNode*>(index->array_obj);
                if (named && named->resolved_symbol && subscript &&
                    subscript->literal_type == "Int") {
                    auto it = known_array_sizes().find(named->resolved_symbol);
                    if (it != known_array_sizes().end()) {
                        try {
                            long long i = std::stoll(subscript->value);
                            if (i >= 0 && static_cast<unsigned long long>(i) < it->second)
                                index->no_bounds_check = true;
                        } catch (...) {
                        }
                    }
                }
            }
            return index;
        }

        if (auto* access = dynamic_cast<AttributeAccessNode*>(expr)) {
            access->object = simplify(access->object);
            return access;
        }

        if (auto* call = dynamic_cast<FunctionCallNode*>(expr)) {
            call->function = simplify(call->function);
            for (auto* arg : call->args)
                if (arg) arg->value = simplify(arg->value);

            auto* callee = dynamic_cast<IdentifierNode*>(call->function);
            if (callee && callee->name == "Keplerian") {
                call->orbit_eccentricity_class = -1;

                // Resolve eccentricity by parameter name, not argument position.
                static const char* positional_names[] = {
                    "a", "e", "i", "raan", "argp", "nu"
                };
                bool used[6] = {};
                std::size_t next_positional = 0;
                const ExprNode* eccentricity = nullptr;

                for (const auto* arg : call->args) {
                    if (!arg) continue;

                    if (!arg->name.empty()) {
                        for (std::size_t j = 0; j < 6; ++j) {
                            if (arg->name == positional_names[j]) {
                                used[j] = true;
                                if (j == 1)
                                    eccentricity = arg->value;
                                break;
                            }
                        }
                    } else {
                        while (next_positional < 6 &&
                               used[next_positional])
                            ++next_positional;

                        if (next_positional < 6) {
                            const std::size_t j = next_positional++;
                            used[j] = true;
                            if (j == 1)
                                eccentricity = arg->value;
                        }
                    }
                }

                double e = 0.0;
                if (eccentricity && numeric_literal(eccentricity, e) &&
                    e >= 0.0 && e < 1.0) {
                    call->orbit_eccentricity_class =
                        e == 0.0 ? 0 : (e < 0.1 ? 1 : (e < 0.5 ? 2 : 3));
                }
            }
            return call;
        }

        if (auto* call = dynamic_cast<MethodCallNode*>(expr)) {
            call->object = simplify(call->object);
            for (auto* arg : call->args)
                if (arg) arg->value = simplify(arg->value);
            return call;
        }

        if (auto* ctor = dynamic_cast<TypeConstructorNode*>(expr)) {
            for (auto* arg : ctor->args)
                if (arg) arg->value = simplify(arg->value);
            return ctor;
        }

        if (auto* init = dynamic_cast<StructInitNode*>(expr)) {
            for (auto* field : init->fields)
                if (field) field->value = simplify(field->value);
            return init;
        }

        if (auto* grid = dynamic_cast<TimeGridNode*>(expr)) {
            grid->start_epoch = simplify(grid->start_epoch);
            grid->end_epoch = simplify(grid->end_epoch);
            grid->step_duration = simplify(grid->step_duration);
            return grid;
        }

        return expr;
    }

    static void optimize_statement(StmtNode* stmt) {
        if (!stmt) return;

        if (auto* block = dynamic_cast<BlockNode*>(stmt)) {
            optimize_statements(block->statements);
        } else if (auto* decl = dynamic_cast<VarDeclNode*>(stmt)) {
            decl->initializer = simplify(decl->initializer);
        } else if (auto* assign = dynamic_cast<AssignNode*>(stmt)) {
            assign->lvalue = simplify(assign->lvalue);
            assign->rvalue = simplify(assign->rvalue);
        } else if (auto* expr_stmt = dynamic_cast<ExprStmtNode*>(stmt)) {
            expr_stmt->expr = simplify(expr_stmt->expr);
        } else if (auto* sweep = dynamic_cast<SweepStmtNode*>(stmt)) {
            for (auto* axis : sweep->iteration_axes)
                if (axis) axis->collection = simplify(axis->collection);
            if (sweep->temporal_axis)
                sweep->temporal_axis->collection =
                    simplify(sweep->temporal_axis->collection);
            optimize_statement(sweep->body);
        } else if (auto* when = dynamic_cast<WhenStmtNode*>(stmt)) {
            when->condition = simplify(when->condition);
            optimize_statement(when->body);
        }
    }



    // Count references by resolved Symbol identity, not spelling. This
    // prevents shadowed identifiers from being confused with one another.
    static std::size_t count_symbol_expr(const ExprNode* e,
                                        const vyoma::semantic::Symbol* symbol) {
        if (!e || !symbol) return 0;
        if (auto* id = dynamic_cast<const IdentifierNode*>(e))
            return id->resolved_symbol == symbol ? 1u : 0u;

        std::size_t n = 0;
        if (auto* b = dynamic_cast<const BinaryExprNode*>(e))
            return count_symbol_expr(b->left, symbol) +
                   count_symbol_expr(b->right, symbol);
        if (auto* u = dynamic_cast<const UnaryExprNode*>(e))
            return count_symbol_expr(u->operand, symbol);
        if (auto* a = dynamic_cast<const ArrayLiteralNode*>(e)) {
            for (auto* x : a->elements) n += count_symbol_expr(x, symbol);
        } else if (auto* x = dynamic_cast<const ArrayIndexNode*>(e)) {
            n += count_symbol_expr(x->array_obj, symbol);
            n += count_symbol_expr(x->index, symbol);
        } else if (auto* x = dynamic_cast<const AttributeAccessNode*>(e)) {
            n += count_symbol_expr(x->object, symbol);
        } else if (auto* x = dynamic_cast<const MethodCallNode*>(e)) {
            n += count_symbol_expr(x->object, symbol);
            for (auto* a : x->args)
                if (a) n += count_symbol_expr(a->value, symbol);
        } else if (auto* x = dynamic_cast<const FunctionCallNode*>(e)) {
            n += count_symbol_expr(x->function, symbol);
            for (auto* a : x->args)
                if (a) n += count_symbol_expr(a->value, symbol);
        } else if (auto* x = dynamic_cast<const TypeConstructorNode*>(e)) {
            for (auto* a : x->args)
                if (a) n += count_symbol_expr(a->value, symbol);
        } else if (auto* x = dynamic_cast<const StructInitNode*>(e)) {
            for (auto* f : x->fields)
                if (f) n += count_symbol_expr(f->value, symbol);
        } else if (auto* x = dynamic_cast<const TimeGridNode*>(e)) {
            n += count_symbol_expr(x->start_epoch, symbol);
            n += count_symbol_expr(x->end_epoch, symbol);
            n += count_symbol_expr(x->step_duration, symbol);
        }
        return n;
    }

    static std::size_t count_symbol_stmt(const StmtNode* s,
                                         const vyoma::semantic::Symbol* symbol) {
        if (!s || !symbol) return 0;
        std::size_t n = 0;
        if (auto* b = dynamic_cast<const BlockNode*>(s)) {
            for (auto* x : b->statements) n += count_symbol_stmt(x, symbol);
        } else if (auto* d = dynamic_cast<const VarDeclNode*>(s)) {
            n += count_symbol_expr(d->initializer, symbol);
        } else if (auto* a = dynamic_cast<const AssignNode*>(s)) {
            n += count_symbol_expr(a->lvalue, symbol);
            n += count_symbol_expr(a->rvalue, symbol);
        } else if (auto* e = dynamic_cast<const ExprStmtNode*>(s)) {
            n += count_symbol_expr(e->expr, symbol);
        } else if (auto* w = dynamic_cast<const WhenStmtNode*>(s)) {
            n += count_symbol_expr(w->condition, symbol);
            n += count_symbol_stmt(w->body, symbol);
        } else if (auto* sw = dynamic_cast<const SweepStmtNode*>(s)) {
            for (auto* a : sw->iteration_axes)
                if (a) n += count_symbol_expr(a->collection, symbol);
            if (sw->temporal_axis)
                n += count_symbol_expr(sw->temporal_axis->collection, symbol);
            n += count_symbol_stmt(sw->body, symbol);
        }
        return n;
    }

    static std::size_t count_symbol_program(
        const std::vector<StmtNode*>& statements,
        const vyoma::semantic::Symbol* symbol) {
        std::size_t n = 0;
        for (auto* s : statements) n += count_symbol_stmt(s, symbol);
        return n;
    }

    // Only literal initializers are removable here. Compound expressions and
    // calls are deliberately retained until purity is proven by analysis.
    static bool eliminate_dead_literal_declarations(
        std::vector<StmtNode*>& statements,
        const std::vector<StmtNode*>& whole_program) {
        bool changed = false;
        for (std::size_t i = 0; i < statements.size();) {
            auto* stmt = statements[i];

            if (auto* b = dynamic_cast<BlockNode*>(stmt)) {
                changed |= eliminate_dead_literal_declarations(
                    b->statements, whole_program);
            } else if (auto* w = dynamic_cast<WhenStmtNode*>(stmt)) {
                if (w->body)
                    changed |= eliminate_dead_literal_declarations(
                        w->body->statements, whole_program);
            } else if (auto* sw = dynamic_cast<SweepStmtNode*>(stmt)) {
                if (sw->body)
                    changed |= eliminate_dead_literal_declarations(
                        sw->body->statements, whole_program);
            }

            auto* d = dynamic_cast<VarDeclNode*>(stmt);
            if (d && d->resolved_symbol && d->initializer &&
                (dynamic_cast<LiteralNode*>(d->initializer) ||
                 ((d->initializer->flags & ExprPure) &&
                  (dynamic_cast<BinaryExprNode*>(d->initializer) ||
                   dynamic_cast<UnaryExprNode*>(d->initializer)))) &&
                count_symbol_program(whole_program, d->resolved_symbol) == 0) {
                delete d;
                statements.erase(statements.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                continue;
            }
            ++i;
        }
        return changed;
    }

    static void optimize_statements(std::vector<StmtNode*>& statements) {
        for (std::size_t i = 0; i < statements.size();) {
            StmtNode* stmt = statements[i];

            // Remove a literal assignment immediately overwritten by a
            // second assignment to the same resolved variable, provided
            // the second RHS does not read that variable.
            if (i + 1 < statements.size()) {
                auto* first = dynamic_cast<AssignNode*>(stmt);
                auto* second = dynamic_cast<AssignNode*>(statements[i + 1]);
                auto* lhs1 = first ? dynamic_cast<IdentifierNode*>(first->lvalue) : nullptr;
                auto* lhs2 = second ? dynamic_cast<IdentifierNode*>(second->lvalue) : nullptr;
                if (first && second && lhs1 && lhs2 &&
                    first->op == AssignOp::Set &&
                    second->op == AssignOp::Set &&
                    lhs1->resolved_symbol &&
                    lhs1->resolved_symbol == lhs2->resolved_symbol &&
                    first->rvalue && second->rvalue &&
                    (first->rvalue->flags & ExprPure) &&
                    (second->rvalue->flags & ExprPure) &&
                    count_symbol_expr(second->rvalue, lhs1->resolved_symbol) == 0) {
                    delete first;
                    statements.erase(statements.begin() + static_cast<std::ptrdiff_t>(i));
                    continue;
                }
            }

            if (auto* when = dynamic_cast<WhenStmtNode*>(stmt)) {
                when->condition = simplify(when->condition);
                if (when->body)
                    optimize_statements(when->body->statements);

                bool condition = false;
                if (bool_literal(when->condition, condition)) {
                    if (!condition) {
                        delete when;
                        statements.erase(
                            statements.begin() + static_cast<std::ptrdiff_t>(i));
                        continue;
                    }

                    std::vector<StmtNode*> promoted;
                    if (when->body)
                        promoted.swap(when->body->statements);

                    delete when->condition;
                    when->condition = nullptr;
                    delete when;
                    statements.erase(
                        statements.begin() + static_cast<std::ptrdiff_t>(i));
                    statements.insert(
                        statements.begin() + static_cast<std::ptrdiff_t>(i),
                        promoted.begin(), promoted.end());
                    i += promoted.size();
                    continue;
                }

                ++i;
                continue;
            }

            optimize_statement(stmt);
            ++i;
        }
    }

public:
    void run(ProgramNode* program) {
        if (!program) return;
        known_array_sizes().clear();
        collect_array_sizes(program->statements);
        optimize_statements(program->statements);

        // Preserve top-level declarations and iterate nested DCE to convergence.
        bool changed = true;
        while (changed) {
            changed = false;
            for (auto* stmt : program->statements) {
                if (auto* block = dynamic_cast<BlockNode*>(stmt)) {
                    changed |= eliminate_dead_literal_declarations(
                        block->statements, program->statements);
                } else if (auto* when = dynamic_cast<WhenStmtNode*>(stmt)) {
                    if (when->body)
                        changed |= eliminate_dead_literal_declarations(
                            when->body->statements, program->statements);
                } else if (auto* sweep = dynamic_cast<SweepStmtNode*>(stmt)) {
                    if (sweep->body)
                        changed |= eliminate_dead_literal_declarations(
                            sweep->body->statements, program->statements);
                }
            }
        }
    }
};

} // namespace vyoma::semantic
