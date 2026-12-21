#pragma once

#include "Ast.h"

#include <string>
#include <vector>

struct Symbol {
    enum class Kind { Import, Method, Global, Local, Parameter };

    Kind kind;
    Token name;
    Type type;
    int length = 0;    // Положительный размер отличает массив от скаляра.
    std::vector<Type> parameters;
};

struct Diagnostic {
    Token token;
    std::string message;
};

struct SemanticResult {
    // Индекс в этом векторе однозначно задаёт объявление даже при затенении.
    std::vector<Symbol> symbols;
    std::vector<Diagnostic> errors;
};

SemanticResult analyze(Program& program);
