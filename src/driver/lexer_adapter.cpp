// lexer_adapter.cpp -- connects the driver to the flex lexer (src/lexer/lexer.l).
// Replaces stub_lexer.cpp. Build with g++ and -Iinclude.
//
// Job: call yylex(), read the lexer's globals right after it returns
// (vyoma_line / vyoma_col / vyoma_lval / yytext), pack them into one Token,
// and turn the token number into a readable name for printing.
#include <cstdio>
#include <cstdlib>
#include "vyoma/lexer/lexer.h"
#include "vyoma/lexer/token.h"

using namespace vyoma;
using namespace std;

// provided by the flex-generated lexer
extern int yylex();
extern char *yytext;
extern FILE *yyin;

namespace vyoma
{

    static const char *unit_name(VyomaUnit u)
    {
        switch (u)
        {
        case UNIT_M:
            return "m";
        case UNIT_KM:
            return "km";
        case UNIT_DEG:
            return "deg";
        case UNIT_RAD:
            return "rad";
        case UNIT_S:
            return "s";
        case UNIT_MIN:
            return "min";
        case UNIT_HOURS:
            return "hours";
        case UNIT_DAYS:
            return "days";
        }
        return "?";
    }

    void lexer_open(FILE *in) { yyin = in; }

    Token next_token()
    {
        // Lexical errors are printed inside yylex() and produce no token,
        // so one call gives either the next good token or end of file.
        int k = yylex();

        Token t;
        t.kind = k;
        if (k == TOK_EOF)
            return t;

        t.lexeme = yytext;
        t.line = vyoma_line;
        t.col = vyoma_col;

        // vyoma_lval only holds a meaningful value for these kinds
        switch (k)
        {
        case TOK_INT_LIT:
            t.vtype = Token::ValueType::Int;
            t.int_value = vyoma_lval.int_val;
            break;
        case TOK_DOUBLE_LIT:
            t.vtype = Token::ValueType::Double;
            t.num_value = vyoma_lval.double_val;
            break;
        case TOK_DISTANCE_LIT:
        case TOK_ANGLE_LIT:
        case TOK_DURATION_LIT:
            t.vtype = Token::ValueType::Unit;
            t.num_value = vyoma_lval.unit_val.value;
            t.unit = unit_name(vyoma_lval.unit_val.unit);
            break;
        case TOK_STRING_LIT:
            // the lexer malloc'd the unescaped text; the dump doesn't print it, so free it
            free(vyoma_lval.str_val);
            vyoma_lval.str_val = nullptr;
            break;
        case TOK_IDENT:
            free(vyoma_lval.str_val);
            vyoma_lval.str_val = nullptr;
            break;
        default:
            break;
        }
        return t;
    }

