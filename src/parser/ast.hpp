#pragma once

#include <string>
#include <vector>
#include <utility>
#include <cstdint>
#include "visitor.hpp"

namespace vyoma {
namespace semantic {
struct Type;
struct Symbol;
struct ConstVal;
}
}

enum class BinOp { Add, Sub, Mul, Div, Mod, Eq, Neq, Lt, Le, Gt, Ge, And, Or };
enum class UnOp { Neg, Not };
enum class AssignOp { Set, Add, Sub, Mul, Div };


class ASTNode {
public:
    int line = 0;
    int col = 0;

    ASTNode(int l = 0, int c = 0) : line(l), col(c) {}
    virtual ~ASTNode() = default;

    virtual void accept(ASTVisitor* visitor) = 0;
};

class TypeNode : public ASTNode {
public:
    std::string type_name;
    std::vector<TypeNode*> type_params;
    TypeNode(const std::string& name, int l = 0, int c = 0)
        : ASTNode(l, c), type_name(name) {}

    TypeNode(const std::string& name, const std::vector<TypeNode*>& params, int l = 0, int c = 0)
        : ASTNode(l, c), type_name(name), type_params(params) {}
    ~TypeNode() override {
        for (auto p : type_params) delete p;
    }
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class ExprNode : public ASTNode {
public:
    TypeNode* inferred_type = nullptr;
    const vyoma::semantic::Type* semantic_type = nullptr;
    vyoma::semantic::Symbol* resolved_symbol = nullptr;
    vyoma::semantic::ConstVal* constant_value = nullptr;
    std::uint32_t flags = 0;
    std::uint32_t dependencies = 0;
    ExprNode(int l = 0, int c = 0) : ASTNode(l, c) {}
    ~ExprNode() override { delete inferred_type; }
};

class StmtNode : public ASTNode {
public:
    StmtNode(int l = 0, int c = 0) : ASTNode(l, c) {}
};

class BlockNode;
class AssignNode;

class ParamNode : public ASTNode {
public:
    TypeNode* type = nullptr;
    std::string name;

