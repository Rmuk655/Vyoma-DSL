#ifndef VYOMA_LEXER_TOKEN_H
#define VYOMA_LEXER_TOKEN_H

#include "vyoma.tab.h"

#ifndef TOK_EOF
#define TOK_EOF 0
#endif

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
    char* str_val; /* owned by the lexer; valid until the next IDENT/STRING token. Copy it if you need it later */
    VyomaUnitValue unit_val;
};

extern VyomaLVal vyoma_lval;    /* value of the last token */
extern int vyoma_line;          /* position of the last token */
extern int vyoma_col;
extern int vyoma_lex_errors;

#endif
