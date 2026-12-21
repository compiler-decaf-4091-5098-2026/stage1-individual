#pragma once

#include "Token.h"

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <vector>

// Лаб. 2. Узел сохраняет ключевой токен для диагностики.
enum class Type { Error, Void, Int, Long, Bool, String };

inline const char* typeName(Type type) {
    switch (type) {
        case Type::Error: return "<error>";
        case Type::Void: return "void";
        case Type::Int: return "int";
        case Type::Long: return "long";
        case Type::Bool: return "bool";
        case Type::String: return "string";
    }
    return "<error>";
}

inline bool isNumber(Type type) {
    return type == Type::Int || type == Type::Long;
}

struct Expression {
    enum class Kind { Literal, Location, Call, Length, Cast, Unary, Binary };

    Kind kind;
    Token token;
    // Операнды в порядке записи. У Location может быть один индекс.
    std::vector<std::unique_ptr<Expression>> operands;
    Type type = Type::Error;
    int symbol = -1;
    bool array = false;
    std::int64_t value = 0;
    std::string stringValue;
};

using Expr = std::unique_ptr<Expression>;

struct Variable {
    Token name;
    Type type;
    std::optional<Token> size;
    int symbol = -1;
};

struct Block;

struct Statement {
    enum class Kind { Assign, Call, If, While, For, Return, Break, Continue };

    Kind kind;
    Token token;
    Expr target;                          // Левая часть присваивания.
    Expr value;                           // Правая часть, условие, вызов или возврат.
    std::unique_ptr<Block> body;
    std::unique_ptr<Block> alternative;   // Ветка else.
    std::unique_ptr<Statement> initial;   // Инициализация for.
    std::unique_ptr<Statement> update;    // Шаг for.
};

using Stmt = std::unique_ptr<Statement>;

struct Block {
    std::vector<Variable> variables;
    std::vector<Stmt> statements;
};

struct Method {
    Token name;
    Type result;
    std::vector<Variable> parameters;
    std::unique_ptr<Block> body;
    int symbol = -1;
};

struct Program {
    std::vector<Token> imports;
    std::vector<Variable> globals;
    std::vector<Method> methods;
};

void printAst(std::ostream& out, const Program& program);
