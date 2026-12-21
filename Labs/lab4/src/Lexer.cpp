#include "Lexer.h"

#include <cctype>
#include <unordered_set>

namespace {

bool isLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

} // namespace

// Общий проход: пропустить пробелы и комментарии, прочитать токен, повторить.

Lexer::Lexer(const std::string& text) : source(text) {
}

std::vector<Token> Lexer::tokenize() {
    errors.clear();
    position = 0;
    line = 1;
    column = 1;

    std::vector<Token> tokens;
    while (position < source.size()) {
        skipIgnored();
        if (position >= source.size()) {
            break;
        }

        Token token;
        if (peek() == '"' || peek() == '\'') {
            token = readQuotedLiteral();
        } else if (isLetter(peek())) {
            token = readIdentifier();
        } else if (isDigit(peek())) {
            token = readNumber();
        } else {
            token = readSymbol();
        }

        // Ошибки уже сохранены
        if (token.type != TokenType::Invalid) {
            tokens.push_back(token);
        }
    }
    tokens.push_back({TokenType::EndOfFile, "", line, column});
    return tokens;
}

const std::vector<LexicalError>& Lexer::getErrors() const {
    return errors;
}

// Пробелы и комментарии.

void Lexer::skipIgnored() {
    while (position < source.size()) {
        char c = peek();

        if (c == ' ' || c == '\t' ||
            c == '\n' || c == '\r' || c == '\f') {
            advance();
            continue;
        }

        // Однострочный комментарий.
        if (peek() == '/' && peek(1) == '/') {
            while (position < source.size() && peek() != '\n' && peek() != '\r') {
                advance();
            }
            continue;
        }

        // Блочный комментарий.
        if (peek() == '/' && peek(1) == '*') {
            const int startLine = line;
            const int startColumn = column;
            advance();
            advance();

            while (position < source.size() && !(peek() == '*' && peek(1) == '/')) {
                advance();
            }
            if (position >= source.size()) {
                addError(startLine, startColumn, "Unterminated block comment");
                return;
            }
            advance();
            advance();
            continue;
        }
        return;
    }
}

// Распознавание токенов.

Token Lexer::readIdentifier() {
    int startLine = line;
    int startColumn = column;

    std::string value;

    while (isLetter(peek()) || isDigit(peek())) {
        value += advance();
    }

    static const std::unordered_set<std::string> keywords = {
        "if", "bool", "break", "import", "continue",
        "else", "for", "while", "int", "long",
        "return", "len", "void"
    };

    TokenType type = TokenType::Identifier;

    if (value == "true" || value == "false") {
        type = TokenType::BooleanLiteral;
    } else if (keywords.count(value)) {
        type = TokenType::Keyword;
    }

    return {type, value, startLine, startColumn};
}

Token Lexer::readNumber() {
    int startLine = line;
    int startColumn = column;

    std::string value;

    if (peek() == '0' && peek(1) == 'x') {
        value += advance();
        value += advance();

        if (!std::isxdigit(static_cast<unsigned char>(peek()))) {
            addError(startLine, startColumn,
                    "Invalid hexadecimal literal");

            return {TokenType::Invalid, value, startLine, startColumn};
        }

        while (std::isxdigit(static_cast<unsigned char>(peek()))) {
            value += advance();
        }
    } else {
        while (isDigit(peek())) {
            value += advance();
        }
    }

    TokenType type = TokenType::IntLiteral;

    if (peek() == 'L') {
        value += advance();
        type = TokenType::LongLiteral;
    }

    return {type, value, startLine, startColumn};
}

Token Lexer::readQuotedLiteral() {
    int startLine = line;
    int startColumn = column;

    char quote = advance();

    std::string value(1, quote);
    int charCount = 0;
    bool invalid = false;

    // Запоминаем первую ошибку в данном литерале
    auto report = [&](int errorLine, int errorColumn,
                      const std::string& message) {
        if (!invalid) {
            addError(errorLine, errorColumn, message);
        }

        invalid = true;
    };

    while (position < source.size()) {
        char c = peek();

        // Закрывающая кавычка
        if (c == quote) {
            value += advance();

            if (quote == '\'' && charCount != 1) {
                report(startLine, startColumn,
                       "Character literal must contain exactly one character");
            }

            TokenType type = (quote == '"')
                ? TokenType::StringLiteral
                : TokenType::CharLiteral;

            return {invalid ? TokenType::Invalid : type, value, startLine, startColumn};
        }

        // Незакрытый литерал
        if (c == '\n' || c == '\r') {
            report(startLine, startColumn,
                   "Unterminated literal");

            return {TokenType::Invalid, value, startLine, startColumn};
        }

        // Экранированные символы
        if (c == '\\') {
            int escapeLine = line;
            int escapeColumn = column;

            value += advance();

            char escaped = peek();

            if (position >= source.size() ||
                escaped == '\n' || escaped == '\r') {

                report(startLine, startColumn,
                       "Unterminated literal");

                return {TokenType::Invalid, value, startLine, startColumn};
            }

            std::string allowed = "\"'\\tnrf";

            if (allowed.find(escaped) == std::string::npos) {
                report(escapeLine, escapeColumn,
                       "Invalid escape sequence");
            }

            value += advance();
            charCount++;

            continue;
        }

        // Проверка допустимых символов ASCII
        unsigned char code = static_cast<unsigned char>(c);

        if (code < 32 || code > 126 ||
            c == '\'' || c == '"') {
            report(line, column,
                   "Invalid character in literal");
        }

        value += advance();
        charCount++;
    }

    // Конец файла до закрывающей кавычки
    report(startLine, startColumn,
           "Unterminated literal");

    return {TokenType::Invalid, value, startLine, startColumn};
}

Token Lexer::readSymbol() {
    const int startLine = line;
    const int startColumn = column;
    std::string value(1, advance());
    const std::string twoChars = value + peek();

    // Сначала длинный оператор: >= должен стать одним токеном.
    static const std::unordered_set<std::string> operators = {
        "==", "!=", "<=", ">=", "&&", "||",
        "+=", "-=", "*=", "/=", "%=", "++", "--"
    };
    if (operators.count(twoChars)) {
        value += advance();
        return {TokenType::Symbol, value, startLine, startColumn};
    }

    const std::string symbols = "(){}[];,=+-*/%<>!";
    if (symbols.find(value[0]) != std::string::npos) {
        return {TokenType::Symbol, value, startLine, startColumn};
    }

    addError(startLine, startColumn, "Invalid character '" + value + "'");
    return {TokenType::Invalid, value, startLine, startColumn};
}

// Доступ к символам, учёт позиции и накопление ошибок.

char Lexer::peek(size_t offset) const {
    if (position + offset >= source.size()) {
        return '\0';
    }

    return source[position + offset];
}

char Lexer::advance() {
    char c = source[position++];

    if (c == '\r') {
        line++;
        column = 1;
    } else if (c == '\n') {
        // Если перед \n был \r, строка уже учтена
        if (position < 2 || source[position - 2] != '\r') {
            line++;
        }

        column = 1;
    } else if (c == '\f') {
        line++;
        column = 1;
    } else {
        column++;
    }

    return c;
}

void Lexer::addError(int errorLine, int errorColumn,
                     const std::string& message) {
    errors.push_back({errorLine, errorColumn, message});
}