    ParamNode(TypeNode* t, const std::string& n, int l = 0, int c = 0)
        : ASTNode(l, c), type(t), name(n) {}
    ~ParamNode() override { delete type; }
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class FuncDefNode : public StmtNode {
public:
    TypeNode* return_type = nullptr;
    std::string name;
    std::vector<ParamNode*> params;
    BlockNode* body = nullptr;

    FuncDefNode(TypeNode* ret, const std::string& n, const std::vector<ParamNode*>& p,
                BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), return_type(ret), name(n), params(p), body(b) {}
    ~FuncDefNode() override;
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class IfStmtNode : public StmtNode {
public:
    ExprNode* condition = nullptr;
    BlockNode* then_body = nullptr;
    StmtNode* else_body = nullptr;

    IfStmtNode(ExprNode* cond, BlockNode* then_block, StmtNode* else_block = nullptr,
               int l = 0, int c = 0)
        : StmtNode(l, c), condition(cond), then_body(then_block), else_body(else_block) {}
    ~IfStmtNode() override;
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class WhileStmtNode : public StmtNode {
public:
    ExprNode* condition = nullptr;
    BlockNode* body = nullptr;

    WhileStmtNode(ExprNode* cond, BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), condition(cond), body(b) {}
    ~WhileStmtNode() override;
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ForStmtNode : public StmtNode {
public:
    StmtNode* initializer = nullptr;
    ExprNode* condition = nullptr;
    AssignNode* increment = nullptr;
    BlockNode* body = nullptr;

    ForStmtNode(StmtNode* init, ExprNode* cond, AssignNode* step, BlockNode* b,
                int l = 0, int c = 0)
        : StmtNode(l, c), initializer(init), condition(cond), increment(step), body(b) {}
    ~ForStmtNode() override;
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ReturnStmtNode : public StmtNode {
public:
    ExprNode* value = nullptr;
    ReturnStmtNode(ExprNode* v, int l = 0, int c = 0)
        : StmtNode(l, c), value(v) {}
    ~ReturnStmtNode() override { delete value; }
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class BreakStmtNode : public StmtNode {
public:
    BreakStmtNode(int l = 0, int c = 0) : StmtNode(l, c) {}
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ContinueStmtNode : public StmtNode {
public:
    ContinueStmtNode(int l = 0, int c = 0) : StmtNode(l, c) {}
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


struct Argument {
    std::string name;
    ExprNode* value = nullptr;
    Argument(const std::string& n, ExprNode* v) : name(n), value(v) {}
    ~Argument() { delete value; }
    void accept(ASTVisitor* visitor) { visitor->visit(this); }
};

struct FieldInit {
    std::string name;
    ExprNode* value = nullptr;
    FieldInit(const std::string& n, ExprNode* v) : name(n), value(v) {}
    ~FieldInit() { delete value; }
    void accept(ASTVisitor* visitor) { visitor->visit(this); }
};

struct SweepAxis {
    std::string var_name;
    ExprNode* collection = nullptr;
    SweepAxis(const std::string& v, ExprNode* c) : var_name(v), collection(c) {}
    ~SweepAxis() { delete collection; }
    void accept(ASTVisitor* visitor) { visitor->visit(this); }
};

class LiteralNode : public ExprNode {
public:
    std::string value;
    std::string literal_type; // "Int", "Double", "String", "Distance", "Angle", "Duration", "Bool"
    LiteralNode(const std::string& val, const std::string& type, int l = 0, int c = 0)
        : ExprNode(l, c), value(val), literal_type(type) {}
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class IdentifierNode : public ExprNode {
public:
    std::string name;
    IdentifierNode(const std::string& n, int l = 0, int c = 0)
        : ExprNode(l, c), name(n) {}
    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class BinaryExprNode : public ExprNode {
public:
    BinOp op;
    ExprNode* left = nullptr;
    ExprNode* right = nullptr;
    BinaryExprNode(BinOp op, ExprNode* l_node, ExprNode* r_node, int l = 0, int c = 0)
        : ExprNode(l, c), op(op), left(l_node), right(r_node) {}
    ~BinaryExprNode() override {
        delete left;
        delete right;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class UnaryExprNode : public ExprNode {
public:
    UnOp op;
    ExprNode* operand = nullptr;
    UnaryExprNode(UnOp op, ExprNode* expr, int l = 0, int c = 0)
        : ExprNode(l, c), op(op), operand(expr) {}
    ~UnaryExprNode() override {
        delete operand;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ArrayLiteralNode : public ExprNode {
public:
    std::vector<ExprNode*> elements;
    ArrayLiteralNode(const std::vector<ExprNode*>& elems, int l = 0, int c = 0)
        : ExprNode(l, c), elements(elems) {}
    ~ArrayLiteralNode() override {
        for (auto e : elements) delete e;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ArrayIndexNode : public ExprNode {
public:
    ExprNode* array_obj = nullptr;
    ExprNode* index = nullptr;
    ArrayIndexNode(ExprNode* obj, ExprNode* idx, int l = 0, int c = 0)
        : ExprNode(l, c), array_obj(obj), index(idx) {}
    ~ArrayIndexNode() override {
        delete array_obj;
        delete index;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }

};

class AttributeAccessNode : public ExprNode {
public:
    ExprNode* object = nullptr;
    std::string field;
    AttributeAccessNode(ExprNode* obj, const std::string& f, int l = 0, int c = 0)
        : ExprNode(l, c), object(obj), field(f) {}
    ~AttributeAccessNode() override {
        delete object;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class MethodCallNode : public ExprNode {
public:
    ExprNode* object = nullptr;
    std::string method_name;
    std::vector<Argument*> args;
    MethodCallNode(ExprNode* obj, const std::string& m, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), object(obj), method_name(m), args(a) {}
    ~MethodCallNode() override {
        delete object;
        for (auto a : args) delete a;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class FunctionCallNode : public ExprNode {
public:
    ExprNode* function = nullptr;
    std::vector<Argument*> args;
    FunctionCallNode(ExprNode* func, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), function(func), args(a) {}
    ~FunctionCallNode() override {
        delete function;
        for (auto a : args) delete a;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class TypeConstructorNode : public ExprNode {
public:
    TypeNode* construct_type = nullptr;
    std::vector<Argument*> args;
    TypeConstructorNode(TypeNode* t, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), construct_type(t), args(a) {}
    ~TypeConstructorNode() override {
        delete construct_type;
        for (auto a : args) delete a;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class StructInitNode : public ExprNode {
public:
    TypeNode* struct_type = nullptr;
    std::vector<FieldInit*> fields;
    StructInitNode(TypeNode* t, const std::vector<FieldInit*>& f, int l = 0, int c = 0)
        : ExprNode(l, c), struct_type(t), fields(f) {}
    ~StructInitNode() override {
        delete struct_type;
        for (auto f : fields) delete f;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class TimeGridNode : public ExprNode {
public:
    ExprNode* start_epoch = nullptr;
    ExprNode* end_epoch = nullptr;
    ExprNode* step_duration = nullptr;
    TimeGridNode(ExprNode* start, ExprNode* end, ExprNode* step, int l = 0, int c = 0)
        : ExprNode(l, c), start_epoch(start), end_epoch(end), step_duration(step) {}
    ~TimeGridNode() override {
        delete start_epoch;
        delete end_epoch;
        delete step_duration;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};



class BlockNode : public StmtNode {
public:
    std::vector<StmtNode*> statements;
    BlockNode(const std::vector<StmtNode*>& stmts, int l = 0, int c = 0)
        : StmtNode(l, c), statements(stmts) {}
    ~BlockNode() override {
        for (auto s : statements) delete s;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class ExprStmtNode : public StmtNode {
public:
    ExprNode* expr = nullptr;
    ExprStmtNode(ExprNode* e, int l = 0, int c = 0)
        : StmtNode(l, c), expr(e) {}
    ~ExprStmtNode() override {
        delete expr;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class VarDeclNode : public StmtNode {
public:
    TypeNode* type = nullptr;
    std::string var_name;
    ExprNode* initializer; // Can be nullptr if uninitialized
    VarDeclNode(TypeNode* t, const std::string& n, ExprNode* init = nullptr, int l = 0, int c = 0)
        : StmtNode(l, c), type(t), var_name(n), initializer(init) {}
    ~VarDeclNode() override {
        delete type;
        delete initializer; // Safe in C++ if initializer is nullptr
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class AssignNode : public StmtNode {
public:
    AssignOp op = AssignOp::Set;
    ExprNode* lvalue = nullptr;
    ExprNode* rvalue = nullptr;
    AssignNode(ExprNode* l_val, ExprNode* r_val, AssignOp assignment_op = AssignOp::Set,
               int l = 0, int c = 0)
        : StmtNode(l, c), op(assignment_op), lvalue(l_val), rvalue(r_val) {}
    ~AssignNode() override {
        delete lvalue;
        delete rvalue;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

// included linear 1D loop for sweep now btw 
class SweepStmtNode : public StmtNode {
public:
    std::vector<SweepAxis*> iteration_axes; 
    SweepAxis* temporal_axis = nullptr;               
    BlockNode* body = nullptr;
    SweepStmtNode(const std::vector<SweepAxis*>& axes, SweepAxis* t_axis, BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), iteration_axes(axes), temporal_axis(t_axis), body(b) {}
    ~SweepStmtNode() override {
        for (auto axis : iteration_axes) delete axis;
        delete temporal_axis; // Safe if nullptr
        delete body;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

class WhenStmtNode : public StmtNode {
public:
    ExprNode* condition = nullptr;
    BlockNode* body = nullptr;
    WhenStmtNode(ExprNode* cond, BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), condition(cond), body(b) {}
    ~WhenStmtNode() override {
        delete condition;
        delete body;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};


class ProgramNode : public ASTNode {
public:
    std::vector<StmtNode*> statements;
    ProgramNode(const std::vector<StmtNode*>& stmts, int l = 0, int c = 0)
        : ASTNode(l, c), statements(stmts) {}
    ~ProgramNode() override {
        for (auto s : statements) delete s;
    }

    void accept(ASTVisitor* visitor) override { visitor->visit(this); }
};

inline FuncDefNode::~FuncDefNode() {
    delete return_type;
    for (auto param : params) delete param;
    delete body;
}

inline IfStmtNode::~IfStmtNode() {
    delete condition;
    delete then_body;
    delete else_body;
}

inline WhileStmtNode::~WhileStmtNode() {
    delete condition;
    delete body;
}

inline ForStmtNode::~ForStmtNode() {
    delete initializer;
    delete condition;
    delete increment;
    delete body;
}
