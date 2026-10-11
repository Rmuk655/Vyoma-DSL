%locations
%define parse.error verbose

%{
#include <cstdio>
#include <cstdlib>

int yylex(void);
void yyerror(const char* s);

extern int vyoma_line;
extern int vyoma_col;

int vyoma_parse_errors = 0;
%}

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
%left TOK_OR
%left TOK_AND
%left TOK_EQ TOK_NEQ
%left TOK_LT TOK_LE TOK_GT TOK_GE
%left TOK_PLUS TOK_MINUS
%left TOK_STAR TOK_SLASH TOK_PERCENT
%right UMINUS TOK_NOT

%%

/* Grammar Rules */
program
    : /* empty */
    | stmt_list
    | expr
    ;

stmt_list
    : stmt
    | stmt_list stmt
    ;

stmt
    : expr TOK_SEMI
    | TOK_SEMI
    ;

expr
    : primary_expr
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
    | TOK_MINUS expr %prec UMINUS
    | TOK_NOT expr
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
    ;

%%

void yyerror(const char* s) {
    std::fprintf(stderr, "%d:%d: %s\n", vyoma_line, vyoma_col, s);
    vyoma_parse_errors++;
}

