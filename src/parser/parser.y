%locations
%define parse.error verbose
%define lr.default-reduction consistent

%code requires {
    #include "ast.hpp"
}

%{
#include "ast.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>
#include <utility>

using namespace std;

int flex_yylex(void) __asm__("yylex");
void yyerror(const char* s);

#define MAX_ERRORS 50
int vyoma_parse_errors = 0;

ProgramNode* vyoma_ast_root = nullptr;

static ExprNode* clone_lvalue(ExprNode* node){
    if (!node) return nullptr;
    if (auto id = dynamic_cast<IdentifierNode*>(node)) {
        return new IdentifierNode(id->name, id->line, id->col);
    }
    if (auto attr = dynamic_cast<AttributeAccessNode*>(node)) {
        return new AttributeAccessNode(clone_lvalue(attr->object), attr->field, attr->line, attr->col);
    }
    if (auto idx = dynamic_cast<ArrayIndexNode*>(node)) {
        return new ArrayIndexNode(clone_lvalue(idx->array_obj), clone_lvalue(idx->index), idx->line, idx->col);
    }
    return nullptr;
}
%}

%expect 0

/* Union defining the AST Node return types for semantic rules */
%union {
    char* str_val;
    
    ASTNode* node;
    ExprNode* expr;
    StmtNode* stmt;
    TypeNode* type_node;
    BlockNode* block;
    ProgramNode* program;
    
    Argument* arg;
    ParamNode* param;
    FieldInit* field;
    SweepAxis* sweep_axis;
    
    std::vector<StmtNode*>* stmt_list;
    std::vector<ExprNode*>* expr_list;
    std::vector<Argument*>* arg_list;
    std::vector<ParamNode*>* param_list;
    std::vector<FieldInit*>* field_list;
    std::vector<SweepAxis*>* axis_list;
}

/* Tokens carrying semantic text values from Lexer */
%token <str_val> TOK_IDENT "identifier"
%token <str_val> TOK_INT_LIT "integer literal"
%token <str_val> TOK_DOUBLE_LIT "double literal"
%token <str_val> TOK_STRING_LIT "string literal"
%token <str_val> TOK_DISTANCE_LIT "distance literal"
%token <str_val> TOK_ANGLE_LIT "angle literal"
%token <str_val> TOK_DURATION_LIT "duration literal"

/* Control and declaration keywords */
%token TOK_KW_IF "if"
%token TOK_KW_ELSE "else"
%token TOK_KW_WHILE "while"
%token TOK_KW_FOR "for"
%token TOK_KW_RETURN "return"
%token TOK_KW_BREAK "break"
%token TOK_KW_CONTINUE "continue"
%token TOK_KW_SWEEP "sweep"
%token TOK_KW_OVER "over"
%token TOK_KW_WHEN "when"
%token TOK_KW_IN "in"
%token TOK_KW_TO "to"
%token TOK_KW_STEP "step"
%token TOK_KW_TRUE "true"
%token TOK_KW_FALSE "false"

/* Type Keywords */
%token TOK_KW_INT "Int"
%token TOK_KW_DOUBLE "Double"
%token TOK_KW_VOID "Void"
%token TOK_KW_BOOLEAN "Boolean"
%token TOK_KW_STRING "String"
%token TOK_KW_ARRAY "Array"
%token TOK_KW_DISTANCE "Distance"
%token TOK_KW_ANGLE "Angle"
%token TOK_KW_DURATION "Duration"
%token TOK_KW_EPOCH "Epoch"
%token TOK_KW_TIMEGRID "TimeGrid"
%token TOK_KW_SPATIALVECTOR "SpatialVector"
%token TOK_KW_FRAME "Frame"
%token TOK_KW_ORBIT "Orbit"
%token TOK_KW_FOV "FOV"
%token TOK_KW_SENSOR "Sensor"
%token TOK_KW_ATTITUDELAW "AttitudeLaw"
%token TOK_KW_SATELLITE "Satellite"
%token TOK_KW_GROUNDSTATION "GroundStation"
%token TOK_KW_TARGET "Target"
%token TOK_KW_CONSTELLATION "Constellation"
%token TOK_KW_GROUNDNETWORK "GroundNetwork"

