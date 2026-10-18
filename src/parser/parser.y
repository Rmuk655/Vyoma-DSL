%locations
%define parse.error verbose
%define lr.default-reduction consistent

%code requires {
    #include "ast.hpp"
}

%{
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>
#include <utility>

using namespace std;

int yylex(void);
void yyerror(const char* s);

#define MAX_ERRORS 50
int vyoma_parse_errors = 0;

ProgramNode* vyoma_ast_root = nullptr;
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
    FieldInit* field;
    SweepAxis* sweep_axis;
    
    std::vector<StmtNode*>* stmt_list;
    std::vector<ExprNode*>* expr_list;
    std::vector<Argument*>* arg_list;
    std::vector<FieldInit*>* field_list;
    std::vector<SweepAxis*>* axis_list;
}

/* Tokens carrying semantic text values from Lexer */
%token <str_val> TOK_IDENT TOK_INT_LIT TOK_DOUBLE_LIT TOK_STRING_LIT
%token <str_val> TOK_DISTANCE_LIT TOK_ANGLE_LIT TOK_DURATION_LIT

/* Control Keywords (Imperative loops & if/else removed) */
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
%type <stmt> stmt var_decl assign sweep_stmt when_stmt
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
    | stmt_list stmt { $1->push_back($2); $$ = $1; }
    ;

stmt
    : expr TOK_SEMI             { $$ = new ExprStmtNode($1); }
    | var_decl TOK_SEMI         { $$ = $1; }
    | assign TOK_SEMI           { $$ = $1; }
    | block                     { $$ = $1; }
    | sweep_stmt                { $$ = $1; }
    | when_stmt                 { $$ = $1; }
    | error TOK_SEMI            { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; $$ = nullptr; }
    ;

var_decl
    : type TOK_IDENT { 
        $$ = new VarDeclNode($1, std::string($2), nullptr); 
        free($2);
    }
    | type TOK_IDENT TOK_ASSIGN expr { 
        $$ = new VarDeclNode($1, std::string($2), $4); 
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
        $$ = new AssignNode($1, $3); 
    }
    | lvalue TOK_PLUS_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Add, $1, $3)); 
    }
    | lvalue TOK_MINUS_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Sub, $1, $3)); 
    }
    | lvalue TOK_STAR_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Mul, $1, $3)); 
    }
    | lvalue TOK_SLASH_ASSIGN expr { 
        $$ = new AssignNode($1, new BinaryExprNode(BinOp::Div, $1, $3)); 
    }
    ;

lvalue
    : postfix_expr { $$ = $1; }
    ;

/* Unified Sweep supporting 1D spatial, 1D temporal, or full cross-product */
sweep_stmt
    : TOK_KW_SWEEP TOK_LPAREN axis_list TOK_RPAREN block {
        // 1D Spatial / Collection loop: sweep (x in collection) { ... }
        $$ = new SweepStmtNode(*$3, nullptr, $5);
        delete $3;
    }
    | TOK_KW_SWEEP TOK_KW_OVER TOK_LPAREN axis TOK_RPAREN block {
        // 1D Temporal loop: sweep over (t in window) { ... }
        std::vector<SweepAxis*> empty_axes;
        $$ = new SweepStmtNode(empty_axes, $4, $6);
    }
    | TOK_KW_SWEEP TOK_LPAREN axis_list TOK_RPAREN TOK_KW_OVER TOK_LPAREN axis TOK_RPAREN block {
        // Full N-Dimensional Cross-Product: sweep (s in fleet) over (t in window) { ... }
        $$ = new SweepStmtNode(*$3, $7, $9);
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
        $$ = new WhenStmtNode($3, $5); 
    }
    | TOK_KW_WHEN TOK_LPAREN error TOK_RPAREN block { 
        yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT;
        $$ = nullptr;
    }
    ;

expr
    : unary_expr { $$ = $1; }
    | expr TOK_PLUS expr    { $$ = new BinaryExprNode(BinOp::Add, $1, $3); }
    | expr TOK_MINUS expr   { $$ = new BinaryExprNode(BinOp::Sub, $1, $3); }
    | expr TOK_STAR expr    { $$ = new BinaryExprNode(BinOp::Mul, $1, $3); }
    | expr TOK_SLASH expr   { $$ = new BinaryExprNode(BinOp::Div, $1, $3); }
    | expr TOK_PERCENT expr { $$ = new BinaryExprNode(BinOp::Mod, $1, $3); }
    | expr TOK_EQ expr      { $$ = new BinaryExprNode(BinOp::Eq, $1, $3);  }
    | expr TOK_NEQ expr     { $$ = new BinaryExprNode(BinOp::Neq, $1, $3); }
    | expr TOK_LT expr      { $$ = new BinaryExprNode(BinOp::Lt, $1, $3);  }
    | expr TOK_LE expr      { $$ = new BinaryExprNode(BinOp::Le, $1, $3);  }
    | expr TOK_GT expr      { $$ = new BinaryExprNode(BinOp::Gt, $1, $3);  }
    | expr TOK_GE expr      { $$ = new BinaryExprNode(BinOp::Ge, $1, $3);  }
    | expr TOK_AND expr     { $$ = new BinaryExprNode(BinOp::And, $1, $3); }
    | expr TOK_OR expr      { $$ = new BinaryExprNode(BinOp::Or, $1, $3);  }
    | expr TOK_KW_TO expr TOK_KW_STEP expr { $$ = new TimeGridNode($1, $3, $5); }
    ;

