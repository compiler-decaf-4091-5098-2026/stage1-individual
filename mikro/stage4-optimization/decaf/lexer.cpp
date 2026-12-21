#include "decaf.h"

#include <algorithm>
#include <cctype>

// ---------------------------------------------------------------------------
// Diagnostic sink
// ---------------------------------------------------------------------------

void DiagnosticSink::error(int line, int col, const std::string& stage,
                           const std::string& message) {
    if (diags.size() >= kMaxErrors) {
        if (!limitReported) {
            limitReported = true;
            diags.push_back({line, col, "note", "too many errors; further diagnostics suppressed"});
        }
        return;
    }
    diags.push_back({line, col, stage, message});
}

void DiagnosticSink::print(std::ostream& os) const {
    // Diagnostics are produced by several passes; sorting keeps the output in
    // source order, which is what a programmer expects to read.
    std::vector<Diagnostic> sorted = diags;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Diagnostic& a, const Diagnostic& b) {
        if (a.line != b.line) return a.line < b.line;
        return a.col < b.col;
    });
    for (const auto& d : sorted) {
        os << fileName << ":" << d.line << ":" << d.col << ": "
           << (d.stage == "note" ? "note" : "error")
           << ": " << d.message << "\n";
    }
}

// ---------------------------------------------------------------------------
// Token names
// ---------------------------------------------------------------------------

const char* tokenTypeName(TokenType t) {
#define C(x) case TokenType::x: return #x
    switch (t) {
        C(KwClass); C(KwExtends); C(KwImplements); C(KwInterface); C(KwImport);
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

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------

Lexer::Lexer(std::string source, DiagnosticSink& sink)
    : src(std::move(source)), diags(sink) {}

char Lexer::peek(int offset) const {
    if (pos + static_cast<size_t>(offset) >= src.size()) return '\0';
    return src[pos + offset];
}

char Lexer::advance() {
    char c = src[pos++];
    if (c == '\n') { line++; col = 1; } else col++;
    return c;
}

bool Lexer::isAtEnd() const { return pos >= src.size(); }

void Lexer::error(const std::string& msg, int l, int c) {
    diags.error(l, c, "lexer", msg);
}

void Lexer::skipWhitespaceAndComments() {
    while (!isAtEnd()) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
        } else if (c == '/' && peek(1) == '/') {
            while (!isAtEnd() && peek() != '\n') advance();
        } else if (c == '/' && peek(1) == '*') {
            int l = line, col0 = col;
            advance(); advance();
            while (!isAtEnd() && !(peek() == '*' && peek(1) == '/')) advance();
            if (isAtEnd()) {
                error("unterminated block comment", l, col0);
            } else {
                advance(); advance();
            }
        } else {
            break;
        }
    }
}

