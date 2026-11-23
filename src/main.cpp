#include "parser.hpp"

#include <cstddef>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

void printDiagnostic(const std::string& file, const Diagnostic& diagnostic) {
    std::cerr << formatDiagnostic(file, diagnostic) << '\n';
    std::cerr.flush();
}

void printToken(std::ostream& out, const Token& token) {
    out << token.line << ' ';
    if (!token.kind.empty()) out << token.kind << ' ';
    out << token.text << '\n';
    out.flush();
}

void writeScanOutput(std::ostream& out, const std::string& file, const ScanResult& result) {
    std::size_t tokenIndex = 0;
    std::size_t errorIndex = 0;
    while (tokenIndex < result.tokens.size() || errorIndex < result.errors.size()) {
        bool errorFirst = errorIndex < result.errors.size() &&
            (tokenIndex >= result.tokens.size() ||
             result.errors[errorIndex].offset <= result.tokens[tokenIndex].offset);
        if (errorFirst) {
            printDiagnostic(file, result.errors[errorIndex++]);
        } else {
            const Token& token = result.tokens[tokenIndex++];
            if (token.kind != "EOF") printToken(out, token);
        }
    }
}

std::string readFile(const std::string& name) {
    std::ifstream input(name, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open input file '" + name + "'");
    return std::string(std::istreambuf_iterator<char>(input), {});
}

}

int main(int argc, char** argv) {
    std::string inputName;
    std::string outputName;
    std::string target = "parse";
    bool debug = false;

    try {
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            auto argument = [&]() -> std::string {
                if (i + 1 == argc) throw std::runtime_error("missing argument for " + arg);
                return argv[++i];
            };
            if (arg == "-t" || arg == "--target") target = argument();
            else if (arg == "-o" || arg == "--output") outputName = argument();
            else if (arg == "-d" || arg == "--debug") debug = true;
            else if (arg == "-O" || arg == "--opt") argument();
            else if (arg == "-h" || arg == "--help") {
                std::cout << "Usage: decaf [-t scan|parse] [-d] [-o OUTPUT] [-O LIST] FILE\n";
                return 0;
            } else if (!arg.empty() && arg.front() == '-') {
                throw std::runtime_error("unknown option " + arg);
            } else if (inputName.empty()) {
                inputName = arg;
            } else {
                throw std::runtime_error("expected exactly one input file");
            }
        }

        if (inputName.empty()) throw std::runtime_error("missing input file");
        if (target != "scan" && target != "parse") throw std::runtime_error("unknown target " + target);

        ScanResult scanResult = scan(readFile(inputName));

        std::ofstream file;
        if (!outputName.empty()) {
            file.open(outputName);
            if (!file) throw std::runtime_error("cannot open output file '" + outputName + "'");
        }
        std::ostream& out = file.is_open() ? static_cast<std::ostream&>(file) : std::cout;

        if (target == "scan") {
            writeScanOutput(out, inputName, scanResult);
            out.flush();
            if (!out) throw std::runtime_error("output write failed");
            return scanResult.ok() ? 0 : 1;
        }

        if (!scanResult.ok()) {
            for (const auto& diagnostic : scanResult.errors) printDiagnostic(inputName, diagnostic);
            return 1;
        }

        Node tree = parse(scanResult.tokens);
        if (debug) printTree(out, tree);
        out.flush();
        if (!out) throw std::runtime_error("output write failed");
        return 0;
    } catch (const ParseError& error) {
        std::cerr << formatDiagnostic(inputName, error.diagnostic()) << '\n';
        return 1;
    } catch (const std::exception& error) {
        if (!inputName.empty()) std::cerr << inputName << ": ";
        std::cerr << error.what() << '\n';
        return 1;
    }
}