unary_expr
    : postfix_expr { $$ = $1; }
    | TOK_MINUS unary_expr { $$ = new UnaryExprNode(UnOp::Neg, $2); }
    | TOK_NOT unary_expr   { $$ = new UnaryExprNode(UnOp::Not, $2); }
    ;

postfix_expr
    : primary_expr { $$ = $1; }
    | postfix_expr TOK_DOT TOK_IDENT { 
        $$ = new AttributeAccessNode($1, std::string($3)); 
        free($3);
    }
    | postfix_expr TOK_DOT TOK_IDENT TOK_LPAREN args_opt TOK_RPAREN { 
        $$ = new MethodCallNode($1, std::string($3), *$5); 
        free($3);
        delete $5;
    }
    | postfix_expr TOK_LBRACKET expr TOK_RBRACKET { 
        $$ = new ArrayIndexNode($1, $3); 
    }
    | postfix_expr TOK_LPAREN args_opt TOK_RPAREN { 
        $$ = new FunctionCallNode($1, *$3); 
        delete $3;
    }
    ;

primary_expr
    : TOK_INT_LIT       { $$ = new LiteralNode($1, "Int"); free($1); }
    | TOK_DOUBLE_LIT    { $$ = new LiteralNode($1, "Double"); free($1); }
    | TOK_STRING_LIT    { $$ = new LiteralNode($1, "String"); free($1); }
    | TOK_DISTANCE_LIT  { $$ = new LiteralNode($1, "Distance"); free($1); }
    | TOK_ANGLE_LIT     { $$ = new LiteralNode($1, "Angle"); free($1); }
    | TOK_DURATION_LIT  { $$ = new LiteralNode($1, "Duration"); free($1); }
    | TOK_KW_TRUE       { $$ = new LiteralNode("true", "Bool"); }
    | TOK_KW_FALSE      { $$ = new LiteralNode("false", "Bool"); }
    | TOK_IDENT         { $$ = new IdentifierNode($1); free($1); }
    | TOK_LPAREN expr TOK_RPAREN { $$ = $2; }
    | type TOK_DOUBLE_COLON TOK_IDENT { 
        $$ = new AttributeAccessNode(new IdentifierNode($1->type_name), std::string($3)); 
        free($3);
    }
    | type TOK_LPAREN args_opt TOK_RPAREN { 
        $$ = new TypeConstructorNode($1, *$3); 
        delete $3;
    }
    | type TOK_LBRACE field_list_opt TOK_RBRACE { 
        $$ = new StructInitNode($1, *$3); 
        delete $3;
    }
    | TOK_LBRACKET expr_list_opt TOK_RBRACKET { 
        $$ = new ArrayLiteralNode(*$2); 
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
    : TOK_KW_INT             { $$ = new TypeNode("Int"); }
    | TOK_KW_DOUBLE          { $$ = new TypeNode("Double"); }
    | TOK_KW_BOOLEAN         { $$ = new TypeNode("Boolean"); }
    | TOK_KW_STRING          { $$ = new TypeNode("String"); }
    | TOK_KW_DISTANCE        { $$ = new TypeNode("Distance"); }
    | TOK_KW_ANGLE           { $$ = new TypeNode("Angle"); }
    | TOK_KW_DURATION        { $$ = new TypeNode("Duration"); }
    | TOK_KW_EPOCH           { $$ = new TypeNode("Epoch"); }
    | TOK_KW_TIMEGRID        { $$ = new TypeNode("TimeGrid"); }
    | TOK_KW_FRAME           { $$ = new TypeNode("Frame"); }
    | TOK_KW_ORBIT           { $$ = new TypeNode("Orbit"); }
    | TOK_KW_FOV             { $$ = new TypeNode("FOV"); }
    | TOK_KW_SENSOR          { $$ = new TypeNode("Sensor"); }
    | TOK_KW_ATTITUDELAW     { $$ = new TypeNode("AttitudeLaw"); }
    | TOK_KW_SATELLITE       { $$ = new TypeNode("Satellite"); }
    | TOK_KW_GROUNDSTATION   { $$ = new TypeNode("GroundStation"); }
    | TOK_KW_TARGET          { $$ = new TypeNode("Target"); }
    | TOK_KW_CONSTELLATION   { $$ = new TypeNode("Constellation"); }
    | TOK_KW_GROUNDNETWORK   { $$ = new TypeNode("GroundNetwork"); }
    | TOK_KW_ARRAY TOK_LT type TOK_GT { 
        $$ = new TypeNode("Array", $3->type_name); 
    }
    | TOK_KW_SPATIALVECTOR TOK_LT TOK_KW_FRAME TOK_DOUBLE_COLON TOK_IDENT TOK_GT { 
        $$ = new TypeNode("SpatialVector", "Frame::" + std::string($5)); 
        free($5);
    }
    ;

%%

void yyerror(const char* s) {
    fprintf(stderr, "%d:%d: %s\n", yylloc.first_line, yylloc.first_column, s);
    vyoma_parse_errors++;
}
