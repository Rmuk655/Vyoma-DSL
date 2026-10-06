#ifndef VYOMA_LEXER_TOKEN_H
#define VYOMA_LEXER_TOKEN_H

enum VyomaToken {
    TOK_EOF = 0,

    TOK_INT_LIT = 258, TOK_DOUBLE_LIT, TOK_STRING_LIT,
    TOK_DISTANCE_LIT, TOK_ANGLE_LIT, TOK_DURATION_LIT,
    TOK_IDENT,

    TOK_KW_SWEEP, TOK_KW_OVER, TOK_KW_WHEN, TOK_KW_IN, TOK_KW_TO, TOK_KW_STEP,
    TOK_KW_IF, TOK_KW_ELSE, TOK_KW_WHILE, TOK_KW_FOR, TOK_KW_RETURN,
    TOK_KW_BREAK, TOK_KW_CONTINUE, TOK_KW_TRUE, TOK_KW_FALSE,

    TOK_KW_INT, TOK_KW_DOUBLE, TOK_KW_BOOLEAN, TOK_KW_STRING, TOK_KW_VOID,
    TOK_KW_ARRAY, TOK_KW_DISTANCE, TOK_KW_ANGLE, TOK_KW_DURATION, TOK_KW_EPOCH,
    TOK_KW_TIMEGRID, TOK_KW_SPATIALVECTOR, TOK_KW_FRAME, TOK_KW_ORBIT,
    TOK_KW_FOV, TOK_KW_SENSOR, TOK_KW_ATTITUDELAW, TOK_KW_SATELLITE,
    TOK_KW_GROUNDSTATION, TOK_KW_TARGET, TOK_KW_CONSTELLATION,
    TOK_KW_GROUNDNETWORK,

    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_PERCENT,
    TOK_ASSIGN, TOK_PLUS_ASSIGN, TOK_MINUS_ASSIGN, TOK_STAR_ASSIGN, TOK_SLASH_ASSIGN,
    TOK_EQ, TOK_NEQ, TOK_LT, TOK_LE, TOK_GT, TOK_GE, TOK_AND, TOK_OR, TOK_NOT,

    TOK_DOT, TOK_DOUBLE_COLON, TOK_COLON, TOK_COMMA, TOK_SEMI,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_LBRACKET, TOK_RBRACKET
};

enum VyomaUnit {
    UNIT_M, UNIT_KM,
    UNIT_DEG, UNIT_RAD,
    UNIT_S, UNIT_MIN, UNIT_HOURS, UNIT_DAYS
};

struct VyomaUnitValue {
    double value;
    VyomaUnit unit;
};

union VyomaLVal {
    long long int_val;
    double double_val;
    char* str_val;          /* unescaped, malloc'd: caller frees */
    VyomaUnitValue unit_val;
};

extern VyomaLVal vyoma_lval;    /* value of the last token */
extern int vyoma_line;          /* position of the last token */
extern int vyoma_col;
extern int vyoma_lex_errors;

#endif
