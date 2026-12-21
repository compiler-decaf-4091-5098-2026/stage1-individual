#include "Parser.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace {

Expr expression(Expression::Kind kind, Token token) {
    auto node = std::make_unique<Expression>();
    node->kind = kind;
    node->token = std::move(token);
    return node;
}

Stmt statement(Statement::Kind kind, Token token) {
    auto node = std::make_unique<Statement>();
    node->kind = kind;
    node->token = std::move(token);
    return node;
}

} // namespace

Parser::Parser(const std::vector<Token>& tokens) : tokens(tokens) {}

Program Parser::parse() {
    Program program;
    while (accept("import")) {
        program.imports.push_back(expectIdentifier());
        expect(";");
    }
    while (isType() && !isMethodStart()) {
        parseFields(program.globals);
    }
    while (isType() || check("void")) {
        program.methods.push_back(parseMethod());
    }
    if (current().type != TokenType::EndOfFile) {
        error("Unexpected token");
    }
    return program;
}

Variable Parser::parseVariable(Type type) {
    Variable variable{expectIdentifier(), type, std::nullopt};
    if (accept("[")) {
        if (current().type != TokenType::IntLiteral) {
            error("Expected integer literal for array size");
        }
        variable.size = take();
        expect("]");
    }
    return variable;
}

void Parser::parseFields(std::vector<Variable>& fields) {
    const Type type = parseType(false);
    do {
        fields.push_back(parseVariable(type));
    } while (accept(","));
    expect(";");
}

Method Parser::parseMethod() {
    const Type result = parseType(true);
    Method method{expectIdentifier(), result, {}, nullptr};
    expect("(");
    if (!check(")")) {
        do {
            const Type type = parseType(false);
            method.parameters.push_back({expectIdentifier(), type, std::nullopt});
        } while (accept(","));
    }
    expect(")");
    method.body = parseBlock();
    return method;
}

std::unique_ptr<Block> Parser::parseBlock() {
    auto block = std::make_unique<Block>();
    expect("{");
    while (isType()) {
        parseFields(block->variables);
    }
    while (!check("}") && current().type != TokenType::EndOfFile) {
        block->statements.push_back(parseStatement());
    }
    expect("}");
    return block;
}

Stmt Parser::parseStatement() {
    using Kind = Statement::Kind;
    if (check("if")) return parseIf();
    if (check("while")) return parseWhile();
    if (check("for")) return parseFor();
    if (check("return")) {
        auto node = statement(Kind::Return, take());
        if (!check(";")) {
            node->value = parseExpression();
        }
        expect(";");
        return node;
    }
    if (check("break") || check("continue")) {
        const auto kind = check("break") ? Kind::Break : Kind::Continue;
        auto node = statement(kind, take());
        expect(";");
        return node;
    }
    if (current().type == TokenType::Identifier) {
        if (lookAhead(1).lexeme == "(") {
            auto node = statement(Kind::Call, current());
            node->value = parseCall();
            expect(";");
            return node;
        }
        auto node = parseAssignment(parseLocation());
        expect(";");
        return node;
    }
    error("Expected statement");
}

Stmt Parser::parseIf() {
    auto node = statement(Statement::Kind::If, expect("if"));
    expect("(");
    node->value = parseExpression();
    expect(")");
    node->body = parseBlock();
    if (accept("else")) {
        node->alternative = parseBlock();
    }
    return node;
}

Stmt Parser::parseWhile() {
    auto node = statement(Statement::Kind::While, expect("while"));
    expect("(");
    node->value = parseExpression();
    expect(")");
    node->body = parseBlock();
    return node;
}

Stmt Parser::parseFor() {
    auto node = statement(Statement::Kind::For, expect("for"));
    expect("(");
    auto target = expression(Expression::Kind::Location, expectIdentifier());
    node->initial = statement(Statement::Kind::Assign, expect("="));
    node->initial->target = std::move(target);
    node->initial->value = parseExpression();
    expect(";");
    node->value = parseExpression();
    expect(";");
    node->update = parseAssignment(parseLocation());
    expect(")");
    node->body = parseBlock();
    return node;
}

Stmt Parser::parseAssignment(Expr target) {
    if (check("++") || check("--")) {
        auto node = statement(Statement::Kind::Assign, take());
        node->target = std::move(target);
        return node;
    }
    if (check("=") || check("+=") || check("-=") || check("*=") ||
        check("/=") || check("%=")) {
        auto node = statement(Statement::Kind::Assign, take());
        node->target = std::move(target);
        node->value = parseExpression();
        return node;
    }
    error("Expected assignment operator");
}

