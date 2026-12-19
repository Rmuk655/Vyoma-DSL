#include <algorithm>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <string>
#include <sstream>
#include <iostream>
#include <iterator>

#include <sys/stat.h>

#include "lexer/lexer.h"
#include "ast.hpp"
#include "visitor.hpp"
#include "ast_printer.hpp"
#include "semantic/sema.hpp"
#include "semantic/ast_optimizer.hpp"
#include "semantic/constant_propagation.hpp"

#ifdef VYOMA_BUILD_BACKEND
#include "mlirgen/mlirgen.h"
#include "llvm/Support/raw_ostream.h"
#include "mlir/IR/MLIRContext.h"
#include "driver/llvm_emitter.h"
#endif

using namespace vyoma;

extern ProgramNode *vyoma_ast_root;
extern int vyoma_parse_errors;
extern int yyparse();

static std::string format_double(double d)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.15g", d);
    std::string s = buf;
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

    std::printf("%-7s", pos.c_str());
    std::printf("%s%*s", name.c_str(),
                name.size() < 15 ? static_cast<int>(15 - name.size()) : 1, "");
    std::printf("%s", t.lexeme.c_str());

    std::string v = format_value(t);
    if (!v.empty())
        std::printf("    %s", v.c_str());
    std::printf("\n");
}

enum class DriverMode
{
    DumpTokens,
    ParseOnly,
    DumpAST,
    DumpTypedAST,
    DumpOptimizedAST,
    DumpConstantPropagatedAST,
    DumpCombinedOptimizedAST,
    EmitMLIR,
    EmitOptMLIR,
    EmitLLVM,
    CompileNative,
    Check
};