/* Operators & Punctuation */
%token TOK_PLUS "+"
%token TOK_MINUS "-"
%token TOK_STAR "*"
%token TOK_SLASH "/"
%token TOK_PERCENT "%"
%token TOK_ASSIGN "="
%token TOK_PLUS_ASSIGN "+="
%token TOK_MINUS_ASSIGN "-="
%token TOK_STAR_ASSIGN "*="
%token TOK_SLASH_ASSIGN "/="
%token TOK_EQ "=="
%token TOK_NEQ "!="
%token TOK_LT "<"
%token TOK_LE "<="
%token TOK_GT ">"
%token TOK_GE ">="
%token TOK_AND "&&"
%token TOK_OR "||"
%token TOK_NOT "!"

%token TOK_DOT "."
%token TOK_DOUBLE_COLON "::"
%token TOK_COLON ":"
%token TOK_COMMA ","
%token TOK_SEMI ";"
%token TOK_LPAREN "("
%token TOK_RPAREN ")"
%token TOK_LBRACE "{"
%token TOK_RBRACE "}"
%token TOK_LBRACKET "["
%token TOK_RBRACKET "]"

/* Precedence */
%nonassoc TOK_KW_TO TOK_KW_STEP
%left TOK_OR
%left TOK_AND
%left TOK_EQ TOK_NEQ
%left TOK_LT TOK_LE TOK_GT TOK_GE
%left TOK_PLUS TOK_MINUS
%left TOK_STAR TOK_SLASH TOK_PERCENT
%right TOK_NOT
%left TOK_DOT TOK_LBRACKET TOK_LPAREN

/* AST Type Mappings */
%type <program> program
%type <stmt_list> stmt_list
%type <stmt> stmt var_decl assign func_def if_stmt while_stmt for_stmt return_stmt sweep_stmt when_stmt
%type <stmt> else_stmt for_init
%type <block> block
%type <expr> expr unary_expr postfix_expr primary_expr lvalue
%type <expr_list> expr_list expr_list_opt
%type <type_node> type
%type <arg> arg
%type <arg_list> args_list args_opt
%type <field> field
%type <field_list> field_list field_list_opt
%type <sweep_axis> axis
%type <axis_list> axis_list
%type <str_val> arg_name
%type <param_list> params_opt params
%type <param> param

%code {
    #include "vyoma/lexer/token.h"
    
    extern char* yytext;
    extern int yylex(void);
    
    static int (*real_yylex_ptr)(void) = yylex;
    
    static int vyoma_yylex_wrapper(void) {
        int tok = real_yylex_ptr();
        if (tok == TOK_IDENT || tok == TOK_STRING_LIT) {
            yylval.str_val = vyoma_lval.str_val ? vyoma_lval.str_val : (yytext ? strdup(yytext) : strdup(""));
        } else if (tok == TOK_INT_LIT || tok == TOK_DOUBLE_LIT || 
                   tok == TOK_DISTANCE_LIT || tok == TOK_ANGLE_LIT || tok == TOK_DURATION_LIT) {
            yylval.str_val = yytext ? strdup(yytext) : strdup("");
        } else {
            yylval.str_val = nullptr;
        }
        return tok;
    }
    
    #define yylex vyoma_yylex_wrapper
}

%%

program
    : stmt_list { 
        vyoma_ast_root = new ProgramNode(*$1); 
        $$ = vyoma_ast_root;
        delete $1;
    }
    ;

stmt_list
    : %empty { $$ = new std::vector<StmtNode*>(); }
    | stmt_list stmt { 
        $$ = $1 ? $1 : new std::vector<StmtNode*>(); 
        if ($2) $$->push_back($2); 
    }
    ;

stmt
    : expr TOK_SEMI             { $$ = new ExprStmtNode($1, @1.first_line, @1.first_column); }
    | var_decl TOK_SEMI         { $$ = $1; }
    | assign TOK_SEMI           { $$ = $1; }
    | block                     { $$ = $1; }
    | func_def                  { $$ = $1; }
    | if_stmt                   { $$ = $1; }
    | while_stmt                { $$ = $1; }
    | for_stmt                  { $$ = $1; }
    | return_stmt TOK_SEMI      { $$ = $1; }
    | TOK_KW_BREAK TOK_SEMI     { $$ = new BreakStmtNode(@1.first_line, @1.first_column); }
    | TOK_KW_CONTINUE TOK_SEMI  { $$ = new ContinueStmtNode(@1.first_line, @1.first_column); }
    | sweep_stmt                { $$ = $1; }
    | when_stmt                 { $$ = $1; }
    | error TOK_SEMI            { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; $$ = nullptr; }
    ;

