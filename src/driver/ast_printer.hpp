#pragma once

#include "../parser/ast.hpp"
#include "../parser/visitor.hpp"
#include "../semantic/types.hpp"
#include <functional>
#include <iostream>
#include <string>
#include <vector>

class ASTPrinter : public ASTVisitor {
private:
    bool typed = false;
    std::string prefix = "";
    bool is_last = false;
    bool is_root = true;

    void print_header(const std::string& label) {
        if (is_root) {
            std::cout << label << "\n";
            is_root = false;
        } else {
            std::cout << prefix << (is_last ? "`-- " : "|-- ") << label << "\n";
        }
    }

    void print_children(const std::vector<std::function<void()>>& child_printers) {
        for (size_t i = 0; i < child_printers.size(); ++i) {
            std::string saved_prefix = prefix;
            bool saved_is_last = is_last;

            if (!is_root) {
                prefix += (saved_is_last ? "    " : "|   ");
            }
            is_last = (i == child_printers.size() - 1);

            child_printers[i]();

            prefix = saved_prefix;
            is_last = saved_is_last;
        }
    }

    std::string typed_suffix(const ExprNode* node) const {
        if (typed && node->semantic_type) {
            return " : " + node->semantic_type->to_string();
        }
        return "";
    }

    static const char* assignment_name(AssignOp op) {
        switch (op) {
            case AssignOp::Set: return "=";
            case AssignOp::Add: return "+=";
            case AssignOp::Sub: return "-=";
            case AssignOp::Mul: return "*=";
            case AssignOp::Div: return "/=";
        }
        return "=";
    }

public:
    explicit ASTPrinter(bool print_types = false) : typed(print_types) {}
    void visit(ProgramNode* node) override {
        print_header("Program");
        std::vector<std::function<void()>> children;
        for (auto stmt : node->statements) {
            if (stmt) {
                children.push_back([this, stmt]() { stmt->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(FuncDefNode* node) override {
        print_header("FuncDef '" + node->name + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->return_type) {
            children.push_back([this, node]() { node->return_type->accept(this); });
        }
        for (auto param : node->params) {
            if (param) children.push_back([this, param]() { param->accept(this); });
        }
        if (node->body) children.push_back([this, node]() { node->body->accept(this); });
        print_children(children);
    }

    void visit(ParamNode* node) override {
        print_header("Param '" + node->name + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col));
        if (node->type) {
            std::vector<std::function<void()>> children;
            children.push_back([this, node]() { node->type->accept(this); });
            print_children(children);
        }
    }

    void visit(BlockNode* node) override {
        print_header("Block");
        std::vector<std::function<void()>> children;
        for (auto stmt : node->statements) {
            if (stmt) {
                children.push_back([this, stmt]() { stmt->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(TypeNode* node) override {
        print_header("Type '" + node->type_name + "' " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        for (auto param : node->type_params) {
            if (param) {
                children.push_back([this, param]() { param->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(VarDeclNode* node) override {
        print_header("VarDecl '" + node->var_name + "' " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->type) {
            children.push_back([this, node]() { node->type->accept(this); });
        }
        if (node->initializer) {
            children.push_back([this, node]() { node->initializer->accept(this); });
        }
        print_children(children);
    }

    void visit(AssignNode* node) override {
        print_header("Assign '" + std::string(assignment_name(node->op)) + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->lvalue) {
            children.push_back([this, node]() { node->lvalue->accept(this); });
        }
        if (node->rvalue) {
            children.push_back([this, node]() { node->rvalue->accept(this); });
        }
        print_children(children);
    }

    void visit(ExprStmtNode* node) override {
        print_header("ExprStmt " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->expr) {
            children.push_back([this, node]() { node->expr->accept(this); });
        }
        print_children(children);
    }

    void visit(IfStmtNode* node) override {
        print_header("If " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->condition) children.push_back([this, node]() { node->condition->accept(this); });
        if (node->then_body) children.push_back([this, node]() { node->then_body->accept(this); });
        if (node->else_body) children.push_back([this, node]() { node->else_body->accept(this); });
        print_children(children);
    }

    void visit(WhileStmtNode* node) override {
        print_header("While " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->condition) children.push_back([this, node]() { node->condition->accept(this); });
        if (node->body) children.push_back([this, node]() { node->body->accept(this); });
        print_children(children);
    }

    void visit(ForStmtNode* node) override {
        print_header("For " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->initializer) children.push_back([this, node]() { node->initializer->accept(this); });
        if (node->condition) children.push_back([this, node]() { node->condition->accept(this); });
        if (node->increment) children.push_back([this, node]() { node->increment->accept(this); });
        if (node->body) children.push_back([this, node]() { node->body->accept(this); });
        print_children(children);
    }

    void visit(ReturnStmtNode* node) override {
        print_header("Return " + std::to_string(node->line) + ":" + std::to_string(node->col));
        if (node->value) {
            std::vector<std::function<void()>> children;
            children.push_back([this, node]() { node->value->accept(this); });
            print_children(children);
        }
    }

    void visit(BreakStmtNode* node) override {
        print_header("Break " + std::to_string(node->line) + ":" + std::to_string(node->col));
    }

    void visit(ContinueStmtNode* node) override {
        print_header("Continue " + std::to_string(node->line) + ":" + std::to_string(node->col));
    }

    void visit(SweepStmtNode* node) override {
        print_header("Sweep " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;

        for (auto axis : node->iteration_axes) {
            if (axis) {
                children.push_back([this, axis]() {
                    print_header("Axis '" + axis->var_name + "'");
                    if (axis->collection) {
                        std::vector<std::function<void()>> axis_children;
                        axis_children.push_back([this, axis]() { axis->collection->accept(this); });
                        print_children(axis_children);
                    }
                });
            }
        }

        if (node->temporal_axis) {
            auto temp_axis = node->temporal_axis;
            children.push_back([this, temp_axis]() {
                print_header("TemporalAxis '" + temp_axis->var_name + "'");
                if (temp_axis->collection) {
                    std::vector<std::function<void()>> temp_children;
                    temp_children.push_back([this, temp_axis]() { temp_axis->collection->accept(this); });
                    print_children(temp_children);
                }
            });
        }

        if (node->body) {
            children.push_back([this, node]() { node->body->accept(this); });
        }

        print_children(children);
    }

    void visit(WhenStmtNode* node) override {
        print_header("When " + std::to_string(node->line) + ":" + std::to_string(node->col));
        std::vector<std::function<void()>> children;
        if (node->condition) {
            children.push_back([this, node]() { node->condition->accept(this); });
        }
        if (node->body) {
            children.push_back([this, node]() { node->body->accept(this); });
        }
        print_children(children);
    }

    void visit(LiteralNode* node) override {
        print_header("Literal '" + node->value + "' <" + node->literal_type + "> " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
    }

    void visit(IdentifierNode* node) override {
        print_header("Ident '" + node->name + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
    }

    void visit(BinaryExprNode* node) override {
        print_header("BinaryExpr " + std::to_string(static_cast<int>(node->op)) + " " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->left) {
            children.push_back([this, node]() { node->left->accept(this); });
        }
        if (node->right) {
            children.push_back([this, node]() { node->right->accept(this); });
        }
        print_children(children);
    }

    void visit(UnaryExprNode* node) override {
        print_header("UnaryExpr " + std::to_string(static_cast<int>(node->op)) + " " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->operand) {
            children.push_back([this, node]() { node->operand->accept(this); });
        }
        print_children(children);
    }

    void visit(ArrayLiteralNode* node) override {
        print_header("ArrayLiteral " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        for (auto elem : node->elements) {
            if (elem) {
                children.push_back([this, elem]() { elem->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(ArrayIndexNode* node) override {
        print_header("ArrayIndex " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->array_obj) {
            children.push_back([this, node]() { node->array_obj->accept(this); });
        }
        if (node->index) {
            children.push_back([this, node]() { node->index->accept(this); });
        }
        print_children(children);
    }

    void visit(AttributeAccessNode* node) override {
        print_header("AttributeAccess '" + node->field + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->object) {
            children.push_back([this, node]() { node->object->accept(this); });
        }
        print_children(children);
    }

    void visit(MethodCallNode* node) override {
        print_header("MethodCall '" + node->method_name + "' " +
                     std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->object) {
            children.push_back([this, node]() { node->object->accept(this); });
        }
        for (auto arg : node->args) {
            if (arg && arg->value) {
                auto val = arg->value;
                children.push_back([this, val]() { val->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(FunctionCallNode* node) override {
        print_header("FunctionCall " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->function) {
            children.push_back([this, node]() { node->function->accept(this); });
        }
        for (auto arg : node->args) {
            if (arg && arg->value) {
                auto val = arg->value;
                children.push_back([this, val]() { val->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(TypeConstructorNode* node) override {
        print_header("TypeConstructor " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->construct_type) {
            children.push_back([this, node]() { node->construct_type->accept(this); });
        }
        for (auto arg : node->args) {
            if (arg && arg->value) {
                auto val = arg->value;
                children.push_back([this, val]() { val->accept(this); });
            }
        }
        print_children(children);
    }

    void visit(StructInitNode* node) override {
        print_header("StructInit " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;

        if (node->struct_type) {
            children.push_back([this, node]() { node->struct_type->accept(this); });
        }

        for (auto f : node->fields) {
            if (f && f->value) {
                children.push_back([this, f]() {
                    print_header("Field '" + f->name + "'");
                    std::vector<std::function<void()>> field_children;
                    field_children.push_back([this, f]() { f->value->accept(this); });
                    print_children(field_children);
                });
            }
        }

        print_children(children);
    }

    void visit(TimeGridNode* node) override {
        print_header("TimeGrid " + std::to_string(node->line) + ":" + std::to_string(node->col) +
                     typed_suffix(node));
        std::vector<std::function<void()>> children;
        if (node->start_epoch) {
            children.push_back([this, node]() { node->start_epoch->accept(this); });
        }
        if (node->end_epoch) {
            children.push_back([this, node]() { node->end_epoch->accept(this); });
        }
        if (node->step_duration) {
            children.push_back([this, node]() { node->step_duration->accept(this); });
        }
        print_children(children);
    }

    void visit(Argument* node) override {
        print_header("Arg" + (node->name.empty() ? "" : " '" + node->name + "'"));
        if (node->value) {
            std::vector<std::function<void()>> children;
            children.push_back([this, node]() { node->value->accept(this); });
            print_children(children);
        }
    }

    void visit(FieldInit* node) override {
        print_header("Field '" + node->name + "'");
        if (node->value) {
            std::vector<std::function<void()>> children;
            children.push_back([this, node]() { node->value->accept(this); });
            print_children(children);
        }
    }

    void visit(SweepAxis* node) override {
        print_header("Axis '" + node->var_name + "'");
        if (node->collection) {
            std::vector<std::function<void()>> children;
            children.push_back([this, node]() { node->collection->accept(this); });
            print_children(children);
        }
    }
};