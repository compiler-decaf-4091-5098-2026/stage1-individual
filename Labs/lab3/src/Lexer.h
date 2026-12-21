#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "Token.h"

struct LexicalError {
    int line;
    int column;
    std::string message;
};

// Сканер возвращает корректные токены и отдельно накапливает ошибки.
class Lexer {
public:
    explicit Lexer(const std::string& text);
    std::vector<Token> tokenize();
    const std::vector<LexicalError>& getErrors() const;

private:
    std::string source;
    size_t position = 0;    // текущий индекс строки source
    int line = 1;
    int column = 1;
    std::vector<LexicalError> errors;

    // Основные шаги сканирования.
    void skipIgnored();
    Token readIdentifier();
    Token readNumber();
    Token readQuotedLiteral();
    Token readSymbol();

    // Доступ к символам и учёт позиции в исходнике.
    char peek(size_t offset = 0) const;
    char advance();
    void addError(int errorLine, int errorColumn, const std::string& message);
};
