%locations
%define parse.error verbose
%define lr.default-reduction consistent

%{
#include <cstdio>
#include <cstdlib>

using namespace std;

int yylex(void);
void yyerror(const char* s);

extern int vyoma_line;
extern int vyoma_col;

#define MAX_ERRORS 50
int vyoma_parse_errors = 0;
%}

%expect 0

/* Literals and Identifiers */
%token TOK_INT_LIT          "integer literal"
%token TOK_DOUBLE_LIT       "double literal"
%token TOK_STRING_LIT       "string literal"
%token TOK_DISTANCE_LIT     "distance literal"
%token TOK_ANGLE_LIT        "angle literal"
%token TOK_DURATION_LIT     "duration literal"
%token TOK_IDENT            "identifier"

/* Control Keywords */
%token TOK_KW_SWEEP         "sweep"
%token TOK_KW_OVER          "over"
%token TOK_KW_WHEN          "when"
%token TOK_KW_IN            "in"
%token TOK_KW_TO            "to"
%token TOK_KW_STEP          "step"
%token TOK_KW_IF            "if"
%token TOK_KW_ELSE          "else"
%token TOK_KW_WHILE         "while"
%token TOK_KW_FOR           "for"
%token TOK_KW_RETURN        "return"
%token TOK_KW_BREAK         "break"
%token TOK_KW_CONTINUE      "continue"
%token TOK_KW_TRUE          "true"
%token TOK_KW_FALSE         "false"

/* Type Keywords */
%token TOK_KW_INT           "Int"
%token TOK_KW_DOUBLE        "Double"
%token TOK_KW_BOOLEAN       "Boolean"
%token TOK_KW_STRING        "String"
%token TOK_KW_VOID          "Void"
%token TOK_KW_ARRAY         "Array"
%token TOK_KW_DISTANCE      "Distance"
%token TOK_KW_ANGLE         "Angle"
%token TOK_KW_DURATION      "Duration"
%token TOK_KW_EPOCH         "Epoch"
%token TOK_KW_TIMEGRID      "TimeGrid"
%token TOK_KW_SPATIALVECTOR "SpatialVector"
%token TOK_KW_FRAME         "Frame"
%token TOK_KW_ORBIT         "Orbit"
%token TOK_KW_FOV           "FOV"
%token TOK_KW_SENSOR        "Sensor"
%token TOK_KW_ATTITUDELAW   "AttitudeLaw"
%token TOK_KW_SATELLITE     "Satellite"
%token TOK_KW_GROUNDSTATION "GroundStation"
%token TOK_KW_TARGET        "Target"
%token TOK_KW_CONSTELLATION "Constellation"
%token TOK_KW_GROUNDNETWORK "GroundNetwork"

/* Operators */
%token TOK_PLUS             "+"
%token TOK_MINUS            "-"
%token TOK_STAR             "*"
%token TOK_SLASH            "/"
%token TOK_PERCENT          "%"
%token TOK_ASSIGN           "="
%token TOK_PLUS_ASSIGN      "+="
%token TOK_MINUS_ASSIGN     "-="
%token TOK_STAR_ASSIGN      "*="
%token TOK_SLASH_ASSIGN     "/="
%token TOK_EQ               "=="
%token TOK_NEQ              "!="
%token TOK_LT               "<"
%token TOK_LE               "<="
%token TOK_GT               ">"
%token TOK_GE               ">="
%token TOK_AND              "&&"
%token TOK_OR               "||"
%token TOK_NOT              "!"

/* Punctuation */
%token TOK_DOT              "."
%token TOK_DOUBLE_COLON     "::"
%token TOK_COLON            ":"
%token TOK_COMMA            ","
%token TOK_SEMI             ";"
%token TOK_LPAREN           "("
%token TOK_RPAREN           ")"
%token TOK_LBRACE           "{"
%token TOK_RBRACE           "}"
%token TOK_LBRACKET         "["
%token TOK_RBRACKET         "]"

/* Precedence Rules */
%nonassoc TOK_KW_TO TOK_KW_STEP
%left TOK_OR
%left TOK_AND
%left TOK_EQ TOK_NEQ
%left TOK_LT TOK_LE TOK_GT TOK_GE
%left TOK_PLUS TOK_MINUS
%left TOK_STAR TOK_SLASH TOK_PERCENT

%%

/* Grammar Rules */
program
    : item_list
    ;

item_list
    : %empty
    | item_list item
    ;

item
    : func_def
    | stmt
    ;

func_def
    : type TOK_IDENT TOK_LPAREN param_opt TOK_RPAREN block
    | type TOK_IDENT TOK_LPAREN error TOK_RPAREN block
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

param_opt 
    : %empty
    | param_list
    ;

param_list
    : param 
    | param_list TOK_COMMA param
    ;

param
    : type TOK_IDENT
    ;

stmt_list
    : %empty
    | stmt_list stmt
    ;

stmt
    : expr TOK_SEMI
    | var_decl TOK_SEMI
    | assign TOK_SEMI
    | block
    | if_stmt
    | while_stmt
    | for_stmt
    | return_stmt TOK_SEMI
    | TOK_KW_BREAK TOK_SEMI
    | TOK_KW_CONTINUE TOK_SEMI
    | sweep_stmt
    | when_stmt
    | error TOK_SEMI
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

var_decl
    : type TOK_IDENT
    | type TOK_IDENT TOK_ASSIGN expr
    ;

block
    : TOK_LBRACE stmt_list TOK_RBRACE
    | TOK_LBRACE stmt_list error TOK_RBRACE
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

