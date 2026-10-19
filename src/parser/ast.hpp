#pragma once

#include <string>
#include <vector>
#include <utility>

enum class BinOp { Add, Sub, Mul, Div, Mod, Eq, Neq, Lt, Le, Gt, Ge, And, Or };
enum class UnOp { Neg, Not };


class ASTNode {
public:
    int line = 0;
    int col = 0;

    ASTNode(int l = 0, int c = 0) : line(l), col(c) {}
    virtual ~ASTNode() = default;
};

class ExprNode : public ASTNode {
public:
    TypeNode* inferred_type = nullptr;
    ExprNode(int l = 0, int c = 0) : ASTNode(l, c) {}
    ~ExprNode() override { delete inferred_type; }
};

class StmtNode : public ASTNode {
public:
    StmtNode(int l = 0, int c = 0) : ASTNode(l, c) {}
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
};

struct Argument {
    std::string name;
    ExprNode* value;
    Argument(const std::string& n, ExprNode* v) : name(n), value(v) {}
    ~Argument() { delete value; }
};

struct FieldInit {
    std::string name;
    ExprNode* value;
    FieldInit(const std::string& n, ExprNode* v) : name(n), value(v) {}
    ~FieldInit() { delete value; }
};

struct SweepAxis {
    std::string var_name;
    ExprNode* collection;
    SweepAxis(const std::string& v, ExprNode* c) : var_name(v), collection(c) {}
    ~SweepAxis() { delete collection; }
};

class LiteralNode : public ExprNode {
public:
    std::string value;
    std::string literal_type; // "Int", "Double", "String", "Distance", "Angle", "Duration", "Bool"
    LiteralNode(const std::string& val, const std::string& type, int l = 0, int c = 0)
        : ExprNode(l, c), value(val), literal_type(type) {}
};

class IdentifierNode : public ExprNode {
public:
    std::string name;
    IdentifierNode(const std::string& n, int l = 0, int c = 0)
        : ExprNode(l, c), name(n) {}
};

class BinaryExprNode : public ExprNode {
public:
    BinOp op;
    ExprNode* left;
    ExprNode* right;
    BinaryExprNode(BinOp op, ExprNode* l_node, ExprNode* r_node, int l = 0, int c = 0)
        : ExprNode(l, c), op(op), left(l_node), right(r_node) {}
    ~BinaryExprNode() override {
        delete left;
        delete right;
    }
};

class UnaryExprNode : public ExprNode {
public:
    UnOp op;
    ExprNode* operand;
    UnaryExprNode(UnOp op, ExprNode* expr, int l = 0, int c = 0)
        : ExprNode(l, c), op(op), operand(expr) {}
    ~UnaryExprNode() override {
        delete operand;
    }
};

class ArrayLiteralNode : public ExprNode {
public:
    std::vector<ExprNode*> elements;
    ArrayLiteralNode(const std::vector<ExprNode*>& elems, int l = 0, int c = 0)
        : ExprNode(l, c), elements(elems) {}
    ~ArrayLiteralNode() override {
        for (auto e : elements) delete e;
    }
};

class ArrayIndexNode : public ExprNode {
public:
    ExprNode* array_obj;
    ExprNode* index;
    ArrayIndexNode(ExprNode* obj, ExprNode* idx, int l = 0, int c = 0)
        : ExprNode(l, c), array_obj(obj), index(idx) {}
    ~ArrayIndexNode() override {
        delete array_obj;
        delete index;
    }

};

class AttributeAccessNode : public ExprNode {
public:
    ExprNode* object;
    std::string field;
    AttributeAccessNode(ExprNode* obj, const std::string& f, int l = 0, int c = 0)
        : ExprNode(l, c), object(obj), field(f) {}
    ~AttributeAccessNode() override {
        delete object;
    }
};

class MethodCallNode : public ExprNode {
public:
    ExprNode* object;
    std::string method_name;
    std::vector<Argument*> args;
    MethodCallNode(ExprNode* obj, const std::string& m, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), object(obj), method_name(m), args(a) {}
    ~MethodCallNode() override {
        delete object;
        for (auto a : args) delete a;
    }
};


