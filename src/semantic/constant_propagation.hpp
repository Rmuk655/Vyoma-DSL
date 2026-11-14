#pragma once

#include "../parser/ast.hpp"

#include <string>
#include <unordered_map>

namespace vyoma::semantic {

class ConstantPropagation {
    struct ConstantValue {
        std::string value;
        std::string type;
    };
    using ConstantMap = std::unordered_map<Symbol*, ConstantValue>;
    static ExprNode* propagate_expr(
        ExprNode* expr, const ConstantMap& constants) {
        if (!expr) return nullptr;

        if (auto* id = dynamic_cast<IdentifierNode*>(expr)) {
            auto it = constants.find(id->resolved_symbol);
            if (id->resolved_symbol && !id->resolved_symbol->is_mutated && it != constants.end()) {
                const auto& value = it->second;
                // If the identifier had already been promoted or typed differently (e.g. Int to Double),
                // use that semantic type name so the literal type matches the expression's expected type.
                std::string target_type = id->semantic_type ? id->semantic_type->to_string() : value.type;
                auto* replacement = new LiteralNode(
                    value.value, target_type, id->line, id->col);
                replacement->semantic_type = id->semantic_type;
                replacement->flags =
                    ExprPure | ExprConstant | ExprParallelSafe;
                delete id;
                return replacement;
            }
            return id;
        }

        if (auto* binary = dynamic_cast<BinaryExprNode*>(expr)) {
            binary->left = propagate_expr(binary->left, constants);
            binary->right = propagate_expr(binary->right, constants);
        } else if (auto* unary = dynamic_cast<UnaryExprNode*>(expr)) {
            unary->operand = propagate_expr(unary->operand, constants);
        } else if (auto* array = dynamic_cast<ArrayLiteralNode*>(expr)) {
            for (auto*& e : array->elements)
                e = propagate_expr(e, constants);
        } else if (auto* index = dynamic_cast<ArrayIndexNode*>(expr)) {
            index->array_obj = propagate_expr(index->array_obj, constants);
            index->index = propagate_expr(index->index, constants);
        } else if (auto* access = dynamic_cast<AttributeAccessNode*>(expr)) {
            access->object = propagate_expr(access->object, constants);
        } else if (auto* call = dynamic_cast<FunctionCallNode*>(expr)) {
            call->function = propagate_expr(call->function, constants);
            for (auto* arg : call->args)
                if (arg) arg->value = propagate_expr(arg->value, constants);
        } else if (auto* call = dynamic_cast<MethodCallNode*>(expr)) {
            call->object = propagate_expr(call->object, constants);
            for (auto* arg : call->args)
                if (arg) arg->value = propagate_expr(arg->value, constants);
        } else if (auto* ctor = dynamic_cast<TypeConstructorNode*>(expr)) {
            for (auto* arg : ctor->args)
                if (arg) arg->value = propagate_expr(arg->value, constants);
        } else if (auto* init = dynamic_cast<StructInitNode*>(expr)) {
            for (auto* field : init->fields)
                if (field) field->value = propagate_expr(field->value, constants);
        } else if (auto* grid = dynamic_cast<TimeGridNode*>(expr)) {
            grid->start_epoch = propagate_expr(grid->start_epoch, constants);
            grid->end_epoch = propagate_expr(grid->end_epoch, constants);
            grid->step_duration = propagate_expr(grid->step_duration, constants);
        }

        return expr;
    }

    
    static bool contains_call(ExprNode* expr) {
        if (!expr) return false;

        if (auto* call = dynamic_cast<FunctionCallNode*>(expr)) {
            if (contains_call(call->function)) return true;
            for (auto* arg : call->args)
                if (arg && contains_call(arg->value)) return true;
            return true;
        }

        if (auto* call = dynamic_cast<MethodCallNode*>(expr)) {
            if (contains_call(call->object)) return true;
            for (auto* arg : call->args)
                if (arg && contains_call(arg->value)) return true;
            return true;
        }

        if (auto* binary = dynamic_cast<BinaryExprNode*>(expr))
            return contains_call(binary->left) ||
                   contains_call(binary->right);

        if (auto* unary = dynamic_cast<UnaryExprNode*>(expr))
            return contains_call(unary->operand);

        if (auto* array = dynamic_cast<ArrayLiteralNode*>(expr)) {
            for (auto* e : array->elements)
                if (contains_call(e)) return true;
        }

        if (auto* index = dynamic_cast<ArrayIndexNode*>(expr))
            return contains_call(index->array_obj) ||
                   contains_call(index->index);

        if (auto* access = dynamic_cast<AttributeAccessNode*>(expr))
            return contains_call(access->object);

        if (auto* ctor = dynamic_cast<TypeConstructorNode*>(expr)) {
            for (auto* arg : ctor->args)
                if (arg && contains_call(arg->value)) return true;
        }

        if (auto* init = dynamic_cast<StructInitNode*>(expr)) {
            for (auto* field : init->fields)
                if (field && contains_call(field->value)) return true;
        }

        if (auto* grid = dynamic_cast<TimeGridNode*>(expr))
            return contains_call(grid->start_epoch) ||
                   contains_call(grid->end_epoch) ||
                   contains_call(grid->step_duration);

        return false;
    }