assign
    : lvalue assign_op expr
    ;

assign_op
    : TOK_ASSIGN | TOK_PLUS_ASSIGN | TOK_MINUS_ASSIGN | TOK_STAR_ASSIGN | TOK_SLASH_ASSIGN ;

lvalue
    : postfix_expr
    ;

if_stmt
    : TOK_KW_IF TOK_LPAREN expr TOK_RPAREN block
    | TOK_KW_IF TOK_LPAREN expr TOK_RPAREN block TOK_KW_ELSE block
    | TOK_KW_IF TOK_LPAREN expr TOK_RPAREN block TOK_KW_ELSE if_stmt
    | TOK_KW_IF TOK_LPAREN error TOK_RPAREN block
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

while_stmt
    : TOK_KW_WHILE TOK_LPAREN expr TOK_RPAREN block
    | TOK_KW_WHILE TOK_LPAREN error TOK_RPAREN block
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

for_stmt
    : TOK_KW_FOR TOK_LPAREN for_init TOK_SEMI for_cond TOK_SEMI for_step TOK_RPAREN block
    ;

for_init  : %empty | var_decl | assign ;

for_cond : %empty | expr ;

for_step : %empty | assign ;

return_stmt
    : TOK_KW_RETURN
    | TOK_KW_RETURN expr
    ;

sweep_stmt
    : TOK_KW_SWEEP TOK_LPAREN axis_list TOK_RPAREN TOK_KW_OVER TOK_LPAREN axis TOK_RPAREN block
    | TOK_KW_SWEEP TOK_LPAREN error TOK_RPAREN block
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

axis_list 
    : axis
    | axis_list TOK_COMMA axis
    ;

axis
    : TOK_IDENT TOK_KW_IN expr
    ;

when_stmt
    : TOK_KW_WHEN TOK_LPAREN expr TOK_RPAREN block
    | TOK_KW_WHEN TOK_LPAREN error TOK_RPAREN block
        { yyerrok; if (vyoma_parse_errors >= MAX_ERRORS) YYABORT; }
    ;

expr
    : unary_expr
    | expr TOK_PLUS expr
    | expr TOK_MINUS expr
    | expr TOK_STAR expr
    | expr TOK_SLASH expr
    | expr TOK_PERCENT expr
    | expr TOK_EQ expr
    | expr TOK_NEQ expr
    | expr TOK_LT expr
    | expr TOK_LE expr
    | expr TOK_GT expr
    | expr TOK_GE expr
    | expr TOK_AND expr
    | expr TOK_OR expr
    | expr TOK_KW_TO expr TOK_KW_STEP expr 
    ;

unary_expr 
    : postfix_expr
    | TOK_MINUS unary_expr
    | TOK_NOT unary_expr
    ;

postfix_expr 
    : primary_expr
    | postfix_expr TOK_DOT TOK_IDENT
    | postfix_expr TOK_LBRACKET expr TOK_RBRACKET 
    | postfix_expr TOK_LPAREN args_opt TOK_RPAREN
    ;

primary_expr
    : TOK_INT_LIT
    | TOK_DOUBLE_LIT
    | TOK_STRING_LIT
    | TOK_DISTANCE_LIT
    | TOK_ANGLE_LIT
    | TOK_DURATION_LIT
    | TOK_KW_TRUE
    | TOK_KW_FALSE
    | TOK_IDENT
    | TOK_LPAREN expr TOK_RPAREN
    | scoped_name
    | type TOK_LPAREN args_opt TOK_RPAREN
    | type TOK_LBRACE field_list TOK_RBRACE
    | TOK_LBRACKET expr_list_opt TOK_RBRACKET
    ;

expr_list_opt
    : %empty
    | expr_list
    ;

expr_list
    : expr
    | expr_list TOK_COMMA expr
    ;

field_list 
    : field
    | field_list TOK_COMMA field
    ;

field
    : TOK_IDENT TOK_COLON expr
    ;

scoped_name
    : type TOK_DOUBLE_COLON TOK_IDENT
    ;

args_opt
    : %empty
    | args_list
    ;

args_list
    : arg 
    | args_list TOK_COMMA arg
    ;

arg
    : expr 
    | arg_name TOK_COLON expr
    ;

arg_name
    : TOK_IDENT
    | TOK_KW_STEP
    ;

type 
    : TOK_KW_ARRAY TOK_LT type TOK_GT
    | TOK_KW_SPATIALVECTOR TOK_LT TOK_KW_FRAME TOK_DOUBLE_COLON TOK_IDENT TOK_GT
    | TOK_KW_INT
    | TOK_KW_DOUBLE
    | TOK_KW_BOOLEAN
    | TOK_KW_STRING
    | TOK_KW_VOID
    | TOK_KW_DISTANCE
    | TOK_KW_ANGLE
    | TOK_KW_DURATION
    | TOK_KW_EPOCH
    | TOK_KW_TIMEGRID
    | TOK_KW_FRAME
    | TOK_KW_ORBIT
    | TOK_KW_FOV
    | TOK_KW_SENSOR
    | TOK_KW_ATTITUDELAW
    | TOK_KW_SATELLITE
    | TOK_KW_GROUNDSTATION
    | TOK_KW_TARGET
    | TOK_KW_CONSTELLATION
    | TOK_KW_GROUNDNETWORK
    ;

%%

void yyerror(const char* s) {
    fprintf(stderr, "%d:%d: %s\n", yylloc.first_line, yylloc.first_column, s);
    vyoma_parse_errors++;
}

