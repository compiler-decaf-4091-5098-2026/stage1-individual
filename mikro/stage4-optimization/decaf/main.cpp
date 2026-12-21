#include "decaf.h"
#include "ir.h"
#include "codegen.h"
#include "cfg.h"
#include "opt.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void usage(const char* argv0) {
    std::cerr
        << "usage: " << argv0 << " [options] <file.decaf>\n"
        << "options:\n"
        << "  -t, --stage <scan|parse|sema|ir|cfg|opt|asm>  stop after the given stage\n"
        << "      --tokens                          same as '-t scan'\n"
        << "  -O                                optimize the IR before the requested stage\n"
        << "  -S                                emit x86-64 assembly\n"
        << "  -o <file>                         output file for assembly ('-' = stdout)\n"
        << "  -h, --help                        show this help\n"
        << "\n"
        << "Without -o, '-S' writes <input>.s and '-t asm' prints the assembly.\n"
        << "'-t opt' always runs the optimizer and prints its statistics.\n";
}

std::string defaultAssemblyName(const std::string& input) {
    size_t slash = input.find_last_of("/\\");
    size_t dot = input.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return input + ".s";
    }
    return input.substr(0, dot) + ".s";
}

}  // namespace

int main(int argc, char** argv) {
    std::string fileName;
    std::string stage = "sema";
    std::string outputFile;
    bool assemblyToFile = false;
    bool optimize = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            usage(argv[0]);
            return 0;
        }
        if (arg == "--tokens") {
            stage = "scan";
        } else if (arg == "-O" || arg == "-O1" || arg == "-O2") {
            optimize = true;
        } else if (arg == "-O0") {
            optimize = false;
        } else if (arg == "-S") {
            stage = "asm";
            assemblyToFile = true;
        } else if (arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "error: missing value for -o\n";
                return 2;
            }
            outputFile = argv[++i];
        } else if (arg == "-t" || arg == "--stage") {
            if (i + 1 >= argc) {
                std::cerr << "error: missing value for " << arg << "\n";
                usage(argv[0]);
                return 2;
            }
            stage = argv[++i];
            if (stage != "scan" && stage != "parse" && stage != "sema" && stage != "ir" &&
                stage != "cfg" && stage != "asm" && stage != "opt") {
                std::cerr << "error: unknown stage '" << stage << "'\n";
                usage(argv[0]);
                return 2;
            }
        } else if (arg.size() > 1 && arg[0] == '-') {
            std::cerr << "error: unknown option '" << arg << "'\n";
            usage(argv[0]);
            return 2;
        } else if (fileName.empty()) {
            fileName = arg;
        } else {
            std::cerr << "error: more than one input file given\n";
            return 2;
        }
    }

    if (fileName.empty()) {
        usage(argv[0]);
        return 2;
    }

    std::ifstream in(fileName, std::ios::binary);
    if (!in) {
        std::cerr << "error: cannot open " << fileName << "\n";
        return 2;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string source = buffer.str();

    DiagnosticSink diags(fileName);

    Lexer lexer(source, diags);
    std::vector<Token> tokens = lexer.tokenize();

    if (stage == "scan") {
        for (const auto& t : tokens) {
            std::cout << tokenTypeName(t.type) << " '" << t.lexeme << "' @"
                      << t.line << ":" << t.col << "\n";
        }
        diags.print(std::cerr);
        return diags.hasErrors() ? 1 : 0;
    }

    Parser parser(std::move(tokens), diags);
    Program program = parser.parse();

    if (stage == "parse") {
        dumpProgram(program, std::cout);
        diags.print(std::cerr);
        return diags.hasErrors() ? 1 : 0;
    }

    if (diags.hasErrors()) {
        diags.print(std::cerr);
        return 1;
    }

    SemanticAnalyzer sema(program, diags);
    IrProgram ir = sema.analyze();

    if (diags.hasErrors()) {
        diags.print(std::cerr);
        return 1;
    }

    if (optimize || stage == "opt") {
        Optimizer optimizer(ir);
        OptimizationStats stats = optimizer.run();
        if (stage == "opt") {
            std::cout << "=== OPT ===\n"
                      << "folded constants: " << stats.foldedConstants << "\n"
                      << "simplified conditions: " << stats.simplifiedConditions << "\n"
                      << "removed statements: " << stats.removedStatements << "\n\n";
        }
    }

    if (stage == "opt" || stage == "ir") {
        dumpIr(ir, std::cout);
        return 0;
    }

    if (stage == "cfg") {
        dumpCfg(ir, std::cout);
        return 0;
    }

    if (stage == "asm") {
        std::ostringstream assembly;
        CodeGenerator generator(ir);
        generator.generate(assembly);
        const std::string text = assembly.str();

        if (outputFile == "-") {
            std::cout << text;
            return 0;
        }
        if (outputFile.empty() && !assemblyToFile) {
            std::cout << text;  // '-t asm' without -o prints to stdout
            return 0;
        }
        const std::string target = outputFile.empty() ? defaultAssemblyName(fileName) : outputFile;
        std::ofstream out(target, std::ios::binary);
        if (!out) {
            std::cerr << "error: cannot write " << target << "\n";
            return 2;
        }
        out << text;
        if (!out) {
            std::cerr << "error: failed while writing " << target << "\n";
            return 2;
        }
        return 0;
    }

    return 0;
}