class FunctionCallNode : public ExprNode {
public:
    ExprNode* function;
    std::vector<Argument*> args;
    FunctionCallNode(ExprNode* func, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), function(func), args(a) {}
    ~FunctionCallNode() override {
        delete function;
        for (auto a : args) delete a;
    }
};


class TypeConstructorNode : public ExprNode {
public:
    TypeNode* construct_type;
    std::vector<Argument*> args;
    TypeConstructorNode(TypeNode* t, const std::vector<Argument*>& a, int l = 0, int c = 0)
        : ExprNode(l, c), construct_type(t), args(a) {}
    ~TypeConstructorNode() override {
        delete construct_type;
        for (auto a : args) delete a;
    }
};


class StructInitNode : public ExprNode {
public:
    TypeNode* struct_type;
    std::vector<FieldInit*> fields;
    StructInitNode(TypeNode* t, const std::vector<FieldInit*>& f, int l = 0, int c = 0)
        : ExprNode(l, c), struct_type(t), fields(f) {}
    ~StructInitNode() override {
        delete struct_type;
        for (auto f : fields) delete f;
    }
};


class TimeGridNode : public ExprNode {
public:
    ExprNode* start_epoch;
    ExprNode* end_epoch;
    ExprNode* step_duration;
    TimeGridNode(ExprNode* start, ExprNode* end, ExprNode* step, int l = 0, int c = 0)
        : ExprNode(l, c), start_epoch(start), end_epoch(end), step_duration(step) {}
    ~TimeGridNode() override {
        delete start_epoch;
        delete end_epoch;
        delete step_duration;
    }
};



class BlockNode : public StmtNode {
public:
    std::vector<StmtNode*> statements;
    BlockNode(const std::vector<StmtNode*>& stmts)
        : StmtNode(), statements(stmts) {}
    ~BlockNode() override {
        for (auto s : statements) delete s;
    }
};

class ExprStmtNode : public StmtNode {
public:
    ExprNode* expr;
    ExprStmtNode(ExprNode* e, int l = 0, int c = 0)
        : StmtNode(l, c), expr(e) {}
    ~ExprStmtNode() override {
        delete expr;
    }
};

class VarDeclNode : public StmtNode {
public:
    TypeNode* type;
    std::string var_name;
    ExprNode* initializer; // Can be nullptr if uninitialized
    VarDeclNode(TypeNode* t, const std::string& n, ExprNode* init = nullptr, int l = 0, int c = 0)
        : StmtNode(l, c), type(t), var_name(n), initializer(init) {}
    ~VarDeclNode() override {
        delete type;
        delete initializer; // Safe in C++ if initializer is nullptr
    }
};

class AssignNode : public StmtNode {
public:
    ExprNode* lvalue;
    ExprNode* rvalue;
    AssignNode(ExprNode* l_val, ExprNode* r_val, int l = 0, int c = 0)
        : StmtNode(l, c), lvalue(l_val), rvalue(r_val) {}
    ~AssignNode() override {
        delete lvalue;
        delete rvalue;
    }
};

// included linear 1D loop for sweep now btw 
class SweepStmtNode : public StmtNode {
public:
    std::vector<SweepAxis*> iteration_axes; 
    SweepAxis* temporal_axis;               
    BlockNode* body;
    SweepStmtNode(const std::vector<SweepAxis*>& axes, SweepAxis* t_axis, BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), iteration_axes(axes), temporal_axis(t_axis), body(b) {}
    ~SweepStmtNode() override {
        for (auto axis : iteration_axes) delete axis;
        delete temporal_axis; // Safe if nullptr
        delete body;
    }
};

class WhenStmtNode : public StmtNode {
public:
    ExprNode* condition;
    BlockNode* body;
    WhenStmtNode(ExprNode* cond, BlockNode* b, int l = 0, int c = 0)
        : StmtNode(l, c), condition(cond), body(b) {}
    ~WhenStmtNode() override {
        delete condition;
        delete body;
    }
};


class ProgramNode : public ASTNode {
public:
    std::vector<StmtNode*> statements;
    ProgramNode(const std::vector<StmtNode*>& stmts)
        : ASTNode(), statements(stmts) {}
    ~ProgramNode() override {
        for (auto s : statements) delete s;
    }
};
