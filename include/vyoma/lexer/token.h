#ifndef VYOMA_LEXER_TOKEN_H
#define VYOMA_LEXER_TOKEN_H

/* Token codes shared by the lexer, parser and tests.
 Single-character tokens ( + - * / % = < > ! ( ) { } [ ] , ; : . )
 are returned as their own ASCII value, so they have no entry here. */

enum VyomaToken {
    TOK_EOF = 0,

    /* literals & identifiers */
    TOK_INT_LIT = 258,
    TOK_DOUBLE_LIT,
    TOK_UNIT_LIT,        /* number with unit suffix: 10.0deg, 5s, 500.0km */
    TOK_STRING_LIT,
    TOK_IDENT,

    /* keywords */
    TOK_KW_SWEEP, TOK_KW_WHEN, TOK_KW_OVER, TOK_KW_IN, TOK_KW_TO, TOK_KW_STEP,
    TOK_KW_IF, TOK_KW_ELSE, TOK_KW_WHILE, TOK_KW_FOR, TOK_KW_RETURN,
    TOK_KW_TRUE, TOK_KW_FALSE,

    /* built-in type names: Int, Double, Satellite, Epoch, ... */
    TOK_TYPE_NAME,

    /* multi-character operators / punctuation */
    TOK_EQ, TOK_NEQ, TOK_LE, TOK_GE, TOK_AND, TOK_OR,
    TOK_DOUBLE_COLON,    /* ::  */
    TOK_ELLIPSIS         /* ... */
};

#endif /* VYOMA_LEXER_TOKEN_H */