func_def
    : type TOK_IDENT TOK_LPAREN params_opt TOK_RPAREN block {
        $$ = new FuncDefNode($1, std::string($2), *$4, $6, @1.first_line, @1.first_column);
        free($2);
        delete $4;
    }
    ;

params_opt
    : %empty { $$ = new std::vector<ParamNode*>(); }
    | params { $$ = $1; }
    ;

params
    : param { $$ = new std::vector<ParamNode*>(); $$->push_back($1); }
    | params TOK_COMMA param { $1->push_back($3); $$ = $1; }
    ;

param
    : type TOK_IDENT {
        $$ = new ParamNode($1, std::string($2), @1.first_line, @1.first_column);
        free($2);
    }
    ;

if_stmt
    : TOK_KW_IF TOK_LPAREN expr TOK_RPAREN block else_stmt {
        $$ = new IfStmtNode($3, $5, $6, @1.first_line, @1.first_column);
    }
    ;

else_stmt
    : %empty { $$ = nullptr; }
    | TOK_KW_ELSE block { $$ = $2; }
    | TOK_KW_ELSE if_stmt { $$ = $2; }
    ;

while_stmt
    : TOK_KW_WHILE TOK_LPAREN expr TOK_RPAREN block {
        $$ = new WhileStmtNode($3, $5, @1.first_line, @1.first_column);
    }
    ;

for_stmt
    : TOK_KW_FOR TOK_LPAREN for_init TOK_SEMI expr TOK_SEMI assign TOK_RPAREN block {
        $$ = new ForStmtNode($3, $5, dynamic_cast<AssignNode*>($7), $9, @1.first_line, @1.first_column);
    }
    | TOK_KW_FOR TOK_LPAREN for_init TOK_SEMI expr TOK_SEMI TOK_RPAREN block {
        $$ = new ForStmtNode($3, $5, nullptr, $8, @1.first_line, @1.first_column);
    }
    | TOK_KW_FOR TOK_LPAREN for_init TOK_SEMI TOK_SEMI assign TOK_RPAREN block {
        $$ = new ForStmtNode($3, nullptr, dynamic_cast<AssignNode*>($6), $8, @1.first_line, @1.first_column);
    }
    | TOK_KW_FOR TOK_LPAREN for_init TOK_SEMI TOK_SEMI TOK_RPAREN block {
        $$ = new ForStmtNode($3, nullptr, nullptr, $7, @1.first_line, @1.first_column);
    }
    ;

for_init
    : %empty { $$ = nullptr; }
    | var_decl { $$ = $1; }
    | assign { $$ = $1; }
    ;

return_stmt
    : TOK_KW_RETURN { $$ = new ReturnStmtNode(nullptr, @1.first_line, @1.first_column); }
    | TOK_KW_RETURN expr { $$ = new ReturnStmtNode($2, @1.first_line, @1.first_column); }
    ;

var_decl
    : type TOK_IDENT { 
        $$ = new VarDeclNode($1, std::string($2), nullptr, @1.first_line, @1.first_column); 
        free($2);
    }
    | type TOK_IDENT TOK_ASSIGN expr { 
        $$ = new VarDeclNode($1, std::string($2), $4, @1.first_line, @1.first_column);
        free($2);
    }
    ;

block
    : TOK_LBRACE stmt_list TOK_RBRACE { 
        $$ = new BlockNode(*$2); 
        delete $2;
    }
    | TOK_LBRACE stmt_list error TOK_RBRACE { 
        yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT;
        $$ = new BlockNode(*$2);
        delete $2;
    }
    ;

