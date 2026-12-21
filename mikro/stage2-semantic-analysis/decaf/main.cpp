#include "decaf.h"
#include "ir.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void usage(const char* argv0) {
    std::cerr
        << "usage: " << argv0 << " [options] <file.decaf>\n"
        << "options:\n"
        << "  -t, --stage <scan|parse|sema|ir>  stop after the given stage (default: sema)\n"
        << "      --tokens                      same as '-t scan'\n"
        << "  -h, --help                        show this help\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string fileName;
    std::string stage = "sema";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            usage(argv[0]);
            return 0;
        }
        if (arg == "--tokens") {
            stage = "scan";
        } else if (arg == "-t" || arg == "--stage") {
            if (i + 1 >= argc) {
                std::cerr << "error: missing value for " << arg << "\n";
                usage(argv[0]);
                return 2;
            }
            stage = argv[++i];
            if (stage != "scan" && stage != "parse" && stage != "sema" && stage != "ir") {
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

    // A syntactically broken file cannot be analyzed reliably: report the
    // syntax errors and stop instead of piling up meaningless semantic errors.
    if (diags.hasErrors()) {
        diags.print(std::cerr);
        return 1;
    }

    SemanticAnalyzer sema(program, diags);
    IrProgram ir = sema.analyze();

    if (stage == "ir") dumpIr(ir, std::cout);

    diags.print(std::cerr);
    return diags.hasErrors() ? 1 : 0;
}