// Constant propagation + AST optimizer, repeated until the tree stops changing.
// Returns false (after printing the errors) when a constant Int expression
// overflows.
static bool optimize_ast(ProgramNode *vyoma_ast_root)
{
    auto &foldErrors = vyoma::semantic::ASTOptimizer::fold_errors();
    foldErrors.clear();
    vyoma::semantic::ConstantPropagation propagation;
    vyoma::semantic::ASTOptimizer optimizer;

    // Iterate until neither pass changes the AST.
    auto snapshot = [](ProgramNode *root) {
        std::ostringstream output;
        std::streambuf *previous = std::cout.rdbuf(output.rdbuf());

        ASTPrinter printer(false);
        root->accept(&printer);

        std::cout.rdbuf(previous);
        return output.str();
    };

    while (true)
    {
        const std::string before = snapshot(vyoma_ast_root);

        propagation.run(vyoma_ast_root);
        optimizer.run(vyoma_ast_root);

        if (snapshot(vyoma_ast_root) == before)
            break;
    }

    if (foldErrors.empty())
        return true;
    // Each fixed-point round folds the same expression again.
    std::sort(foldErrors.begin(), foldErrors.end(), [](const auto &a, const auto &b) {
        return a.line != b.line ? a.line < b.line : a.col < b.col;
    });
    int count = 0;
    for (std::size_t i = 0; i < foldErrors.size(); ++i)
    {
        if (i > 0 && foldErrors[i].line == foldErrors[i - 1].line &&
            foldErrors[i].col == foldErrors[i - 1].col)
            continue;
        std::fprintf(stderr, "%d:%d: error: %s\n", foldErrors[i].line, foldErrors[i].col,
                     foldErrors[i].message.c_str());
        ++count;
    }
    std::fprintf(stderr, "%d semantic error(s)\n", count);
    return false;
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: %s [--dump-tokens | --parse | --dump-ast | --dump-typed-ast | --dump-optimized-ast | --dump-constant-propagated-ast | --dump-combined-optimized-ast | --emit-mlir | --emit-opt-mlir | --emit-llvm | --check] [-o output] [--no-ast-opt] [-O0 | -O1 | -O2] [--no-domain-opts] [--parallel] [--dump-passes] [--eop file] <file.vy>\n", argv[0]);
        return 2;
    }

    DriverMode mode = DriverMode::Check; // Default mode
    const char *filepath = nullptr;
    const char *outputPath = nullptr;
    bool no_ast_opt = false;
    bool checkRequested = false;
    int optLevel = 2;
    bool domainOpts = true;
    bool parallel = false;
    bool dumpPasses = false;
    const char *eopPath = nullptr;

    // One output mode per run: two different mode flags are an error, not
    // "last flag wins".
    static const char *const modeFlags[] = {
        "--dump-tokens", "--parse", "--dump-ast", "--dump-typed-ast", "--dump-optimized-ast",
        "--dump-constant-propagated-ast", "--dump-combined-optimized-ast", "--emit-mlir",
        "--emit-opt-mlir", "--emit-llvm", "--check"};
    const char *modeFlag = nullptr;

    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (std::find(std::begin(modeFlags), std::end(modeFlags), arg) != std::end(modeFlags))
        {
            if (modeFlag && arg != modeFlag)
            {
                std::fprintf(stderr, "error: conflicting modes '%s' and '%s'\n", modeFlag, argv[i]);
                return 2;
            }
            modeFlag = argv[i];
        }
        if (arg == "--dump-tokens")
        {
            mode = DriverMode::DumpTokens;
        }
        else if (arg == "--parse")
        {
            mode = DriverMode::ParseOnly;
        }
        else if (arg == "--dump-ast")
        {
            mode = DriverMode::DumpAST;
        }
        else if (arg == "--dump-typed-ast")
        {
            mode = DriverMode::DumpTypedAST;
        }
        else if (arg == "--dump-optimized-ast")
        {
            mode = DriverMode::DumpOptimizedAST;
        }
        else if (arg == "--dump-constant-propagated-ast")
        {
            mode = DriverMode::DumpConstantPropagatedAST;
        }
        else if (arg == "--dump-combined-optimized-ast")
        {
            mode = DriverMode::DumpCombinedOptimizedAST;
        }
        else if (arg == "--emit-mlir")
        {
#ifdef VYOMA_BUILD_BACKEND
            mode = DriverMode::EmitMLIR;
#else
            std::fprintf(stderr, "error: --emit-mlir requires a backend build\n");
            return 2;
#endif
        }
        else if (arg == "--emit-opt-mlir")
        {
#ifdef VYOMA_BUILD_BACKEND
            mode = DriverMode::EmitOptMLIR;
#else
            std::fprintf(stderr, "error: --emit-opt-mlir requires a backend build\n");
            return 2;
#endif
        }
        else if (arg == "--emit-llvm")
        {
#ifdef VYOMA_BUILD_BACKEND
            mode = DriverMode::EmitLLVM;
#else
            std::fprintf(stderr, "error: --emit-llvm requires a backend build\n");
            return 2;
#endif
        }
        else if (arg == "-o")
        {
#ifndef VYOMA_BUILD_BACKEND
            std::fprintf(stderr, "error: -o requires a backend build\n");
            return 2;
#endif
            if (i + 1 >= argc)
            {
                std::fprintf(stderr, "error: -o requires an output path\n");
                return 2;
            }
            outputPath = argv[++i];
            if (outputPath[0] == '\0')
            {
                std::fprintf(stderr, "error: output path must not be empty\n");
                return 2;
            }
        }
        else if (arg == "--no-domain-opts")
        {
            domainOpts = false;
        }
        else if (arg == "--parallel")
        {
            parallel = true;
        }
        else if (arg == "-O0" || arg == "-O1" || arg == "-O2")
        {
            optLevel = arg[2] - '0';
        }
        else if (arg == "--dump-passes")
        {
            dumpPasses = true;
        }
        else if (arg == "--eop")
        {
#ifndef VYOMA_BUILD_BACKEND
            std::fprintf(stderr, "error: --eop requires a backend build\n");
            return 2;
#endif
            if (i + 1 >= argc || argv[i + 1][0] == '\0')
            {
                std::fprintf(stderr, "error: --eop requires an Earth orientation file\n");
                return 2;
            }
            eopPath = argv[++i];
        }

        else if (arg == "--no-ast-opt")
        {
            no_ast_opt = true;
        }
        else if (arg == "--check")
        {
            mode = DriverMode::Check;
            checkRequested = true;
        }
        else if (arg[0] == '-')
        {
            std::fprintf(stderr, "error: unknown flag '%s'\n", argv[i]);
            std::fprintf(stderr, "usage: %s [--dump-tokens | --parse | --dump-ast | --dump-typed-ast | --dump-optimized-ast | --dump-constant-propagated-ast | --dump-combined-optimized-ast | --emit-mlir | --emit-opt-mlir | --emit-llvm | --check] [-o output] [--no-ast-opt] [-O0 | -O1 | -O2] [--no-domain-opts] [--parallel] [--dump-passes] [--eop file] <file.vy>\n", argv[0]);
            return 2;
        }
        else
        {
            if (filepath)
            {
                std::fprintf(stderr, "error: more than one input file ('%s' and '%s')\n", filepath, argv[i]);
                return 2;
            }
            filepath = argv[i];
        }
    }

    if (outputPath && mode == DriverMode::Check && !checkRequested)
        mode = DriverMode::CompileNative;
    else if (outputPath && mode != DriverMode::EmitLLVM)
    {
        std::fprintf(stderr, "error: -o is supported with --emit-llvm or native compilation\n");
        return 2;
    }

    if (eopPath && mode != DriverMode::CompileNative)
    {
        std::fprintf(stderr, "error: --eop is supported only with native compilation (-o)\n");
        return 2;
    }

    // The pass pipeline is built only by the optimizing modes.
    if (dumpPasses && mode != DriverMode::EmitOptMLIR && mode != DriverMode::EmitLLVM &&
        mode != DriverMode::CompileNative)
    {
        std::fprintf(stderr, "error: --dump-passes needs --emit-opt-mlir, --emit-llvm or -o\n");
        return 2;
    }

    if (!filepath)
    {
        std::fprintf(stderr, "error: no input file specified\n");
        return 2;
    }

    struct stat inputStat;
    if (::stat(filepath, &inputStat) == 0 && S_ISDIR(inputStat.st_mode))
    {
        std::fprintf(stderr, "error: '%s' is a directory\n", filepath);
        return 2;
    }
    if (outputPath)
    {
        // Writing the binary over the source would destroy it.
        struct stat outputStat;
        if (std::strcmp(outputPath, filepath) == 0 ||
            (::stat(outputPath, &outputStat) == 0 && ::stat(filepath, &inputStat) == 0 &&
             outputStat.st_dev == inputStat.st_dev && outputStat.st_ino == inputStat.st_ino))
        {
            std::fprintf(stderr, "error: output path '%s' is the input file\n", outputPath);
            return 2;
        }
    }

    std::FILE *in = std::fopen(filepath, "r");
    if (!in)
    {
        std::fprintf(stderr, "error: cannot open '%s'\n", filepath);
        return 2;
    }

    lexer_open(in);

    // 1. Mode: --dump-tokens
    if (mode == DriverMode::DumpTokens)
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

    // 2. Run Parser
    int parse_result = yyparse();
    std::fclose(in);

    int lex_errors = lexer_error_count();
    if (parse_result != 0 || vyoma_parse_errors > 0 || lex_errors > 0 || vyoma_ast_root == nullptr)
    {
        if (vyoma_parse_errors > 0)
        {
            std::fprintf(stderr, "%d syntax error(s)\n", vyoma_parse_errors);
        }
        if (lex_errors > 0)
        {
            std::fprintf(stderr, "%d lexical error(s)\n", lex_errors);
        }
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 1;
    }

    // 3. Mode: --parse
    if (mode == DriverMode::ParseOnly)
    {
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

    // 4. Mode: --dump-ast
    if (mode == DriverMode::DumpAST)
    {
        ASTPrinter printer;
        vyoma_ast_root->accept(&printer);
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

    // 5. Type-check before typed output or default checking.
    vyoma::semantic::SemanticAnalyzer sema;
    bool sema_ok = sema.analyze(vyoma_ast_root);
    if (!sema_ok)
    {
        sema.diagnostics().print_all();
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 1;
    }
    if (mode == DriverMode::DumpConstantPropagatedAST)
    {
        vyoma::semantic::ConstantPropagation propagation;
        propagation.run(vyoma_ast_root);

        ASTPrinter printer(false);
        vyoma_ast_root->accept(&printer);

        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

    if (mode == DriverMode::DumpCombinedOptimizedAST)
    {
        if (!optimize_ast(vyoma_ast_root))
        {
            delete vyoma_ast_root;
            vyoma_ast_root = nullptr;
            return 1;
        }

        ASTPrinter printer(false);
        vyoma_ast_root->accept(&printer);

        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

    if (mode == DriverMode::DumpOptimizedAST)
    {
        vyoma::semantic::ASTOptimizer optimizer;
        optimizer.run(vyoma_ast_root);

        ASTPrinter printer(false);
        vyoma_ast_root->accept(&printer);

        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

    if (mode == DriverMode::DumpTypedAST)
    {
        if (!no_ast_opt && !optimize_ast(vyoma_ast_root))
        {
            delete vyoma_ast_root;
            vyoma_ast_root = nullptr;
            return 1;
        }
        ASTPrinter printer(true);
        vyoma_ast_root->accept(&printer);
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }

#ifdef VYOMA_BUILD_BACKEND
    if (mode == DriverMode::EmitMLIR || mode == DriverMode::EmitOptMLIR ||
        mode == DriverMode::EmitLLVM || mode == DriverMode::CompileNative)
    {
        if (!no_ast_opt && !optimize_ast(vyoma_ast_root))
        {
            delete vyoma_ast_root;
            vyoma_ast_root = nullptr;
            return 1;
        }

        mlir::MLIRContext context;
        auto module = vyoma::mlirgen::generate(context, vyoma_ast_root, filepath);
        if (!module)
        {
            std::fprintf(stderr, "error: failed to generate verified MLIR for '%s'\n", filepath);
            delete vyoma_ast_root;
            vyoma_ast_root = nullptr;
            return 1;
        }

        if (mode == DriverMode::EmitOptMLIR || mode == DriverMode::EmitLLVM ||
            mode == DriverMode::CompileNative)
        {
            vyoma::mlirgen::DriverOptions driverOptions;
            driverOptions.optLevel = optLevel;
            driverOptions.domainOpts = domainOpts;
            driverOptions.parallel = parallel;
            driverOptions.dumpPasses = dumpPasses;
            if (mlir::failed(vyoma::mlirgen::runDomainOptimizations(*module, driverOptions)))
            {
                std::fprintf(stderr, "error: domain optimizations failed on '%s'\n", filepath);
                delete vyoma_ast_root;
                vyoma_ast_root = nullptr;
                return 1;
            }
        }

        if (mode == DriverMode::EmitLLVM || mode == DriverMode::CompileNative)
        {
            std::string error;
            bool compileNative = mode == DriverMode::CompileNative;
            if (!vyoma::driver::emitLLVM(*module, argv[0], outputPath ? outputPath : "",
                                         compileNative, eopPath ? eopPath : "", error))
            {
                std::fprintf(stderr, "error: %s\n", error.c_str());
                delete vyoma_ast_root;
                vyoma_ast_root = nullptr;
                return 1;
            }
        }
        else
        {
            module->print(llvm::outs());
            llvm::outs() << '\n';
            llvm::outs().flush();
        }
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 0;
    }
#endif

    // Check mode: constant Int overflow is a compile-time error here too.
    if (mode == DriverMode::Check && !no_ast_opt && !optimize_ast(vyoma_ast_root))
    {
        delete vyoma_ast_root;
        vyoma_ast_root = nullptr;
        return 1;
    }

    delete vyoma_ast_root;
    vyoma_ast_root = nullptr;
    return 0;
}