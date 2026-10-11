// main.cpp -- fake parser / token dumper.
//   vyoma --dump-tokens file.vy
// Calls the lexer one token at a time (like the real parser will) and prints
// each token in the fixed format from the plan (section 5).
#include <cstdio>
#include <cstring>
#include <string>
#include "../../include/vyoma/lexer/lexer.h"

using namespace vyoma;

static std::string format_double(double d)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.15g", d);
    std::string s = buf;
    // always show a decimal point so 500 prints as 500.0
    if (s.find_first_of(".eEni") == std::string::npos)
        s += ".0";
    return s;
}

static std::string format_value(const Token &t)
{
    switch (t.vtype)
    {
    case Token::ValueType::Int:
        return "(" + std::to_string(t.int_value) + ")";
    case Token::ValueType::Double:
        return "(" + format_double(t.num_value) + ")";
    case Token::ValueType::Unit:
        return "(" + format_double(t.num_value) + ", " + t.unit + ")";
    default:
        return "";
    }
}

static void print_token(const Token &t)
{
    std::string pos = std::to_string(t.line) + ":" + std::to_string(t.col);
    std::string name = token_name(t.kind);

    // columns: position padded to 7, kind padded to 15 (at least one space)
    std::printf("%-7s", pos.c_str());
    std::printf("%s%*s", name.c_str(),
                name.size() < 15 ? static_cast<int>(15 - name.size()) : 1, "");
    std::printf("%s", t.lexeme.c_str());

    std::string v = format_value(t);
    if (!v.empty())
        std::printf("    %s", v.c_str());
    std::printf("\n");
}

#include "vyoma.tab.h"

extern int vyoma_parse_errors;

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: %s [--dump-tokens] <file.vy>\n", argv[0]);
        return 2;
    }

    bool dump_tokens = false;
    const char *filepath = nullptr;

    if (std::strcmp(argv[1], "--dump-tokens") == 0)
    {
        if (argc != 3)
        {
            std::fprintf(stderr, "usage: %s --dump-tokens <file.vy>\n", argv[0]);
            return 2;
        }
        dump_tokens = true;
        filepath = argv[2];
    }
    else if (std::strcmp(argv[1], "--parse") == 0)
    {
        if (argc != 3)
        {
            std::fprintf(stderr, "usage: %s --parse <file.vy>\n", argv[0]);
            return 2;
        }
        filepath = argv[2];
    }
    else if (argv[1][0] == '-')
    {
        std::fprintf(stderr, "error: unknown flag '%s'\n", argv[1]);
        std::fprintf(stderr, "usage: %s [--dump-tokens] <file.vy>\n", argv[0]);
        return 2;
    }
    else
    {
        if (argc != 2)
        {
            std::fprintf(stderr, "usage: %s <file.vy>\n", argv[0]);
            return 2;
        }
        filepath = argv[1];
    }

    std::FILE *in = std::fopen(filepath, "r");
    if (!in)
    {
        std::fprintf(stderr, "error: cannot open '%s'\n", filepath);
        return 2;
    }

    lexer_open(in);

    if (dump_tokens)
    {
        for (;;)
        {
            Token t = next_token();
            if (t.kind == 0)
                break;
            print_token(t);
        }
        std::fclose(in);

        int errors = lexer_error_count();
        if (errors > 0)
        {
            std::fprintf(stderr, "%d lexical error(s)\n", errors);
            return 1;
        }
        return 0;
    }

    int parse_result = yyparse();
    std::fclose(in);

    int lex_errors = lexer_error_count();
    if (parse_result != 0 || vyoma_parse_errors > 0 || lex_errors > 0)
    {
        if (vyoma_parse_errors > 0)
        {
            std::fprintf(stderr, "%d syntax error(s)\n", vyoma_parse_errors);
        }
        if (lex_errors > 0)
        {
            std::fprintf(stderr, "%d lexical error(s)\n", lex_errors);
        }
        return 1;
    }
    return 0;
}