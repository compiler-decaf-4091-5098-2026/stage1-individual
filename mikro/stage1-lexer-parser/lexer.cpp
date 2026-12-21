#include "decaf.h"
#include <cctype>

const char* tokenTypeName(TokenType t) {
#define C(x) case TokenType::x: return #x
    switch (t) {
        C(KwClass); C(KwExtends); C(KwImplements); C(KwInterface);
        C(KwIf); C(KwElse); C(KwWhile); C(KwFor); C(KwReturn);
        C(KwBreak); C(KwContinue); C(KwNew); C(KwThis); C(KwNull);
        C(KwTrue); C(KwFalse); C(KwInt); C(KwBool); C(KwString);
        C(KwVoid); C(KwStatic);
        C(Id); C(IntLit); C(StringLit); C(CharLit);
        C(Plus); C(Minus); C(Star); C(Slash); C(Percent);
        C(Assign); C(Eq); C(Neq); C(Lt); C(Le); C(Gt); C(Ge);
        C(AndAnd); C(OrOr); C(Not);
        C(Comma); C(Semi); C(Colon); C(Dot);
        C(LParen); C(RParen); C(LBracket); C(RBracket);
        C(LBrace); C(RBrace); C(Eof); C(Error);
    }
#undef C
    return "?";
}

Lexer::Lexer(std::string source) : src(std::move(source)) {}

char Lexer::peek(int offset) const {
    if (pos + offset >= src.size()) return '\0';
    return src[pos + offset];
}
char Lexer::advance() {
    char c = src[pos++];
    if (c == '\n') { line++; col = 1; } else col++;
    return c;
}
bool Lexer::isAtEnd() const { return pos >= src.size(); }

void Lexer::error(const std::string& msg, int l, int c) {
    throw std::runtime_error("Lexer error at " + std::to_string(l) + ":" +
                             std::to_string(c) + ": " + msg);
}

void Lexer::skipWhitespaceAndComments() {
    while (!isAtEnd()) {
        char c = peek();
        if (c==' '||c=='\t'||c=='\r'||c=='\n') { advance(); }
        else if (c=='/' && peek(1)=='/') {
            while (!isAtEnd() && peek() != '\n') advance();
        } else if (c=='/' && peek(1)=='*') {
            advance(); advance();
            while (!isAtEnd() && !(peek()=='*' && peek(1)=='/')) advance();
            if (!isAtEnd()) { advance(); advance(); }
        } else break;
    }
}

Token Lexer::identOrKeyword() {
    int l = line, c = col;
    std::string s;
    while (!isAtEnd() && (std::isalnum((unsigned char)peek()) || peek()=='_'))
        s += advance();
    static const std::unordered_map<std::string, TokenType> kw = {
        {"class",TokenType::KwClass},{"extends",TokenType::KwExtends},
        {"implements",TokenType::KwImplements},{"interface",TokenType::KwInterface},
        {"if",TokenType::KwIf},{"else",TokenType::KwElse},{"while",TokenType::KwWhile},
        {"for",TokenType::KwFor},{"return",TokenType::KwReturn},{"break",TokenType::KwBreak},
        {"continue",TokenType::KwContinue},{"new",TokenType::KwNew},{"this",TokenType::KwThis},
        {"null",TokenType::KwNull},{"true",TokenType::KwTrue},{"false",TokenType::KwFalse},
        {"int",TokenType::KwInt},{"bool",TokenType::KwBool},{"string",TokenType::KwString},
        {"void",TokenType::KwVoid},{"static",TokenType::KwStatic}
    };
    auto it = kw.find(s);
    return Token{ it==kw.end() ? TokenType::Id : it->second, s, l, c };
}

Token Lexer::number() {
    int l = line, c = col;
    std::string s;
    while (!isAtEnd() && std::isdigit((unsigned char)peek())) s += advance();
    return Token{TokenType::IntLit, s, l, c};
}

