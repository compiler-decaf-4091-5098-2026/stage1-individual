#pragma once

#include "Ast.h"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

// Лаб. 1. Рекурсивный спуск по грамматике. Лаб. 2. Построение дерева.
class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens);
    Program parse();

private:
    const std::vector<Token>& tokens;
    std::size_t position = 0;

    Variable parseVariable(Type type);
    void parseFields(std::vector<Variable>& fields);
    Method parseMethod();
    std::unique_ptr<Block> parseBlock();
    Stmt parseStatement();
    Stmt parseIf();
    Stmt parseWhile();
    Stmt parseFor();
    Stmt parseAssignment(Expr target);

    Expr parseExpression();
    Expr parseLogicalOr();
    Expr parseLogicalAnd();
    Expr parseEquality();
    Expr parseComparison();
    Expr parseAddition();
    Expr parseMultiplication();
    Expr parseUnary();
    Expr parsePrimary();
    Expr parseLocation();
    Expr parseCall();

    using ParseLevel = Expr (Parser::*)();
    Expr parseBinary(ParseLevel next, std::initializer_list<std::string_view> operators);

    const Token& current() const;
    const Token& lookAhead(std::size_t offset) const;
    bool check(std::string_view value) const;
    bool accept(std::string_view value);
    bool isType() const;
    bool isMethodStart() const;
    Token take();
    Token expect(std::string_view value);
    Token expectIdentifier();
    Type parseType(bool allowVoid);
    [[noreturn]] void error(const std::string& message) const;
};
