/* Vyoma lexer (Flex), plan in docs/archive/lexer-plan.md */

%{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <errno.h>
#include <stdarg.h>
#include <string>
#include "lexer/token.h"

VyomaLVal vyoma_lval;
int vyoma_line = 1;
int vyoma_col = 1;
int vyoma_lex_errors = 0;

static int yycol = 1;
static int comment_line = 0, comment_col = 0;

#define YY_USER_ACTION \
    vyoma_line = yylineno; \
    vyoma_col = yycol; \
    yylloc.first_line = vyoma_line; \
    yylloc.first_column = vyoma_col; \
    yylloc.last_line = yylineno; \
    yylloc.last_column = yycol + (yyleng > 0 ? yyleng - 1 : 0); \
    yycol += yyleng;

static void lex_error(int line, int col, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%d:%d: ", line, col);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    vyoma_lex_errors++;
}

/* add a unit here (+ enum in token.h) */
struct UnitInfo { const char* name; VyomaUnit unit; int token; };
static const UnitInfo kUnits[] = {
    {"m",     UNIT_M,     TOK_DISTANCE_LIT},
    {"km",    UNIT_KM,    TOK_DISTANCE_LIT},
    {"deg",   UNIT_DEG,   TOK_ANGLE_LIT},
    {"rad",   UNIT_RAD,   TOK_ANGLE_LIT},
    {"s",     UNIT_S,     TOK_DURATION_LIT},
    {"min",   UNIT_MIN,   TOK_DURATION_LIT},
    {"hours", UNIT_HOURS, TOK_DURATION_LIT},
    {"days",  UNIT_DAYS,  TOK_DURATION_LIT},
};
static const UnitInfo* find_unit(const char* s) {
    for (const UnitInfo& u : kUnits)
        if (strcmp(u.name, s) == 0) return &u;
    return nullptr;
}

static int number_len(const char* s) {
    int i = 0;
    while (isdigit((unsigned char)s[i])) i++;
    if (s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
        i++;
        while (isdigit((unsigned char)s[i])) i++;
    }
    if (s[i] == 'e' || s[i] == 'E') {
        int j = i + 1;

        if (s[j] == '+' || s[j] == '-')
            j++;

        if (isdigit((unsigned char)s[j])) {
            while (isdigit((unsigned char)s[j])) j++;
            i = j;
        }
    }
    return i;
}
%}

%option noyywrap nounput noinput yylineno
%x COMMENT

DIGIT   [0-9]
LETTER  [A-Za-z]
ID      {LETTER}({LETTER}|{DIGIT}|_)*
EXP     [eE][+-]?{DIGIT}+
NUMBER  {DOUBLE}|{DIGIT}+
DOUBLE  ({DIGIT}+\.{DIGIT}+({EXP})?)|({DIGIT}+{EXP})

%%

<INITIAL><<EOF>>    { vyoma_line = yylineno; vyoma_col = yycol;
                    yylloc.first_line = yylloc.last_line = vyoma_line;
                    yylloc.first_column = yylloc.last_column = vyoma_col;
                    yyterminate(); }
^\xEF\xBB\xBF       { if (yylineno == 1) { yycol = 1; } else { lex_error(vyoma_line, vyoma_col, "unexpected byte-order mark"); } }
[ \t\r]+            { }
\n                  { yycol = 1; }
"//".*              { }
"/*"                { comment_line = vyoma_line; comment_col = vyoma_col; BEGIN(COMMENT); }
<COMMENT>{
    "*/"            { BEGIN(INITIAL); }
    \n              { yycol = 1; }
    [^*\n]+         { }
    "*"             { }
    <<EOF>>         { lex_error(comment_line, comment_col, "unterminated block comment");
                      BEGIN(INITIAL); yyterminate(); }
}

"sweep"             { return TOK_KW_SWEEP; }
"over"              { return TOK_KW_OVER; }
"when"              { return TOK_KW_WHEN; }
"in"                { return TOK_KW_IN; }
"to"                { return TOK_KW_TO; }
"step"              { return TOK_KW_STEP; }
"true"              { return TOK_KW_TRUE; }
"false"             { return TOK_KW_FALSE; }

