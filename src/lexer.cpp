#include "lexer.hpp"

#include <set>
#include <string_view>
#include <utility>

std::string Token::position() const {
    return std::to_string(line) + ":" + std::to_string(column);
}

namespace {

bool isAlpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isDigit(unsigned char c) {
    return c >= '0' && c <= '9';
}

bool isHexDigit(unsigned char c) {
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isSpace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

bool isEscape(unsigned char c) {
    return c == '\\' || c == '"' || c == '\'' || c == 't' || c == 'n' || c == 'r' || c == 'f';
}

std::string describeCharacter(unsigned char c) {
    if (c >= 32 && c <= 126) {
        std::string result = "invalid character '";
        if (c == '\'' || c == '\\') result += '\\';
        result += static_cast<char>(c);
        result += '\'';
        return result;
    }
    static const char* digits = "0123456789ABCDEF";
    std::string result = "invalid byte 0x";
    result += digits[c >> 4];
    result += digits[c & 0x0F];
    return result;
}

bool isTwoCharacterOperator(std::string_view source, std::size_t offset) {
    static constexpr std::string_view operators[] = {
        "++", "--", "+=", "-=", "*=", "/=", "%=", "==", "!=", "<=", ">=", "&&", "||"
    };
    if (offset + 1 >= source.size()) return false;
    auto candidate = source.substr(offset, 2);
    for (auto op : operators) {
        if (candidate == op) return true;
    }
    return false;
}

bool isSingleCharacterOperator(unsigned char c) {
    return std::string_view("(){}[],;+-*/%=<>!").find(static_cast<char>(c)) != std::string_view::npos;
}

}

ScanResult scan(const std::string& source) {
    static const std::set<std::string> keywords = {
        "int", "long", "bool", "void", "import", "if", "else", "while", "for",
        "return", "break", "continue", "len"
    };

    ScanResult result;
    std::size_t i = 0;
    int line = 1;
    int column = 1;

    if (source.size() >= 3 &&
        static_cast<unsigned char>(source[0]) == 0xEF &&
        static_cast<unsigned char>(source[1]) == 0xBB &&
        static_cast<unsigned char>(source[2]) == 0xBF) {
        i = 3;
    }

    auto peek = [&](std::size_t offset = 0) -> unsigned char {
        return i + offset < source.size() ? static_cast<unsigned char>(source[i + offset]) : 0;
    };

    auto advance = [&] {
        unsigned char c = static_cast<unsigned char>(source[i++]);
        if (c == '\r') {
            ++line;
            column = 1;
        } else if (c == '\n') {
            if (i >= 2 && source[i - 2] == '\r') {
                column = 1;
            } else {
                ++line;
                column = 1;
            }
        } else if (c == '\f') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    };

    auto emit = [&](std::string kind, std::size_t start, int startLine, int startColumn) {
        result.tokens.push_back({
            std::move(kind),
            source.substr(start, i - start),
            startLine,
            startColumn,
            start
        });
    };

    auto error = [&](int errorLine, int errorColumn, std::string message, std::size_t offset) {
        result.errors.push_back({errorLine, errorColumn, offset, std::move(message)});
    };

    while (i < source.size()) {
        int startLine = line;
        int startColumn = column;
        std::size_t start = i;
        unsigned char c = peek();

        if (isSpace(c)) {
            advance();
            continue;
        }

        if (c == '/' && peek(1) == '/') {
            advance();
            advance();
            while (i < source.size() && peek() != '\r' && peek() != '\n' && peek() != '\f') advance();
            continue;
        }

        if (c == '/' && peek(1) == '*') {
            advance();
            advance();
            bool closed = false;
            while (i < source.size()) {
                if (peek() == '*' && peek(1) == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) error(startLine, startColumn, "unterminated block comment", start);
            continue;
        }

        if (isAlpha(c)) {
            advance();
            while (isAlpha(peek()) || isDigit(peek())) advance();
            std::string word = source.substr(start, i - start);
            if (word == "true" || word == "false") {
                emit("BOOLEANLITERAL", start, startLine, startColumn);
            } else if (!keywords.count(word)) {
                emit("IDENTIFIER", start, startLine, startColumn);
            } else {
                emit("", start, startLine, startColumn);
            }
            continue;
        }

        if (isDigit(c)) {
            bool hexadecimal = c == '0' && peek(1) == 'x';
            if (hexadecimal) {
                advance();
                advance();
                if (!isHexDigit(peek())) {
                    error(startLine, startColumn, "hexadecimal literal requires at least one digit after 0x", start);
                    continue;
                }
                while (isHexDigit(peek())) advance();
            } else {
                while (isDigit(peek())) advance();
            }
            std::string kind = "INTLITERAL";
            if (peek() == 'L') {
                advance();
                kind = "LONGLITERAL";
            }
            emit(std::move(kind), start, startLine, startColumn);
            continue;
        }

        if (c == '\'' || c == '"') {
            bool character = c == '\'';
            unsigned char quote = c;
            advance();
            bool closed = false;
            bool invalid = false;
            bool unterminatedReported = false;
            int characters = 0;

            while (i < source.size()) {
                unsigned char d = peek();
                if (d == quote) {
                    advance();
                    closed = true;
                    break;
                }
                if (d == '\r' || d == '\n' || d == '\f') {
                    error(startLine, startColumn,
                          character ? "unterminated character literal" : "unterminated string literal",
                          start);
                    unterminatedReported = true;
                    break;
                }
                if (d == '\\') {
                    int escapeLine = line;
                    int escapeColumn = column;
                    advance();
                    if (i >= source.size()) {
                        if (!unterminatedReported) {
                            error(startLine, startColumn,
                                  character ? "unterminated character literal" : "unterminated string literal",
                                  start);
                            unterminatedReported = true;
                        }
                        break;
                    }
                    unsigned char escaped = peek();
                    if (escaped == '\r' || escaped == '\n' || escaped == '\f') {
                        if (!unterminatedReported) {
                            error(startLine, startColumn,
                                  character ? "unterminated character literal" : "unterminated string literal",
                                  start);
                            unterminatedReported = true;
                        }
                        break;
                    }
                    if (!isEscape(escaped)) {
                        std::string message = "invalid escape sequence '\\";
                        if (escaped >= 32 && escaped <= 126) message += static_cast<char>(escaped);
                        else message += "?";
                        message += '\'';
                        error(escapeLine, escapeColumn, std::move(message), start);
                        invalid = true;
                        advance();
                        continue;
                    }
                    advance();
                    ++characters;
                    continue;
                }
                if (d < 32 || d > 126 || d == '\'' || d == '"') {
                    error(line, column, "invalid character in literal", start);
                    invalid = true;
                    advance();
                    continue;
                }
                advance();
                ++characters;
            }

            if (!closed) {
                if (!unterminatedReported) {
                    error(startLine, startColumn,
                          character ? "unterminated character literal" : "unterminated string literal",
                          start);
                }
                continue;
            }
            if (character && characters != 1) {
                error(startLine, startColumn, "character literal must contain exactly one character", start);
                continue;
            }
            if (!invalid) {
                emit(character ? "CHARLITERAL" : "STRINGLITERAL", start, startLine, startColumn);
            }
            continue;
        }

        if (isTwoCharacterOperator(source, i)) {
            advance();
            advance();
            emit("", start, startLine, startColumn);
            continue;
        }

        if (isSingleCharacterOperator(c)) {
            advance();
            emit("", start, startLine, startColumn);
            continue;
        }

        error(line, column, describeCharacter(c), i);
        advance();
    }

    result.tokens.push_back({"EOF", "", line, column, i});
    return result;
}
