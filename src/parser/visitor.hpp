#pragma once

// Forward declarations of AST nodes
class ProgramNode;
class FuncDefNode;
class ParamNode;
class BlockNode;
class VarDeclNode;
class AssignNode;
class ExprStmtNode;
class IfStmtNode;
class WhileStmtNode;
class ForStmtNode;
class ReturnStmtNode;
class BreakStmtNode;
class ContinueStmtNode;
class SweepStmtNode;
class WhenStmtNode;
class LiteralNode;
class IdentifierNode;
class BinaryExprNode;
class UnaryExprNode;
class ArrayLiteralNode;
class ArrayIndexNode;
class AttributeAccessNode;
class MethodCallNode;
class FunctionCallNode;
class TypeConstructorNode;
class StructInitNode;
class TimeGridNode;
class TypeNode;
struct Argument;
struct FieldInit;
struct SweepAxis;

class ASTVisitor {
public:
    virtual ~ASTVisitor() = default;

    // Statements & Program
    virtual void visit(ProgramNode* node) = 0;
    virtual void visit(FuncDefNode* node) = 0;
    virtual void visit(ParamNode* node) = 0;
    virtual void visit(BlockNode* node) = 0;
    virtual void visit(VarDeclNode* node) = 0;
    virtual void visit(AssignNode* node) = 0;
    virtual void visit(ExprStmtNode* node) = 0;
    virtual void visit(IfStmtNode* node) = 0;
    virtual void visit(WhileStmtNode* node) = 0;
    virtual void visit(ForStmtNode* node) = 0;
    virtual void visit(ReturnStmtNode* node) = 0;
    virtual void visit(BreakStmtNode* node) = 0;
    virtual void visit(ContinueStmtNode* node) = 0;
    virtual void visit(SweepStmtNode* node) = 0;
    virtual void visit(WhenStmtNode* node) = 0;

    // Expressions
    virtual void visit(LiteralNode* node) = 0;
    virtual void visit(IdentifierNode* node) = 0;
    virtual void visit(BinaryExprNode* node) = 0;
    virtual void visit(UnaryExprNode* node) = 0;
    virtual void visit(ArrayLiteralNode* node) = 0;
    virtual void visit(ArrayIndexNode* node) = 0;
    virtual void visit(AttributeAccessNode* node) = 0;
    virtual void visit(MethodCallNode* node) = 0;
    virtual void visit(FunctionCallNode* node) = 0;
    virtual void visit(TypeConstructorNode* node) = 0;
    virtual void visit(StructInitNode* node) = 0;
    virtual void visit(TimeGridNode* node) = 0;
    virtual void visit(TypeNode* node) = 0;
    virtual void visit(Argument* node) = 0;
    virtual void visit(FieldInit* node) = 0;
    virtual void visit(SweepAxis* node) = 0;
};