Token Lexer::stringLit() {
    int l = line, c = col;
    advance(); // "
    std::string v;
    while (!isAtEnd() && peek() != '"') {
        char ch = advance();
        if (ch == '\n') error("unterminated string literal", l, c);
        if (ch == '\\') {
            if (isAtEnd()) error("unterminated string literal", l, c);
            char e = advance();
            switch (e) {
                case 'n': v += '\n'; break;
                case 't': v += '\t'; break;
                case 'r': v += '\r'; break;
                case '\\': v += '\\'; break;
                case '"': v += '"'; break;
                case '\'': v += '\''; break;
                case '0': v += '\0'; break;
                default: v += e; break;
            }
        } else v += ch;
    }
    if (isAtEnd()) error("unterminated string literal", l, c);
    advance(); // closing "
    return Token{TokenType::StringLit, v, l, c};
}

Token Lexer::charLit() {
    int l = line, c = col;
    advance();
    if (isAtEnd()) error("unterminated char literal", l, c);
    char v;
    char ch = advance();
    if (ch == '\\') {
        if (isAtEnd()) error("unterminated char literal", l, c);
        char e = advance();
        switch (e) {
            case 'n': v = '\n'; break;
            case 't': v = '\t'; break;
            case 'r': v = '\r'; break;
            case '\\': v = '\\'; break;
            case '\'': v = '\''; break;
            case '"': v = '"'; break;
            case '0': v = '\0'; break;
            default: v = e; break;
        }
    } else v = ch;
    if (peek() != '\'') error("unterminated char literal", l, c);
    advance();
    return Token{TokenType::CharLit, std::string(1, v), l, c};
}

Token Lexer::punct() {
    int l = line, c = col;
    char ch = advance();
    auto mk = [&](TokenType t, const std::string& s) { return Token{t, s, l, c}; };
    switch (ch) {
        case '+': return mk(TokenType::Plus, "+");
        case '-': return mk(TokenType::Minus, "-");
        case '*': return mk(TokenType::Star, "*");
        case '/': return mk(TokenType::Slash, "/");
        case '%': return mk(TokenType::Percent, "%");
        case '=': if (peek()=='=') { advance(); return mk(TokenType::Eq,"=="); }
                  return mk(TokenType::Assign, "=");
        case '!': if (peek()=='=') { advance(); return mk(TokenType::Neq,"!="); }
                  return mk(TokenType::Not, "!");
        case '<': if (peek()=='=') { advance(); return mk(TokenType::Le,"<="); }
                  return mk(TokenType::Lt, "<");
        case '>': if (peek()=='=') { advance(); return mk(TokenType::Ge,">="); }
                  return mk(TokenType::Gt, ">");
        case '&': if (peek()=='&') { advance(); return mk(TokenType::AndAnd,"&&"); }
                  error("unexpected '&'", l, c);
        case '|': if (peek()=='|') { advance(); return mk(TokenType::OrOr,"||"); }
                  error("unexpected '|'", l, c);
        case ',': return mk(TokenType::Comma, ",");
        case ';': return mk(TokenType::Semi, ";");
        case ':': return mk(TokenType::Colon, ":");
        case '.': return mk(TokenType::Dot, ".");
        case '(': return mk(TokenType::LParen, "(");
        case ')': return mk(TokenType::RParen, ")");
        case '[': return mk(TokenType::LBracket, "[");
        case ']': return mk(TokenType::RBracket, "]");
        case '{': return mk(TokenType::LBrace, "{");
        case '}': return mk(TokenType::RBrace, "}");
    }
    error(std::string("unexpected character '") + ch + "'", l, c);
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    while (true) {
        skipWhitespaceAndComments();
        if (isAtEnd()) { out.push_back({TokenType::Eof, "", line, col}); break; }
        char c = peek();
        if (std::isalpha((unsigned char)c) || c == '_') out.push_back(identOrKeyword());
        else if (std::isdigit((unsigned char)c))     out.push_back(number());
        else if (c == '"')                           out.push_back(stringLit());
        else if (c == '\'')                          out.push_back(charLit());
        else                                         out.push_back(punct());
    }
    return out;
}