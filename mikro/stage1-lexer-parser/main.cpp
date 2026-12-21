#include "decaf.h"
#include <fstream>
#include <sstream>  
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <file.decaf> [--tokens]\n";
        return 1;
    }
    std::ifstream in(argv[1]);
    if (!in) { std::cerr << "cannot open " << argv[1] << "\n"; return 1; }
    std::stringstream buf; buf << in.rdbuf();
    std::string source = buf.str();

    bool dumpTok = (argc >= 3 && std::string(argv[2]) == "--tokens");

    try {
        Lexer lexer(source);
        auto tokens = lexer.tokenize();

        if (dumpTok) {
            for (auto& t : tokens)
                std::cout << tokenTypeName(t.type)
                          << " '" << t.lexeme << "' @"
                          << t.line << ":" << t.col << "\n";
        }

        Parser parser(std::move(tokens));
        Program prog = parser.parse();

        std::cout << "=== AST ===\n";
        dumpProgram(prog, std::cout);
        std::cout << "OK\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}