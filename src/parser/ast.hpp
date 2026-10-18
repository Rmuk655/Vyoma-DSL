#pragma once

#include <string>
#include <vector>
#include <utility>

enum class BinOp { Add, Sub, Mul, Div, Mod, Eq, Neq, Lt, Le, Gt, Ge, And, Or };
enum class UnOp { Neg, Not };


class ASTNode {
public:
    virtual ~ASTNode() = default;
};

class ExprNode : public ASTNode {};
class StmtNode : public ASTNode {};

class TypeNode : public ASTNode {
public:
    std::string type_name;
    std::string template_arg;
    TypeNode(const std::string& name, const std::string& tmpl = "") 
        : type_name(name), template_arg(tmpl) {}
};

struct Argument {
    std::string name;
    ExprNode* value;
    Argument(const std::string& n, ExprNode* v) : name(n), value(v) {}
};

struct FieldInit {
    std::string name;
    ExprNode* value;
    FieldInit(const std::string& n, ExprNode* v) : name(n), value(v) {}
};

struct SweepAxis {
    std::string var_name;
    ExprNode* collection;
    SweepAxis(const std::string& v, ExprNode* c) : var_name(v), collection(c) {}
};

class LiteralNode : public ExprNode {
public:
    std::string value;
    std::string literal_type; // "Int", "Double", "String", "Distance", "Angle", "Duration", "Bool"
    LiteralNode(const std::string& val, const std::string& type) : value(val), literal_type(type) {}
};

class IdentifierNode : public ExprNode {
public:
    std::string name;
    IdentifierNode(const std::string& n) : name(n) {}
};

class BinaryExprNode : public ExprNode {
public:
    BinOp op;
    ExprNode* left;
    ExprNode* right;
    BinaryExprNode(BinOp op, ExprNode* l, ExprNode* r) : op(op), left(l), right(r) {}
};

class UnaryExprNode : public ExprNode {
public:
    UnOp op;
    ExprNode* operand;
    UnaryExprNode(UnOp op, ExprNode* expr) : op(op), operand(expr) {}
};

class ArrayLiteralNode : public ExprNode {
public:
    std::vector<ExprNode*> elements;
    ArrayLiteralNode(const std::vector<ExprNode*>& elems) : elements(elems) {}
};

class ArrayIndexNode : public ExprNode {
public:
    ExprNode* array_obj;
    ExprNode* index;
    ArrayIndexNode(ExprNode* obj, ExprNode* idx) : array_obj(obj), index(idx) {}
};

class AttributeAccessNode : public ExprNode {
public:
    ExprNode* object;
    std::string field;
    AttributeAccessNode(ExprNode* obj, const std::string& f) : object(obj), field(f) {}
};

class MethodCallNode : public ExprNode {
public:
    ExprNode* object;
    std::string method_name;
    std::vector<Argument*> args;
    MethodCallNode(ExprNode* obj, const std::string& m, const std::vector<Argument*>& a) 
        : object(obj), method_name(m), args(a) {}
};


class FunctionCallNode : public ExprNode {
public:
    ExprNode* function;
    std::vector<Argument*> args;
    FunctionCallNode(ExprNode* func, const std::vector<Argument*>& a) : function(func), args(a) {}
};


class TypeConstructorNode : public ExprNode {
public:
    TypeNode* construct_type;
    std::vector<Argument*> args;
    TypeConstructorNode(TypeNode* t, const std::vector<Argument*>& a) 
        : construct_type(t), args(a) {}
};


class StructInitNode : public ExprNode {
public:
    TypeNode* struct_type;
    std::vector<FieldInit*> fields;
    StructInitNode(TypeNode* t, const std::vector<FieldInit*>& f) : struct_type(t), fields(f) {}
};


class TimeGridNode : public ExprNode {
public:
    ExprNode* start_epoch;
    ExprNode* end_epoch;
    ExprNode* step_duration;
    TimeGridNode(ExprNode* start, ExprNode* end, ExprNode* step) 
        : start_epoch(start), end_epoch(end), step_duration(step) {}
};



class BlockNode : public StmtNode {
public:
    std::vector<StmtNode*> statements;
    BlockNode(const std::vector<StmtNode*>& stmts) : statements(stmts) {}
};

class ExprStmtNode : public StmtNode {
public:
    ExprNode* expr;
    ExprStmtNode(ExprNode* e) : expr(e) {}
};

class VarDeclNode : public StmtNode {
public:
    TypeNode* type;
    std::string var_name;
    ExprNode* initializer; // Can be nullptr if uninitialized
    VarDeclNode(TypeNode* t, const std::string& n, ExprNode* init = nullptr) 
        : type(t), var_name(n), initializer(init) {}
};

class AssignNode : public StmtNode {
public:
    ExprNode* lvalue;
    ExprNode* rvalue;
    AssignNode(ExprNode* l, ExprNode* r) : lvalue(l), rvalue(r) {}
};

// included linear 1D loop for sweep now btw 
class SweepStmtNode : public StmtNode {
public:
    std::vector<SweepAxis*> iteration_axes; 
    SweepAxis* temporal_axis;               
    BlockNode* body;
    SweepStmtNode(const std::vector<SweepAxis*>& axes, SweepAxis* t_axis, BlockNode* b) 
        : iteration_axes(axes), temporal_axis(t_axis), body(b) {}
};

class WhenStmtNode : public StmtNode {
public:
    ExprNode* condition;
    BlockNode* body;
    WhenStmtNode(ExprNode* cond, BlockNode* b) : condition(cond), body(b) {}
};


class ProgramNode : public ASTNode {
public:
    std::vector<StmtNode*> statements;
    ProgramNode(const std::vector<StmtNode*>& stmts) : statements(stmts) {}
};