assign
    : lvalue TOK_ASSIGN expr { 
        $$ = new AssignNode($1, $3, AssignOp::Set, @1.first_line, @1.first_column);
    }
    | lvalue TOK_PLUS_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Add, clone_lvalue($1), $3, @2.first_line, @2.first_column), AssignOp::Add, @1.first_line, @1.first_column);
    }
    | lvalue TOK_MINUS_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Sub, clone_lvalue($1), $3, @2.first_line, @2.first_column), AssignOp::Sub, @1.first_line, @1.first_column);
    }
    | lvalue TOK_STAR_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Mul, clone_lvalue($1), $3, @2.first_line, @2.first_column), AssignOp::Mul, @1.first_line, @1.first_column);
    }
    | lvalue TOK_SLASH_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Div, clone_lvalue($1), $3, @2.first_line, @2.first_column), AssignOp::Div, @1.first_line, @1.first_column);
    }
    ;

lvalue
    : postfix_expr { $$ = $1; }
    ;

/* Unified Sweep supporting 1D spatial, 1D temporal, or full cross-product */
sweep_stmt
    : TOK_KW_SWEEP TOK_LPAREN axis_list TOK_RPAREN block {
        // 1D Spatial / Collection loop: sweep (x in collection) { ... }
        $$ = new SweepStmtNode(*$3, nullptr, $5, @1.first_line, @1.first_column);
        delete $3;
    }
    | TOK_KW_SWEEP TOK_KW_OVER TOK_LPAREN axis TOK_RPAREN block {
        // 1D Temporal loop: sweep over (t in window) { ... }
        std::vector<SweepAxis*> empty_axes;
        $$ = new SweepStmtNode(empty_axes, $4, $6, @1.first_line, @1.first_column);
    }
    | TOK_KW_SWEEP TOK_LPAREN axis_list TOK_RPAREN TOK_KW_OVER TOK_LPAREN axis TOK_RPAREN block {
        // Full N-Dimensional Cross-Product: sweep (s in fleet) over (t in window) { ... }
        $$ = new SweepStmtNode(*$3, $7, $9, @1.first_line, @1.first_column);
        delete $3;
    }
    | TOK_KW_SWEEP TOK_LPAREN error TOK_RPAREN block {
        yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT;
        $$ = nullptr;
    }
    ;

axis_list
    : axis { $$ = new std::vector<SweepAxis*>(); $$->push_back($1); }
    | axis_list TOK_COMMA axis { $1->push_back($3); $$ = $1; }
    ;

axis
    : TOK_IDENT TOK_KW_IN expr { 
        $$ = new SweepAxis(std::string($1), $3); 
        free($1);
    }
    ;

when_stmt
    : TOK_KW_WHEN TOK_LPAREN expr TOK_RPAREN block { 
        $$ = new WhenStmtNode($3, $5, @1.first_line, @1.first_column);
    }
    | TOK_KW_WHEN TOK_LPAREN error TOK_RPAREN block { 
        yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT;
        $$ = nullptr;
    }
    ;