    const char *token_name(int k)
    {
        switch (k)
        {
        case TOK_INT_LIT:
            return "INT_LIT";
        case TOK_DOUBLE_LIT:
            return "DOUBLE_LIT";
        case TOK_STRING_LIT:
            return "STRING_LIT";
        case TOK_DISTANCE_LIT:
            return "DISTANCE_LIT";
        case TOK_ANGLE_LIT:
            return "ANGLE_LIT";
        case TOK_DURATION_LIT:
            return "DURATION_LIT";
        case TOK_IDENT:
            return "IDENT";

        case TOK_KW_SWEEP:
            return "KW_SWEEP";
        case TOK_KW_OVER:
            return "KW_OVER";
        case TOK_KW_WHEN:
            return "KW_WHEN";
        case TOK_KW_IN:
            return "KW_IN";
        case TOK_KW_TO:
            return "KW_TO";
        case TOK_KW_STEP:
            return "KW_STEP";
        case TOK_KW_IF:
            return "KW_IF";
        case TOK_KW_ELSE:
            return "KW_ELSE";
        case TOK_KW_WHILE:
            return "KW_WHILE";
        case TOK_KW_FOR:
            return "KW_FOR";
        case TOK_KW_RETURN:
            return "KW_RETURN";
        case TOK_KW_BREAK:
            return "KW_BREAK";
        case TOK_KW_CONTINUE:
            return "KW_CONTINUE";
        case TOK_KW_TRUE:
            return "KW_TRUE";
        case TOK_KW_FALSE:
            return "KW_FALSE";

        case TOK_KW_INT:
            return "KW_INT";
        case TOK_KW_DOUBLE:
            return "KW_DOUBLE";
        case TOK_KW_BOOLEAN:
            return "KW_BOOLEAN";
        case TOK_KW_STRING:
            return "KW_STRING";
        case TOK_KW_VOID:
            return "KW_VOID";
        case TOK_KW_ARRAY:
            return "KW_ARRAY";
        case TOK_KW_DISTANCE:
            return "KW_DISTANCE";
        case TOK_KW_ANGLE:
            return "KW_ANGLE";
        case TOK_KW_DURATION:
            return "KW_DURATION";
        case TOK_KW_EPOCH:
            return "KW_EPOCH";
        case TOK_KW_TIMEGRID:
            return "KW_TIMEGRID";
        case TOK_KW_SPATIALVECTOR:
            return "KW_SPATIALVECTOR";
        case TOK_KW_FRAME:
            return "KW_FRAME";
        case TOK_KW_ORBIT:
            return "KW_ORBIT";
        case TOK_KW_FOV:
            return "KW_FOV";
        case TOK_KW_SENSOR:
            return "KW_SENSOR";
        case TOK_KW_ATTITUDELAW:
            return "KW_ATTITUDELAW";
        case TOK_KW_SATELLITE:
            return "KW_SATELLITE";
        case TOK_KW_GROUNDSTATION:
            return "KW_GROUNDSTATION";
        case TOK_KW_TARGET:
            return "KW_TARGET";
        case TOK_KW_CONSTELLATION:
            return "KW_CONSTELLATION";
        case TOK_KW_GROUNDNETWORK:
            return "KW_GROUNDNETWORK";

        case TOK_PLUS:
            return "PLUS";
        case TOK_MINUS:
            return "MINUS";
        case TOK_STAR:
            return "STAR";
        case TOK_SLASH:
            return "SLASH";
        case TOK_PERCENT:
            return "PERCENT";
        case TOK_ASSIGN:
            return "ASSIGN";
        case TOK_PLUS_ASSIGN:
            return "PLUS_ASSIGN";
        case TOK_MINUS_ASSIGN:
            return "MINUS_ASSIGN";
        case TOK_STAR_ASSIGN:
            return "STAR_ASSIGN";
        case TOK_SLASH_ASSIGN:
            return "SLASH_ASSIGN";
        case TOK_EQ:
            return "EQ";
        case TOK_NEQ:
            return "NEQ";
        case TOK_LT:
            return "LT";
        case TOK_LE:
            return "LE";
        case TOK_GT:
            return "GT";
        case TOK_GE:
            return "GE";
        case TOK_AND:
            return "AND";
        case TOK_OR:
            return "OR";
        case TOK_NOT:
            return "NOT";

        case TOK_DOT:
            return "DOT";
        case TOK_DOUBLE_COLON:
            return "DOUBLE_COLON";
        case TOK_COLON:
            return "COLON";
        case TOK_COMMA:
            return "COMMA";
        case TOK_SEMI:
            return "SEMI";
        case TOK_LPAREN:
            return "LPAREN";
        case TOK_RPAREN:
            return "RPAREN";
        case TOK_LBRACE:
            return "LBRACE";
        case TOK_RBRACE:
            return "RBRACE";
        case TOK_LBRACKET:
            return "LBRACKET";
        case TOK_RBRACKET:
            return "RBRACKET";
        default:
            return "UNKNOWN";
        }
    }

    int lexer_error_count() { return vyoma_lex_errors; }

} // namespace vyoma