"Int"               { return TOK_KW_INT; }
"Double"            { return TOK_KW_DOUBLE; }
"Void"              { return TOK_KW_VOID; }
"Boolean"           { return TOK_KW_BOOLEAN; }
"String"            { return TOK_KW_STRING; }
"Array"             { return TOK_KW_ARRAY; }
"Distance"          { return TOK_KW_DISTANCE; }
"Angle"             { return TOK_KW_ANGLE; }
"Duration"          { return TOK_KW_DURATION; }
"Epoch"             { return TOK_KW_EPOCH; }
"TimeGrid"          { return TOK_KW_TIMEGRID; }
"SpatialVector"     { return TOK_KW_SPATIALVECTOR; }
"Frame"             { return TOK_KW_FRAME; }
"Orbit"             { return TOK_KW_ORBIT; }
"FOV"               { return TOK_KW_FOV; }
"Sensor"            { return TOK_KW_SENSOR; }
"AttitudeLaw"       { return TOK_KW_ATTITUDELAW; }
"Satellite"         { return TOK_KW_SATELLITE; }
"GroundStation"     { return TOK_KW_GROUNDSTATION; }
"Target"            { return TOK_KW_TARGET; }
"Constellation"     { return TOK_KW_CONSTELLATION; }
"GroundNetwork"     { return TOK_KW_GROUNDNETWORK; }

 /* DOUBLE before the unit rule: "1.5e3" ties with 1.5 + suffix "e3" */
{DOUBLE}    {
        errno = 0;
        double v = strtod(yytext, nullptr);
        if (isinf(v)) {
            lex_error(vyoma_line, vyoma_col, "number out of range '%s'", yytext);
            // Placeholder token, as for an out-of-range Int: no follow-on syntax error.
            vyoma_lval.double_val = 0.0;
            return TOK_DOUBLE_LIT;
        } else {
            vyoma_lval.double_val = v;
            return TOK_DOUBLE_LIT;
        }
    }

{NUMBER}[A-Za-z_][A-Za-z0-9_]*  {
        int n = number_len(yytext);
        double v = strtod(std::string(yytext, n).c_str(), nullptr);
        const char* suffix = yytext + n;
        const UnitInfo* u = find_unit(suffix);
        if (!u) {
            lex_error(vyoma_line, vyoma_col, "unknown unit '%s'", suffix);
            // Placeholder: the bare number.
            vyoma_lval.double_val = isinf(v) ? 0.0 : v;
            return TOK_DOUBLE_LIT;
        } else {
            if (isinf(v)) {
                lex_error(vyoma_line, vyoma_col, "number out of range '%s'", yytext);
                v = 0.0;
            }
            vyoma_lval.unit_val.value = v;
            vyoma_lval.unit_val.unit  = u->unit;
            return u->token;
        }
    }
{DIGIT}+            {
        errno = 0;
        long long v = strtoll(yytext, nullptr, 10);
        if (errno == ERANGE) {
            lex_error(vyoma_line, vyoma_col, "integer out of range '%s'", yytext);
            // Hand the parser a placeholder so no extra syntax error follows.
            vyoma_lval.int_val = 0;
            return TOK_INT_LIT;
        } else {
            vyoma_lval.int_val = v;
            return TOK_INT_LIT;
        }
    }

\"([^\"\\\n]|\\.)*\"  {
        std::string out;
        for (int i = 1; i < yyleng - 1; i++) {
            char c = yytext[i];
            if (c != '\\') { out += c; continue; }
            char e = yytext[++i];
            switch (e) {
                case '"':  out += '"';  break;
                case '\\': out += '\\'; break;
                case 'n':  out += '\n'; break;
                case 't':  out += '\t'; break;
                default:
                    lex_error(vyoma_line, vyoma_col + i - 1, "bad escape '\\%c' in string", e);
            }
        }
        // After a bad escape the string is still a (placeholder) token.
        char* p = (char*)malloc(out.size() + 1);
        memcpy(p, out.c_str(), out.size() + 1);
        vyoma_lval.str_val = p;
        return TOK_STRING_LIT;
    }
\"([^\"\\\n]|\\.)*\\?  {
        lex_error(vyoma_line, vyoma_col, "unterminated string");
        vyoma_lval.str_val = strdup("");
        return TOK_STRING_LIT;
    }

{ID}                { vyoma_lval.str_val = strdup(yytext); return TOK_IDENT; }

"+="                { return TOK_PLUS_ASSIGN; }
"-="                { return TOK_MINUS_ASSIGN; }
"*="                { return TOK_STAR_ASSIGN; }
"/="                { return TOK_SLASH_ASSIGN; }
"=="                { return TOK_EQ; }
"!="                { return TOK_NEQ; }
"<="                { return TOK_LE; }
">="                { return TOK_GE; }
"&&"                { return TOK_AND; }
"||"                { return TOK_OR; }
"+"                 { return TOK_PLUS; }
"-"                 { return TOK_MINUS; }
"*"                 { return TOK_STAR; }
"/"                 { return TOK_SLASH; }
"%"                 { return TOK_PERCENT; }
"="                 { return TOK_ASSIGN; }
"<"                 { return TOK_LT; }
">"                 { return TOK_GT; }
"!"                 { return TOK_NOT; }

"::"                { return TOK_DOUBLE_COLON; }
":"                 { return TOK_COLON; }
"."                 { return TOK_DOT; }
","                 { return TOK_COMMA; }
";"                 { return TOK_SEMI; }
"("                 { return TOK_LPAREN; }
")"                 { return TOK_RPAREN; }
"{"                 { return TOK_LBRACE; }
"}"                 { return TOK_RBRACE; }
"["                 { return TOK_LBRACKET; }
"]"                 { return TOK_RBRACKET; }

[\xC2-\xF4][\x80-\xBF]{1,3}  { lex_error(vyoma_line, vyoma_col, "unknown character '%s'", yytext); }
.                   { lex_error(vyoma_line, vyoma_col, "unknown character '%s'", yytext); }

%%