expr
    : unary_expr { $$ = $1; }
    | expr TOK_PLUS expr    { $$ = new BinaryExprNode(BinOp::Add, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_MINUS expr   { $$ = new BinaryExprNode(BinOp::Sub, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_STAR expr    { $$ = new BinaryExprNode(BinOp::Mul, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_SLASH expr   { $$ = new BinaryExprNode(BinOp::Div, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_PERCENT expr { $$ = new BinaryExprNode(BinOp::Mod, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_EQ expr      { $$ = new BinaryExprNode(BinOp::Eq, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_NEQ expr     { $$ = new BinaryExprNode(BinOp::Neq, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_LT expr      { $$ = new BinaryExprNode(BinOp::Lt, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_LE expr      { $$ = new BinaryExprNode(BinOp::Le, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_GT expr      { $$ = new BinaryExprNode(BinOp::Gt, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_GE expr      { $$ = new BinaryExprNode(BinOp::Ge, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_AND expr     { $$ = new BinaryExprNode(BinOp::And, $1, $3, @2.first_line, @2.first_column); }
    | expr TOK_OR expr      { $$ = new BinaryExprNode(BinOp::Or, $1, $3, @2.first_line, @2.first_column);  }
    | expr TOK_KW_TO expr TOK_KW_STEP expr { $$ = new TimeGridNode($1, $3, $5, @1.first_line, @1.first_column); }
    ;

unary_expr
    : postfix_expr { $$ = $1; }
    | TOK_MINUS unary_expr { $$ = new UnaryExprNode(UnOp::Neg, $2); }
    | TOK_NOT unary_expr   { $$ = new UnaryExprNode(UnOp::Not, $2); }
    ;

postfix_expr
    : primary_expr { $$ = $1; }
    | postfix_expr TOK_DOT TOK_IDENT {
        $$ = new AttributeAccessNode($1, std::string($3), @1.first_line, @1.first_column);
        free($3);
    }
    | postfix_expr TOK_DOT TOK_IDENT TOK_LPAREN args_opt TOK_RPAREN {
        $$ = new MethodCallNode($1, std::string($3), *$5, @1.first_line, @1.first_column);
        free($3);
        delete $5;
    }
    | postfix_expr TOK_LBRACKET expr TOK_RBRACKET {
        $$ = new ArrayIndexNode($1, $3, @1.first_line, @1.first_column);
    }
    | TOK_IDENT TOK_LPAREN args_opt TOK_RPAREN {
        IdentifierNode* func_id = new IdentifierNode($1 ? std::string($1) : "", @1.first_line, @1.first_column);
        $$ = new FunctionCallNode(func_id, *$3, @1.first_line, @1.first_column);
        if ($1) free($1);
        delete $3;
    }
    ;

primary_expr
    : TOK_INT_LIT       { $$ = new LiteralNode($1 ? std::string($1) : "", "Int", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_DOUBLE_LIT    { $$ = new LiteralNode($1 ? std::string($1) : "", "Double", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_STRING_LIT    { $$ = new LiteralNode($1 ? std::string($1) : "", "String", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_DISTANCE_LIT  { $$ = new LiteralNode($1 ? std::string($1) : "", "Distance", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_ANGLE_LIT     { $$ = new LiteralNode($1 ? std::string($1) : "", "Angle", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_DURATION_LIT  { $$ = new LiteralNode($1 ? std::string($1) : "", "Duration", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_KW_TRUE       { $$ = new LiteralNode("true", "Bool", @1.first_line, @1.first_column); }
    | TOK_KW_FALSE      { $$ = new LiteralNode("false", "Bool", @1.first_line, @1.first_column); }
    | TOK_IDENT         { $$ = new IdentifierNode($1 ? std::string($1) : "", @1.first_line, @1.first_column); if ($1) free($1); }
    | TOK_LPAREN expr TOK_RPAREN { $$ = $2; }
    | type TOK_DOUBLE_COLON TOK_IDENT { 
        std::string qualified_name = $1->type_name + "::" + ($3 ? std::string($3) : "");
        delete $1;
        $$ = new IdentifierNode(qualified_name, @1.first_line, @1.first_column); 
        if ($3) free($3);
    }
    | type TOK_DOUBLE_COLON TOK_IDENT TOK_LPAREN args_opt TOK_RPAREN {
        std::string qualified_name = $1->type_name + "::" + ($3 ? std::string($3) : "");
        delete $1;
        IdentifierNode* func_id = new IdentifierNode(qualified_name, @1.first_line, @1.first_column);
        if ($3) free($3);
        $$ = new FunctionCallNode(func_id, *$5, @1.first_line, @1.first_column);
        delete $5;
    }
    | type TOK_LPAREN args_opt TOK_RPAREN {
        $$ = new TypeConstructorNode($1, *$3, @1.first_line, @1.first_column);
        delete $3;
    }
    | type TOK_LBRACE field_list_opt TOK_RBRACE {
        $$ = new StructInitNode($1, *$3, @1.first_line, @1.first_column);
        delete $3;
    }
    | TOK_LBRACKET expr_list_opt TOK_RBRACKET {
        $$ = new ArrayLiteralNode(*$2, @1.first_line, @1.first_column);
        delete $2;
    }
    ;

expr_list_opt
    : %empty { $$ = new std::vector<ExprNode*>(); }
    | expr_list { $$ = $1; }
    ;

expr_list
    : expr { $$ = new std::vector<ExprNode*>(); $$->push_back($1); }
    | expr_list TOK_COMMA expr { $1->push_back($3); $$ = $1; }
    ;

field_list_opt
    : %empty { $$ = new std::vector<FieldInit*>(); }
    | field_list { $$ = $1; }
    ;

field_list
    : field { $$ = new std::vector<FieldInit*>(); $$->push_back($1); }
    | field_list TOK_COMMA field { $1->push_back($3); $$ = $1; }
    ;

field
    : TOK_IDENT TOK_COLON expr { 
        $$ = new FieldInit(std::string($1), $3); 
        free($1);
    }
    ;

args_opt
    : %empty { $$ = new std::vector<Argument*>(); }
    | args_list { $$ = $1; }
    ;

args_list
    : arg { $$ = new std::vector<Argument*>(); $$->push_back($1); }
    | args_list TOK_COMMA arg { $1->push_back($3); $$ = $1; }
    ;

arg
    : expr { $$ = new Argument("", $1); }
    | arg_name TOK_COLON expr { 
        $$ = new Argument(std::string($1), $3); 
        free($1);
    }
    ;

arg_name
    : TOK_IDENT { $$ = $1; }
    | TOK_KW_STEP { $$ = strdup("step"); }
    ;

type
    : TOK_KW_INT             { $$ = new TypeNode("Int", @1.first_line, @1.first_column); }
    | TOK_KW_DOUBLE          { $$ = new TypeNode("Double", @1.first_line, @1.first_column); }
    | TOK_KW_BOOLEAN         { $$ = new TypeNode("Boolean", @1.first_line, @1.first_column); }
    | TOK_KW_STRING          { $$ = new TypeNode("String", @1.first_line, @1.first_column); }
    | TOK_KW_VOID            { $$ = new TypeNode("Void", @1.first_line, @1.first_column); }
    | TOK_KW_DISTANCE        { $$ = new TypeNode("Distance", @1.first_line, @1.first_column); }
    | TOK_KW_ANGLE           { $$ = new TypeNode("Angle", @1.first_line, @1.first_column); }
    | TOK_KW_DURATION        { $$ = new TypeNode("Duration", @1.first_line, @1.first_column); }
    | TOK_KW_EPOCH           { $$ = new TypeNode("Epoch", @1.first_line, @1.first_column); }
    | TOK_KW_TIMEGRID        { $$ = new TypeNode("TimeGrid", @1.first_line, @1.first_column); }
    | TOK_KW_FRAME           { $$ = new TypeNode("Frame", @1.first_line, @1.first_column); }
    | TOK_KW_ORBIT           { $$ = new TypeNode("Orbit", @1.first_line, @1.first_column); }
    | TOK_KW_FOV             { $$ = new TypeNode("FOV", @1.first_line, @1.first_column); }
    | TOK_KW_SENSOR          { $$ = new TypeNode("Sensor", @1.first_line, @1.first_column); }
    | TOK_KW_ATTITUDELAW     { $$ = new TypeNode("AttitudeLaw", @1.first_line, @1.first_column); }
    | TOK_KW_SATELLITE       { $$ = new TypeNode("Satellite", @1.first_line, @1.first_column); }
    | TOK_KW_GROUNDSTATION   { $$ = new TypeNode("GroundStation", @1.first_line, @1.first_column); }
    | TOK_KW_TARGET          { $$ = new TypeNode("Target", @1.first_line, @1.first_column); }
    | TOK_KW_CONSTELLATION   { $$ = new TypeNode("Constellation", @1.first_line, @1.first_column); }
    | TOK_KW_GROUNDNETWORK   { $$ = new TypeNode("GroundNetwork", @1.first_line, @1.first_column); }
    | TOK_KW_ARRAY TOK_LT type TOK_GT {
        std::vector<TypeNode*> params = { $3 };
        $$ = new TypeNode("Array", params, @1.first_line, @1.first_column);
    }
    | TOK_KW_SPATIALVECTOR TOK_LT TOK_KW_FRAME TOK_DOUBLE_COLON TOK_IDENT TOK_GT {
        TypeNode* frame_param = new TypeNode("Frame::" + std::string($5), @3.first_line, @3.first_column);
        free($5);
        std::vector<TypeNode*> params = { frame_param };
        $$ = new TypeNode("SpatialVector", params, @1.first_line, @1.first_column);
    }
    ;

%%

void yyerror(const char* s) {
    fprintf(stderr, "%d:%d: %s\n", yylloc.first_line, yylloc.first_column, s);
    vyoma_parse_errors++;
}