    static LiteralNode* numeric_initializer(ExprNode* expr) {
        auto* literal = dynamic_cast<LiteralNode*>(expr);
        if (!literal) return nullptr;

        // Preserve the complete literal representation, including its type.
        // Eligibility is controlled by the symbol's mutation analysis.
        return literal;
    }

    static void process_block(BlockNode* block, ConstantMap& constants) {
        if (!block) return;
        for (auto* stmt : block->statements)
            process_stmt(stmt, constants);
    }

    static void process_stmt(StmtNode* stmt, ConstantMap& constants) {
        if (!stmt) return;

        if (auto* block = dynamic_cast<BlockNode*>(stmt)) {
            ConstantMap nested = constants;
            process_block(block, nested);
        } else if (auto* decl = dynamic_cast<VarDeclNode*>(stmt)) {
            if (contains_call(decl->initializer))
                constants.clear();
            decl->initializer = propagate_expr(decl->initializer, constants);

            if (!decl->resolved_symbol) return;

            if (!decl->resolved_symbol->is_mutated) {
                if (auto* literal = numeric_initializer(decl->initializer)) {
                    constants[decl->resolved_symbol] = {
                        literal->value, literal->literal_type
                    };
                } else {
                    constants.erase(decl->resolved_symbol);
                }
            } else {
                constants.erase(decl->resolved_symbol);
            }
        } else if (auto* assign = dynamic_cast<AssignNode*>(stmt)) {
            if (contains_call(assign->rvalue))
                constants.clear();
            assign->rvalue = propagate_expr(assign->rvalue, constants);

            if (auto* id = dynamic_cast<IdentifierNode*>(assign->lvalue)) {
                if (id->resolved_symbol)
                    constants.erase(id->resolved_symbol);
            } else {
                constants.clear();
            }
        } else if (auto* expr_stmt = dynamic_cast<ExprStmtNode*>(stmt)) {
            if (contains_call(expr_stmt->expr))
                constants.clear();
            expr_stmt->expr = propagate_expr(expr_stmt->expr, constants);
        } else if (auto* when = dynamic_cast<WhenStmtNode*>(stmt)) {
            if (contains_call(when->condition))
                constants.clear();
            when->condition = propagate_expr(when->condition, constants);

            ConstantMap nested = constants;
            process_block(when->body, nested);
            constants.clear();
        } else if (auto* sweep = dynamic_cast<SweepStmtNode*>(stmt)) {
            bool has_call = false;
            for (auto* axis : sweep->iteration_axes) {
                if (axis && contains_call(axis->collection))
                    has_call = true;
            }
            if (sweep->temporal_axis &&
                contains_call(sweep->temporal_axis->collection))
                has_call = true;

            if (has_call)
                constants.clear();

            for (auto* axis : sweep->iteration_axes) {
                if (axis)
                    axis->collection =
                        propagate_expr(axis->collection, constants);
            }
            if (sweep->temporal_axis) {
                sweep->temporal_axis->collection =
                    propagate_expr(sweep->temporal_axis->collection, constants);
            }

            ConstantMap nested = constants;
            process_block(sweep->body, nested);
            constants.clear();
        }
    }

public:
    void run(ProgramNode* program) {
        if (!program) return;
        ConstantMap constants;
        for (auto* stmt : program->statements)
            process_stmt(stmt, constants);
    }
};

} // namespace vyoma::semantic
