// Lexer.h -- the small interface the driver (fake parser) uses.
// A real parser will call the lexer the same way: ask for one token at a time.
#pragma once
#include <cstdio>
#include "vyoma/lexer/tokeninfo.h"

namespace vyoma
{

    // Start lexing the given open file.
    void lexer_open(std::FILE *in);

    // Return the next token. At end of file return a Token with kind == 0.
    // Lexical errors are printed by the lexer to stderr as "line:col: message",
    // counted, and skipped (no token is returned for them).
    Token next_token();

    // Name of a token kind, e.g. "DISTANCE_LIT". Used only for printing.
    const char *token_name(int kind);

    // Number of lexical errors reported so far.
    int lexer_error_count();

} // namespace vyoma