// Цикл в parseBinary строит цепочки одного приоритета слева направо.
Expr Parser::parseExpression() {
    return parseLogicalOr();
}

Expr Parser::parseLogicalOr() {
    return parseBinary(&Parser::parseLogicalAnd, {"||"});
}

Expr Parser::parseLogicalAnd() {
    return parseBinary(&Parser::parseEquality, {"&&"});
}

Expr Parser::parseEquality() {
    return parseBinary(&Parser::parseComparison, {"==", "!="});
}

Expr Parser::parseComparison() {
    return parseBinary(&Parser::parseAddition, {"<", ">", "<=", ">="});
}

Expr Parser::parseAddition() {
    return parseBinary(&Parser::parseMultiplication, {"+", "-"});
}

Expr Parser::parseMultiplication() {
    return parseBinary(&Parser::parseUnary, {"*", "/", "%"});
}

Expr Parser::parseUnary() {
    if (check("-") || check("!")) {
        auto node = expression(Expression::Kind::Unary, take());
        node->operands.push_back(parseUnary());
        return node;
    }
    return parsePrimary();
}

Expr Parser::parsePrimary() {
    using Kind = Expression::Kind;
    switch (current().type) {
        case TokenType::IntLiteral:
        case TokenType::LongLiteral:
        case TokenType::BooleanLiteral:
        case TokenType::CharLiteral:
            return expression(Kind::Literal, take());
        case TokenType::Identifier:
            return lookAhead(1).lexeme == "(" ? parseCall() : parseLocation();
        default:
            break;
    }
    if (check("int") || check("long")) {
        auto node = expression(Kind::Cast, take());
        expect("(");
        node->operands.push_back(parseExpression());
        expect(")");
        return node;
    }
    if (accept("len")) {
        expect("(");
        auto node = expression(Kind::Length, expectIdentifier());
        expect(")");
        return node;
    }
    if (accept("(")) {
        auto node = parseExpression();
        expect(")");
        return node;
    }
    error("Expected expression");
}

Expr Parser::parseLocation() {
    auto node = expression(Expression::Kind::Location, expectIdentifier());
    if (accept("[")) {
        node->operands.push_back(parseExpression());
        expect("]");
    }
    return node;
}

Expr Parser::parseCall() {
    auto node = expression(Expression::Kind::Call, expectIdentifier());
    expect("(");
    if (!check(")")) {
        do {
            if (current().type == TokenType::StringLiteral) {
                node->operands.push_back(expression(Expression::Kind::Literal, take()));
            } else {
                node->operands.push_back(parseExpression());
            }
        } while (accept(","));
    }
    expect(")");
    return node;
}

Expr Parser::parseBinary(ParseLevel next, std::initializer_list<std::string_view> operators) {
    auto left = (this->*next)();
    while (std::find(operators.begin(), operators.end(), current().lexeme) != operators.end()) {
        auto node = expression(Expression::Kind::Binary, take());
        node->operands.push_back(std::move(left));
        node->operands.push_back((this->*next)());
        left = std::move(node);
    }
    return left;
}

const Token& Parser::current() const {
    return tokens[position];
}

const Token& Parser::lookAhead(std::size_t offset) const {
    return tokens[std::min(position + offset, tokens.size() - 1)];
}

bool Parser::check(std::string_view value) const {
    return current().lexeme == value;
}

bool Parser::accept(std::string_view value) {
    if (!check(value)) return false;
    ++position;
    return true;
}

bool Parser::isType() const {
    return check("int") || check("long") || check("bool");
}

bool Parser::isMethodStart() const {
    return lookAhead(1).type == TokenType::Identifier && lookAhead(2).lexeme == "(";
}

Token Parser::take() {
    return tokens[position++];
}

Token Parser::expect(std::string_view value) {
    if (!check(value)) {
        error("Expected '" + std::string(value) + "'");
    }
    return take();
}

Token Parser::expectIdentifier() {
    if (current().type != TokenType::Identifier) {
        error("Expected identifier");
    }
    return take();
}

Type Parser::parseType(bool allowVoid) {
    if (accept("int")) return Type::Int;
    if (accept("long")) return Type::Long;
    if (accept("bool")) return Type::Bool;
    if (allowVoid && accept("void")) return Type::Void;
    error("Expected type");
}

void Parser::error(const std::string& message) const {
    throw std::runtime_error(std::to_string(current().line) + ":" +
                             std::to_string(current().column) + ": error: " + message);
}
