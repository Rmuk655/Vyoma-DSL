// Back end of the driver: writes the optimized vyoma MLIR to a temporary file,
// lowers it with vyoma-opt, translates it to LLVM IR with mlir-translate and,
// for a native build, links it with the C runtime using clang.

#include "driver/llvm_emitter.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/Program.h"

// Tool paths are set by CMake; these defaults are only fallbacks.
#ifndef VYOMA_MLIR_TRANSLATE_EXECUTABLE
#define VYOMA_MLIR_TRANSLATE_EXECUTABLE "mlir-translate"
#endif

#ifndef VYOMA_CLANG_EXECUTABLE
#define VYOMA_CLANG_EXECUTABLE "clang"
#endif

#ifndef VYOMA_RUNTIME_SOURCE
#define VYOMA_RUNTIME_SOURCE "runtime/vyoma_rt.c"
#endif

namespace vyoma::driver {
namespace {

// Unique scratch directory, deleted with its contents on destruction.
class TemporaryDirectory {
public:
    TemporaryDirectory()
    {
        llvm::SmallString<128> directory;
        std::error_code error =
            llvm::sys::fs::createUniqueDirectory("vyoma-stage3", directory);
        if (error)
            return;
        path = directory.c_str();
    }

    ~TemporaryDirectory()
    {
        if (!path.empty())
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    }

    explicit operator bool() const { return !path.empty(); }

    std::filesystem::path path;
};

// Prefer a tool in the driver's own directory; otherwise return the bare name.
std::string findTool(const char *name, const char *driverPath)
{
    std::error_code error;
    std::filesystem::path driver = std::filesystem::absolute(driverPath, error);
    if (!error)
    {
        std::filesystem::path sibling = driver.parent_path() / name;
#ifdef _WIN32
        sibling += ".exe";
#endif
        if (std::filesystem::is_regular_file(sibling, error))
            return sibling.string();
    }

    return name;
}

// Run a program and wait; returns its exit code and sets `error` on failure.
int runTool(const std::string &program, const std::vector<std::string> &arguments,
            std::string &error)
{
    llvm::SmallVector<llvm::StringRef, 8> args;
    args.push_back(program);
    for (const std::string &argument : arguments)
        args.push_back(argument);

    std::string toolError;
    int result = llvm::sys::ExecuteAndWait(program, args, std::nullopt, {}, 0, 0,
                                            &toolError);
    if (result != 0)
    {
        error = toolError.empty() ? "tool failed: " + program : toolError;
        return result;
    }
    return 0;
}

// Print the module as MLIR text to `path`.
bool writeModule(mlir::ModuleOp module, const std::filesystem::path &path,
                 std::string &error)
{
    std::error_code streamError;
    llvm::raw_fd_ostream output(path.string(), streamError, llvm::sys::fs::OF_Text);
    if (streamError)
    {
        error = "cannot create temporary MLIR file: " + streamError.message();
        return false;
    }

    // Keep the .vy locations: vyoma-opt re-parses this file, and the runtime
    // error messages take their line/col from these locations.
    module.print(output, mlir::OpPrintingFlags().enableDebugInfo());
    output << '\n';
    output.flush();
    if (output.has_error())
    {
        error = "cannot write temporary MLIR file";
        return false;
    }
    return true;
}

}

bool emitLLVM(mlir::ModuleOp module, const char *driverPath,
              const std::string &outputPath, bool compileNative,
              const std::string &eopPath,
              std::string &error)
{
    const std::string optimizer = findTool("vyoma-opt", driverPath);
    if (optimizer.empty())
    {
        error = "cannot find vyoma-opt beside the driver or on PATH";
        return false;
    }

    TemporaryDirectory temporary;
    if (!temporary)
    {
        error = "cannot create a temporary directory";
        return false;
    }

    const auto input = temporary.path / "input.mlir";
    const auto llvmDialect = temporary.path / "llvm.mlir";
    const auto llvmIR = temporary.path / "output.ll";
    if (!writeModule(module, input, error))
        return false;

    // vyoma dialect -> loops -> std dialects -> LLVM dialect.
    if (runTool(optimizer,
                {"--convert-vyoma-sweep-to-loops", "--convert-vyoma-to-std",
                 "--convert-standard-to-llvm", input.string(), "-o",
                 llvmDialect.string()}, error) != 0)
        return false;

    const std::string translator = VYOMA_MLIR_TRANSLATE_EXECUTABLE;
    // LLVM IR goes to the temp file for a native build, to the output file
    // if one was given, and to stdout otherwise.
    std::vector<std::string> translateArgs{"--mlir-to-llvmir", llvmDialect.string()};
    if (compileNative || !outputPath.empty())
    {
        const std::string &destination = compileNative ? llvmIR.string() : outputPath;
        translateArgs.insert(translateArgs.end(), {"-o", destination});
    }
    if (runTool(translator, translateArgs, error) != 0)
        return false;

    if (!compileNative)
        return true;

    // Generated code exports vyoma_main; a tiny C main() calls it.
    const auto wrapper = temporary.path / "main.c";
    std::ofstream wrapperFile(wrapper);
    if (!wrapperFile)
    {
        error = "cannot create temporary C entry point";
        return false;
    }
    if (eopPath.empty())
    {
        wrapperFile << "extern int vyoma_main(void);\n"
                       "int main(void) { return vyoma_main(); }\n";
    }
    else
    {
        // --eop: the program loads this Earth orientation file on first use.
        std::string literal;
        for (char c : std::filesystem::absolute(eopPath).string())
        {
            if (c == '\\' || c == '"')
                literal += '\\';
            literal += c;
        }
        wrapperFile << "extern int vyoma_main(void);\n"
                       "extern void vy_eop_set_path(const char *);\n"
                       "int main(void) { vy_eop_set_path(\""
                    << literal << "\"); return vyoma_main(); }\n";
    }
    wrapperFile.close();
    if (!wrapperFile)
    {
        error = "cannot write temporary C entry point";
        return false;
    }

    const std::string clang = VYOMA_CLANG_EXECUTABLE;
    if (runTool(clang,
                {"-O2", llvmIR.string(), VYOMA_RUNTIME_SOURCE, wrapper.string(),
                 "-lm", "-o", outputPath}, error) != 0)
        return false;
    return true;
}

}
