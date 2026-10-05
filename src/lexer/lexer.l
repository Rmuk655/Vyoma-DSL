%{
#include <stdio.h>

#include "include/vyoma/lexer/token.h"

int  yycol = 1;           /* current column */
int  lex_errors = 0;
static int comment_start_line = 0;

/* Called automatically before every rule action: tracks columns */
#define YY_USER_ACTION  yylloc_col = yycol; yycol += yyleng;
int yylloc_col = 1;

static void lex_error(const char* msg, const char* text) {
    fprintf(stderr, "Lexical error at line %d, col %d: %s '%s'\n", yylineno, yylloc_col, msg, text);
    lex_errors++;
}
%}

%option noyywrap nounput noinput
%option yylineno
%x COMMENT

DIGIT   [0-9]
ALPHA   [A-Za-z_]
ID      {ALPHA}({ALPHA}|{DIGIT})*
NUM     {DIGIT}+(\.{DIGIT}+)?
UNIT    (km|m|deg|rad|s|min|hours|days)

%%

/* whitespace & comments */
[ \t\r]+            { /* skip */ }
\n                  { yycol = 1; }
"//".*              { /* line comment */ }
"/*"                { comment_start_line = yylineno; BEGIN(COMMENT); }
<COMMENT>{
    "*/"            { BEGIN(INITIAL); }
    \n              { yycol = 1; }
    [^*\n]+         { /* skip */ }
    "*"             { /* skip */ }
    <<EOF>>         { fprintf(stderr, "Lexical error: unterminated block comment starting at line %d\n",
                              comment_start_line);
                      lex_errors++; BEGIN(INITIAL); return TOK_EOF; }
}

/* keywords */
"sweep"             { return TOK_KW_SWEEP; }
"when"              { return TOK_KW_WHEN; }
"over"              { return TOK_KW_OVER; }
"in"                { return TOK_KW_IN; }
"to"                { return TOK_KW_TO; }
"step"              { return TOK_KW_STEP; }
"if"                { return TOK_KW_IF; }
"else"              { return TOK_KW_ELSE; }
"while"             { return TOK_KW_WHILE; }
"for"               { return TOK_KW_FOR; }
"return"            { return TOK_KW_RETURN; }
"true"              { return TOK_KW_TRUE; }
"false"             { return TOK_KW_FALSE; }

/* built-in type names */
"Int"|"Double"|"Boolean"|"Bool"|"String"|"Void"|"Array"|"Distance"|"Angle"|"Duration"|"Epoch"|"TimeGrid"|"Satellite"|"GroundStation"|"Target"|"Constellation"|"GroundNetwork"|"SpatialVector"|"Orbit"|"FOV"|"Sensor"|"AttitudeLaw"|"Frame" { return TOK_TYPE_NAME; }

/* numbers & unit literals */
/* Unit rule comes first so "5s" ties with the error rule and wins. */
{NUM}{UNIT}         { return TOK_UNIT_LIT; }
{NUM}{ALPHA}+       { lex_error("invalid unit suffix in", yytext); }
{DIGIT}+\.{DIGIT}+  { return TOK_DOUBLE_LIT; }
{DIGIT}+            { return TOK_INT_LIT; }

 /* strings */
\"([^\"\\\n]|\\.)*\"  { return TOK_STRING_LIT; }
\"([^\"\\\n]|\\.)*    { lex_error("unterminated string", yytext); }

/* identifiers */
{ID}                { return TOK_IDENT; }

/* multi-character operators */
"..."               { return TOK_ELLIPSIS; }
"::"                { return TOK_DOUBLE_COLON; }
"=="                { return TOK_EQ; }
"!="                { return TOK_NEQ; }
"<="                { return TOK_LE; }
">="                { return TOK_GE; }
"&&"                { return TOK_AND; }
"||"                { return TOK_OR; }

/* single-character tokens */
[+\-*/%=<>!(){}\[\],;:.]   { return yytext[0]; }

/* anything else */
.                   { lex_error("unexpected character", yytext); }

%%