Token Lexer::identOrKeyword() {
    int l = line, c = col;
    std::string s;
    while (!isAtEnd() && (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_'))
        s += advance();
    static const std::unordered_map<std::string, TokenType> kw = {
        {"class", TokenType::KwClass}, {"extends", TokenType::KwExtends},
        {"implements", TokenType::KwImplements}, {"interface", TokenType::KwInterface},
        {"import", TokenType::KwImport},
        {"if", TokenType::KwIf}, {"else", TokenType::KwElse}, {"while", TokenType::KwWhile},
        {"for", TokenType::KwFor}, {"return", TokenType::KwReturn}, {"break", TokenType::KwBreak},
        {"continue", TokenType::KwContinue}, {"new", TokenType::KwNew}, {"this", TokenType::KwThis},
        {"null", TokenType::KwNull}, {"true", TokenType::KwTrue}, {"false", TokenType::KwFalse},
        {"int", TokenType::KwInt}, {"bool", TokenType::KwBool}, {"string", TokenType::KwString},
        {"void", TokenType::KwVoid}, {"static", TokenType::KwStatic}
    };
    auto it = kw.find(s);
    return Token{it == kw.end() ? TokenType::Id : it->second, s, l, c};
}

Token Lexer::number() {
    int l = line, c = col;
    std::string s;
    // Hexadecimal literal: 0x followed by at least one hex digit.  The lexer
    // deliberately does not interpret the value (the full range check lives in
    // the semantic analyzer, see stage 1 handout appendix).
    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
        s += advance();  // 0
        s += advance();  // x
        if (!std::isxdigit(static_cast<unsigned char>(peek()))) {
            error("hexadecimal literal has no digits", l, c);
            return Token{TokenType::Error, s, l, c};
        }
        while (!isAtEnd() && std::isxdigit(static_cast<unsigned char>(peek()))) s += advance();
        return Token{TokenType::IntLit, s, l, c};
    }
    while (!isAtEnd() && std::isdigit(static_cast<unsigned char>(peek()))) s += advance();
    return Token{TokenType::IntLit, s, l, c};
}

Token Lexer::stringLit() {
    int l = line, c = col;
    advance();  // opening quote
    std::string v;
    while (!isAtEnd() && peek() != '"') {
        char ch = advance();
        if (ch == '\n') {
            error("unterminated string literal", l, c);
            return Token{TokenType::Error, v, l, c};
        }
        if (ch == '\\') {
            if (isAtEnd()) {
                error("unterminated string literal", l, c);
                return Token{TokenType::Error, v, l, c};
            }
            char e = advance();
            switch (e) {
                case 'n': v += '\n'; break;
                case 't': v += '\t'; break;
                case 'r': v += '\r'; break;
                case '\\': v += '\\'; break;
                case '"': v += '"'; break;
                case '\'': v += '\''; break;
                case '0': v += '\0'; break;
                default:
                    error(std::string("unknown escape sequence '\\") + e + "'", line, col - 1);
                    v += e;
                    break;
            }
        } else {
            v += ch;
        }
    }
    if (isAtEnd()) {
        error("unterminated string literal", l, c);
        return Token{TokenType::Error, v, l, c};
    }
    advance();  // closing quote
    return Token{TokenType::StringLit, v, l, c};
}

Token Lexer::charLit() {
    int l = line, c = col;
    advance();  // opening quote
    if (isAtEnd()) {
        error("unterminated character literal", l, c);
        return Token{TokenType::Error, "", l, c};
    }
    char v = 0;
    char ch = advance();
    if (ch == '\\') {
        if (isAtEnd()) {
            error("unterminated character literal", l, c);
            return Token{TokenType::Error, "", l, c};
        }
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
    } else {
        v = ch;
    }
    if (peek() != '\'') {
        error("unterminated character literal", l, c);
        return Token{TokenType::Error, std::string(1, v), l, c};
    }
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
        case '=':
            if (peek() == '=') { advance(); return mk(TokenType::Eq, "=="); }
            return mk(TokenType::Assign, "=");
        case '!':
            if (peek() == '=') { advance(); return mk(TokenType::Neq, "!="); }
            return mk(TokenType::Not, "!");
        case '<':
            if (peek() == '=') { advance(); return mk(TokenType::Le, "<="); }
            return mk(TokenType::Lt, "<");
        case '>':
            if (peek() == '=') { advance(); return mk(TokenType::Ge, ">="); }
            return mk(TokenType::Gt, ">");
        case '&':
            if (peek() == '&') { advance(); return mk(TokenType::AndAnd, "&&"); }
            error("unexpected '&'; did you mean '&&'?", l, c);
            return mk(TokenType::Error, "&");
        case '|':
            if (peek() == '|') { advance(); return mk(TokenType::OrOr, "||"); }
            error("unexpected '|'; did you mean '||'?", l, c);
            return mk(TokenType::Error, "|");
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
        default:
            error(std::string("unexpected character '") + ch + "'", l, c);
            return mk(TokenType::Error, std::string(1, ch));
    }
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    while (true) {
        skipWhitespaceAndComments();
        if (isAtEnd()) {
            out.push_back({TokenType::Eof, "", line, col});
            break;
        }
        char c = peek();
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') out.push_back(identOrKeyword());
        else if (std::isdigit(static_cast<unsigned char>(c)))     out.push_back(number());
        else if (c == '"')                                        out.push_back(stringLit());
        else if (c == '\'')                                       out.push_back(charLit());
        else                                                      out.push_back(punct());
    }
    return out;
}
