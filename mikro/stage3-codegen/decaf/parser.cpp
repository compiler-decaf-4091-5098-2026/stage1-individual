#include "decaf.h"

#include <sstream>

namespace {

// Thrown by parser helpers after a diagnostic has been recorded.  The nearest
// recovery point (statement, class member, top-level declaration) catches it,
// skips tokens and continues parsing, which is what makes multiple-error
// reporting possible.
struct ParseError {};

}  // namespace

Parser::Parser(std::vector<Token> t, DiagnosticSink& sink)
    : tokens(std::move(t)), diags(sink) {}

const Token& Parser::peek(int off) const {
    size_t i = pos + static_cast<size_t>(off);
    if (i >= tokens.size()) i = tokens.size() - 1;
    return tokens[i];
}

const Token& Parser::advance() { return tokens[pos++]; }

bool Parser::check(TokenType t) const { return peek().type == t; }

bool Parser::match(TokenType t) {
    if (check(t)) { advance(); return true; }
    return false;
}

const Token& Parser::expect(TokenType t, const std::string& what) {
    if (!check(t)) error(what);
    return advance();
}

void Parser::error(const std::string& msg) {
    const Token& tk = peek();
    diags.error(tk.line, tk.col, "parser",
                "expected " + msg + " (got '" + tk.lexeme + "', " +
                    tokenTypeName(tk.type) + ")");
    throw ParseError{};
}

// Skips tokens until the next statement boundary (';' or '}') so that parsing
// can resume inside the current block.
void Parser::synchronizeStatement() {
    int depth = 0;
    while (!isAtEnd()) {
        TokenType t = peek().type;
        if (t == TokenType::LBrace) { depth++; advance(); continue; }
        if (t == TokenType::RBrace) {
            if (depth == 0) return;  // let the block parser consume it
            depth--;
            advance();
            if (depth == 0) return;
            continue;
        }
        if (t == TokenType::Semi && depth == 0) { advance(); return; }
        advance();
    }
}

// Skips tokens until the next field/method declaration can plausibly start.
void Parser::synchronizeMember() {
    int depth = 0;
    while (!isAtEnd()) {
        TokenType t = peek().type;
        if (t == TokenType::LBrace) { depth++; advance(); continue; }
        if (t == TokenType::RBrace) {
            if (depth == 0) return;
            depth--;
            advance();
            if (depth == 0) return;
            continue;
        }
        if (depth == 0 && t == TokenType::Semi) { advance(); return; }
        if (depth == 0 && (t == TokenType::KwStatic || t == TokenType::KwInt ||
                           t == TokenType::KwBool || t == TokenType::KwString ||
                           t == TokenType::KwVoid || t == TokenType::Id)) {
            return;
        }
        advance();
    }
}

void Parser::synchronizeTopLevel() {
    while (!isAtEnd() && !check(TokenType::KwClass) && !check(TokenType::KwInterface) &&
           !check(TokenType::KwImport)) {
        advance();
    }
}

// ---------------------------------------------------------------------------
// Top level
// ---------------------------------------------------------------------------

Program Parser::parse() {
    Program p;
    while (!isAtEnd()) {
        size_t before = pos;
        try {
            if (check(TokenType::KwClass)) {
                p.classes.push_back(parseClass());
            } else if (check(TokenType::KwInterface)) {
                p.interfaces.push_back(parseInterface());
            } else if (match(TokenType::KwImport)) {
                ImportDecl d;
                d.line = tokens[pos - 1].line;
                d.col = tokens[pos - 1].col;
                d.name = expect(TokenType::Id, "function name after 'import'").lexeme;
                expect(TokenType::Semi, "';' after import declaration");
                p.imports.push_back(std::move(d));
            } else {
                error("'class', 'interface' or 'import'");
            }
        } catch (const ParseError&) {
            synchronizeTopLevel();
        }
        if (pos == before) advance();  // guarantee progress
    }
    return p;
}

InterfaceDecl Parser::parseInterface() {
    InterfaceDecl d;
    const Token& start = peek();
    d.line = start.line;
    d.col = start.col;
    advance();  // 'interface'
    d.name = expect(TokenType::Id, "interface name").lexeme;
    expect(TokenType::LBrace, "'{' after interface name");
    while (!check(TokenType::RBrace) && !isAtEnd()) {
        size_t before = pos;
        try {
            InterfaceMethod m;
            m.line = peek().line;
            m.col = peek().col;
            m.retType = parseType();
            m.name = expect(TokenType::Id, "method name").lexeme;
            expect(TokenType::LParen, "'(' after method name");
            if (!check(TokenType::RParen)) m.params = parseParams();
            expect(TokenType::RParen, "')' after parameter list");
            expect(TokenType::Semi, "';' after interface method");
            d.methods.push_back(std::move(m));
        } catch (const ParseError&) {
            synchronizeMember();
        }
        if (pos == before) advance();
    }
    expect(TokenType::RBrace, "'}' closing interface");
    return d;
}

ClassDecl Parser::parseClass() {
    ClassDecl c;
    const Token& start = peek();
    c.line = start.line;
    c.col = start.col;
    advance();  // 'class'
    c.name = expect(TokenType::Id, "class name").lexeme;
    if (match(TokenType::KwExtends)) c.extendsName = expect(TokenType::Id, "parent class name").lexeme;
    if (match(TokenType::KwImplements)) {
        c.implementsNames.push_back(expect(TokenType::Id, "interface name").lexeme);
        while (match(TokenType::Comma))
            c.implementsNames.push_back(expect(TokenType::Id, "interface name").lexeme);
    }
    expect(TokenType::LBrace, "'{' opening class body");
    while (!check(TokenType::RBrace) && !isAtEnd()) {
        size_t before = pos;
        try {
            // Constructor: "ClassName ( params ) block".  It is recognised by
            // the member name being the class name immediately followed by '('.
            bool isStatic = match(TokenType::KwStatic);
            if (check(TokenType::Id) && peek().lexeme == c.name &&
                peek(1).type == TokenType::LParen) {
                MethodDecl m;
                m.line = peek().line;
                m.col = peek().col;
                m.isCtor = true;
                m.isStatic = isStatic;
                m.name = c.name;
                m.retType.base = "void";
                advance();  // class name
                expect(TokenType::LParen, "'(' in constructor");
                if (!check(TokenType::RParen)) m.params = parseParams();
                expect(TokenType::RParen, "')' after constructor parameters");
                m.body = parseBlock();
                c.methods.push_back(std::move(m));
                continue;
            }
            Type t = parseType();
            const Token& nameTok = expect(TokenType::Id, "member name");
            if (check(TokenType::LParen)) {
                MethodDecl m;
                m.line = nameTok.line;
                m.col = nameTok.col;
                m.retType = t;
                m.name = nameTok.lexeme;
                m.isStatic = isStatic;
                advance();  // '('
                if (!check(TokenType::RParen)) m.params = parseParams();
                expect(TokenType::RParen, "')' after parameter list");
                m.body = parseBlock();
                c.methods.push_back(std::move(m));
            } else {
                FieldDecl f;
                f.line = nameTok.line;
                f.col = nameTok.col;
                f.type = t;
                f.name = nameTok.lexeme;
                f.isStatic = isStatic;
                expect(TokenType::Semi, "';' after field declaration");
                c.fields.push_back(std::move(f));
            }
        } catch (const ParseError&) {
            synchronizeMember();
        }
        if (pos == before) advance();
    }
    expect(TokenType::RBrace, "'}' closing class body");
    return c;
}

// ---------------------------------------------------------------------------
// Types and parameters
// ---------------------------------------------------------------------------

Type Parser::parseType() {
    Type t;
    const Token& tk = peek();
    t.line = tk.line;
    t.col = tk.col;
    if (match(TokenType::KwInt))         t.base = "int";
    else if (match(TokenType::KwBool))   t.base = "bool";
    else if (match(TokenType::KwString)) t.base = "string";
    else if (match(TokenType::KwVoid))   t.base = "void";
    else if (check(TokenType::Id))       t.base = advance().lexeme;
    else error("a type name");
    if (match(TokenType::LBracket)) {
        expect(TokenType::RBracket, "']' in array type");
        t.isArray = true;
    }
    return t;
}

std::vector<Param> Parser::parseParams() {
    std::vector<Param> ps;
    Param first;
    first.line = peek().line;
    first.col = peek().col;
    first.type = parseType();
    first.name = expect(TokenType::Id, "parameter name").lexeme;
    ps.push_back(std::move(first));
    while (match(TokenType::Comma)) {
        Param p;
        p.line = peek().line;
        p.col = peek().col;
        p.type = parseType();
        p.name = expect(TokenType::Id, "parameter name").lexeme;
        ps.push_back(std::move(p));
    }
    return ps;
}

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

std::shared_ptr<BlockStmt> Parser::parseBlock() {
    auto b = std::make_shared<BlockStmt>();
    b->line = peek().line;
    b->col = peek().col;
    expect(TokenType::LBrace, "'{' opening block");
    while (!check(TokenType::RBrace) && !isAtEnd()) {
        size_t before = pos;
        try {
            b->stmts.push_back(parseStmt());
        } catch (const ParseError&) {
            synchronizeStatement();
        }
        if (pos == before) advance();
    }
    expect(TokenType::RBrace, "'}' closing block");
    return b;
}

bool Parser::looksLikeVarDecl() const {
    if (check(TokenType::KwInt) || check(TokenType::KwBool) ||
        check(TokenType::KwString) || check(TokenType::KwVoid)) return true;
    if (check(TokenType::Id)) {
        if (peek(1).type == TokenType::Id) return true;
        if (peek(1).type == TokenType::LBracket &&
            peek(2).type == TokenType::RBracket &&
            peek(3).type == TokenType::Id) return true;
    }
    return false;
}

StmtPtr Parser::parseVarDecl() {
    auto s = std::make_shared<VarDeclStmt>();
    s->line = peek().line;
    s->col = peek().col;
    s->type = parseType();
    s->name = expect(TokenType::Id, "variable name").lexeme;
    if (match(TokenType::Assign)) s->init = parseExpr();
    expect(TokenType::Semi, "';' after variable declaration");
    return s;
}

StmtPtr Parser::parseStmt() {
    const Token& start = peek();
    if (check(TokenType::LBrace)) return parseBlock();

    if (match(TokenType::KwIf)) {
        auto s = std::make_shared<IfStmt>();
        s->line = start.line; s->col = start.col;
        expect(TokenType::LParen, "'(' after 'if'");
        s->cond = parseExpr();
        expect(TokenType::RParen, "')' after condition");
        s->thenB = parseStmt();
        if (match(TokenType::KwElse)) s->elseB = parseStmt();
        return s;
    }
    if (match(TokenType::KwWhile)) {
        auto s = std::make_shared<WhileStmt>();
        s->line = start.line; s->col = start.col;
        expect(TokenType::LParen, "'(' after 'while'");
        s->cond = parseExpr();
        expect(TokenType::RParen, "')' after condition");
        s->body = parseStmt();
        return s;
    }
    if (match(TokenType::KwFor)) {
        auto s = std::make_shared<ForStmt>();
        s->line = start.line; s->col = start.col;
        expect(TokenType::LParen, "'(' after 'for'");
        if (!check(TokenType::Semi)) {
            if (looksLikeVarDecl()) {
                s->init = parseVarDecl();
            } else {
                auto es = std::make_shared<ExprStmt>();
                es->line = peek().line; es->col = peek().col;
                es->expr = parseExpr();
                expect(TokenType::Semi, "';' after for-loop initializer");
                s->init = es;
            }
        } else {
            advance();
        }
        if (!check(TokenType::Semi)) s->cond = parseExpr();
        expect(TokenType::Semi, "';' after for-loop condition");
        if (!check(TokenType::RParen)) {
            auto es = std::make_shared<ExprStmt>();
            es->line = peek().line; es->col = peek().col;
            es->expr = parseExpr();
            s->update = es;
        }
        expect(TokenType::RParen, "')' after for-loop header");
        s->body = parseStmt();
        return s;
    }
    if (match(TokenType::KwReturn)) {
        auto s = std::make_shared<ReturnStmt>();
        s->line = start.line; s->col = start.col;
        if (!check(TokenType::Semi)) s->value = parseExpr();
        expect(TokenType::Semi, "';' after return statement");
        return s;
    }
    if (match(TokenType::KwBreak)) {
        auto s = std::make_shared<BreakStmt>();
        s->line = start.line; s->col = start.col;
        expect(TokenType::Semi, "';' after 'break'");
        return s;
    }
    if (match(TokenType::KwContinue)) {
        auto s = std::make_shared<ContinueStmt>();
        s->line = start.line; s->col = start.col;
        expect(TokenType::Semi, "';' after 'continue'");
        return s;
    }
    if (match(TokenType::Semi)) {
        auto s = std::make_shared<ExprStmt>();
        s->line = start.line; s->col = start.col;
        return s;
    }
    if (looksLikeVarDecl()) return parseVarDecl();

    auto es = std::make_shared<ExprStmt>();
    es->line = start.line; es->col = start.col;
    es->expr = parseExpr();
    expect(TokenType::Semi, "';' after expression statement");
    return es;
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

ExprPtr Parser::parseExpr() { return parseAssign(); }

ExprPtr Parser::parseAssign() {
    ExprPtr lhs = parseOr();
    if (match(TokenType::Assign)) {
        auto e = std::make_shared<AssignExpr>();
        e->line = lhs->line; e->col = lhs->col;
        e->target = lhs;
        e->value = parseAssign();
        return e;
    }
    return lhs;
}

ExprPtr Parser::parseOr() {
    ExprPtr e = parseAnd();
    while (check(TokenType::OrOr)) {
        const Token& opTok = advance();
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = "||"; r->lhs = e; r->rhs = parseAnd();
        (void)opTok;
        e = r;
    }
    return e;
}

ExprPtr Parser::parseAnd() {
    ExprPtr e = parseEquality();
    while (check(TokenType::AndAnd)) {
        advance();
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = "&&"; r->lhs = e; r->rhs = parseEquality();
        e = r;
    }
    return e;
}

ExprPtr Parser::parseEquality() {
    ExprPtr e = parseRelational();
    while (check(TokenType::Eq) || check(TokenType::Neq)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = op; r->lhs = e; r->rhs = parseRelational();
        e = r;
    }
    return e;
}

ExprPtr Parser::parseRelational() {
    ExprPtr e = parseAdditive();
    while (check(TokenType::Lt) || check(TokenType::Le) ||
           check(TokenType::Gt) || check(TokenType::Ge)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = op; r->lhs = e; r->rhs = parseAdditive();
        e = r;
    }
    return e;
}

ExprPtr Parser::parseAdditive() {
    ExprPtr e = parseMultiplicative();
    while (check(TokenType::Plus) || check(TokenType::Minus)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = op; r->lhs = e; r->rhs = parseMultiplicative();
        e = r;
    }
    return e;
}

ExprPtr Parser::parseMultiplicative() {
    ExprPtr e = parseUnary();
    while (check(TokenType::Star) || check(TokenType::Slash) || check(TokenType::Percent)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->line = e->line; r->col = e->col;
        r->op = op; r->lhs = e; r->rhs = parseUnary();
        e = r;
    }
    return e;
}

ExprPtr Parser::parseUnary() {
    if (check(TokenType::Not) || check(TokenType::Minus)) {
        const Token& opTok = advance();
        auto u = std::make_shared<UnaryExpr>();
        u->line = opTok.line; u->col = opTok.col;
        u->op = opTok.lexeme;
        u->operand = parseUnary();
        return u;
    }
    return parsePostfix();
}

std::vector<ExprPtr> Parser::parseArgs() {
    std::vector<ExprPtr> a;
    a.push_back(parseExpr());
    while (match(TokenType::Comma)) a.push_back(parseExpr());
    return a;
}

ExprPtr Parser::parsePostfix() {
    ExprPtr e = parsePrimary();
    while (true) {
        if (check(TokenType::LBracket)) {
            advance();
            auto i = std::make_shared<IndexExpr>();
            i->line = e->line; i->col = e->col;
            i->array = e;
            i->index = parseExpr();
            expect(TokenType::RBracket, "']' after index expression");
            e = i;
        } else if (check(TokenType::Dot)) {
            advance();
            auto f = std::make_shared<FieldExpr>();
            f->line = e->line; f->col = e->col;
            f->object = e;
            f->field = expect(TokenType::Id, "field or method name after '.'").lexeme;
            e = f;
        } else if (check(TokenType::LParen)) {
            advance();
            auto c = std::make_shared<CallExpr>();
            c->line = e->line; c->col = e->col;
            c->callee = e;
            if (!check(TokenType::RParen)) c->args = parseArgs();
            expect(TokenType::RParen, "')' after call arguments");
            e = c;
        } else {
            break;
        }
    }
    return e;
}

ExprPtr Parser::parsePrimary() {
    const Token& tk = peek();

    if (match(TokenType::IntLit)) {
        auto e = std::make_shared<IntLitExpr>();
        e->line = tk.line; e->col = tk.col;
        e->raw = tk.lexeme;
        return e;
    }
    if (match(TokenType::StringLit)) {
        auto e = std::make_shared<StrLitExpr>();
        e->line = tk.line; e->col = tk.col;
        e->value = tk.lexeme;
        return e;
    }
    if (match(TokenType::CharLit)) {
        auto e = std::make_shared<CharLitExpr>();
        e->line = tk.line; e->col = tk.col;
        e->value = tk.lexeme.empty() ? '\0' : tk.lexeme[0];
        return e;
    }
    if (match(TokenType::KwTrue)) {
        auto e = std::make_shared<BoolLitExpr>();
        e->line = tk.line; e->col = tk.col; e->value = true;
        return e;
    }
    if (match(TokenType::KwFalse)) {
        auto e = std::make_shared<BoolLitExpr>();
        e->line = tk.line; e->col = tk.col; e->value = false;
        return e;
    }
    if (match(TokenType::KwNull)) {
        auto e = std::make_shared<NullLitExpr>();
        e->line = tk.line; e->col = tk.col;
        return e;
    }
    if (match(TokenType::KwThis)) {
        auto e = std::make_shared<ThisExpr>();
        e->line = tk.line; e->col = tk.col;
        return e;
    }
    if (match(TokenType::Id)) {
        auto e = std::make_shared<IdentExpr>();
        e->line = tk.line; e->col = tk.col;
        e->name = tk.lexeme;
        return e;
    }
    if (match(TokenType::LParen)) {
        ExprPtr e = parseExpr();
        expect(TokenType::RParen, "')' after expression");
        return e;
    }
    if (match(TokenType::KwNew)) {
        // Base type only: '[' after 'new T' starts an array creation, it is not
        // a "[]" suffix of the type.
        Type base;
        base.line = peek().line;
        base.col = peek().col;
        if (match(TokenType::KwInt))         base.base = "int";
        else if (match(TokenType::KwBool))   base.base = "bool";
        else if (match(TokenType::KwString)) base.base = "string";
        else if (check(TokenType::Id))       base.base = advance().lexeme;
        else error("a type name after 'new'");

        if (match(TokenType::LBracket)) {
            auto e = std::make_shared<NewArrayExpr>();
            e->line = tk.line; e->col = tk.col;
            e->elemType = base;
            e->size = parseExpr();
            expect(TokenType::RBracket, "']' after array size");
            return e;
        }
        expect(TokenType::LParen, "'(' after class name in 'new'");
        auto e = std::make_shared<NewObjectExpr>();
        e->line = tk.line; e->col = tk.col;
        e->className = base.base;
        if (!check(TokenType::RParen)) e->args = parseArgs();
        expect(TokenType::RParen, "')' after constructor arguments");
        return e;
    }
    error("an expression");
}

// ---------------------------------------------------------------------------
// AST debug printer (stage "parse" output)
// ---------------------------------------------------------------------------

static void ind(std::ostream& o, int n) { for (int i = 0; i < n; i++) o << "  "; }

void dumpExpr(const ExprPtr& e, std::ostream& o, int d) {
    if (!e) { ind(o, d); o << "<null>\n"; return; }
    ind(o, d);
    if (auto x = dynamic_cast<IntLitExpr*>(e.get()))       o << "IntLit(" << x->raw << ")\n";
    else if (auto x = dynamic_cast<StrLitExpr*>(e.get()))  o << "StrLit(\"" << x->value << "\")\n";
    else if (auto x = dynamic_cast<CharLitExpr*>(e.get())) o << "CharLit('" << x->value << "')\n";
    else if (auto x = dynamic_cast<BoolLitExpr*>(e.get())) o << "BoolLit(" << (x->value ? "true" : "false") << ")\n";
    else if (dynamic_cast<NullLitExpr*>(e.get()))          o << "NullLit\n";
    else if (dynamic_cast<ThisExpr*>(e.get()))             o << "This\n";
    else if (auto x = dynamic_cast<IdentExpr*>(e.get()))   o << "Ident(" << x->name << ")\n";
    else if (auto x = dynamic_cast<BinaryExpr*>(e.get())) {
        o << "Binary(" << x->op << ")\n";
        dumpExpr(x->lhs, o, d + 1);
        dumpExpr(x->rhs, o, d + 1);
    } else if (auto x = dynamic_cast<UnaryExpr*>(e.get())) {
        o << "Unary(" << x->op << ")\n";
        dumpExpr(x->operand, o, d + 1);
    } else if (auto x = dynamic_cast<AssignExpr*>(e.get())) {
        o << "Assign\n";
        dumpExpr(x->target, o, d + 1);
        dumpExpr(x->value, o, d + 1);
    } else if (auto x = dynamic_cast<CallExpr*>(e.get())) {
        o << "Call\n";
        dumpExpr(x->callee, o, d + 1);
        for (auto& a : x->args) dumpExpr(a, o, d + 1);
    } else if (auto x = dynamic_cast<IndexExpr*>(e.get())) {
        o << "Index\n";
        dumpExpr(x->array, o, d + 1);
        dumpExpr(x->index, o, d + 1);
    } else if (auto x = dynamic_cast<FieldExpr*>(e.get())) {
        o << "Field(." << x->field << ")\n";
        dumpExpr(x->object, o, d + 1);
    } else if (auto x = dynamic_cast<NewArrayExpr*>(e.get())) {
        o << "NewArray(" << x->elemType.base << ")\n";
        dumpExpr(x->size, o, d + 1);
    } else if (auto x = dynamic_cast<NewObjectExpr*>(e.get())) {
        o << "NewObject(" << x->className << ")\n";
        for (auto& a : x->args) dumpExpr(a, o, d + 1);
    } else {
        o << "?\n";
    }
}

void dumpStmt(const StmtPtr& s, std::ostream& o, int d) {
    if (!s) { ind(o, d); o << "<null>\n"; return; }
    ind(o, d);
    if (auto x = dynamic_cast<BlockStmt*>(s.get())) {
        o << "Block\n";
        for (auto& st : x->stmts) dumpStmt(st, o, d + 1);
    } else if (auto x = dynamic_cast<IfStmt*>(s.get())) {
        o << "If\n";
        ind(o, d + 1); o << "cond:\n"; dumpExpr(x->cond, o, d + 2);
        ind(o, d + 1); o << "then:\n"; dumpStmt(x->thenB, o, d + 2);
        if (x->elseB) { ind(o, d + 1); o << "else:\n"; dumpStmt(x->elseB, o, d + 2); }
    } else if (auto x = dynamic_cast<WhileStmt*>(s.get())) {
        o << "While\n"; dumpExpr(x->cond, o, d + 1); dumpStmt(x->body, o, d + 1);
    } else if (auto x = dynamic_cast<ForStmt*>(s.get())) {
        o << "For\n";
        ind(o, d + 1); o << "init:\n"; dumpStmt(x->init, o, d + 2);
        ind(o, d + 1); o << "cond:\n"; dumpExpr(x->cond, o, d + 2);
        ind(o, d + 1); o << "update:\n"; dumpStmt(x->update, o, d + 2);
        ind(o, d + 1); o << "body:\n"; dumpStmt(x->body, o, d + 2);
    } else if (auto x = dynamic_cast<ReturnStmt*>(s.get())) {
        o << "Return\n"; if (x->value) dumpExpr(x->value, o, d + 1);
    } else if (dynamic_cast<BreakStmt*>(s.get())) {
        o << "Break\n";
    } else if (dynamic_cast<ContinueStmt*>(s.get())) {
        o << "Continue\n";
    } else if (auto x = dynamic_cast<ExprStmt*>(s.get())) {
        o << "ExprStmt\n"; if (x->expr) dumpExpr(x->expr, o, d + 1);
    } else if (auto x = dynamic_cast<VarDeclStmt*>(s.get())) {
        o << "VarDecl(" << x->type.base << (x->type.isArray ? "[]" : "") << " " << x->name << ")\n";
        if (x->init) dumpExpr(x->init, o, d + 1);
    } else {
        o << "?\n";
    }
}

void dumpProgram(const Program& p, std::ostream& o) {
    for (auto& im : p.imports) o << "Import " << im.name << "\n";
    for (auto& iface : p.interfaces) {
        o << "Interface " << iface.name << "\n";
        for (auto& m : iface.methods) {
            o << "  Method " << m.retType.base << (m.retType.isArray ? "[]" : "") << " " << m.name << "(";
            for (size_t i = 0; i < m.params.size(); ++i) {
                if (i) o << ", ";
                o << m.params[i].type.base << (m.params[i].type.isArray ? "[]" : "")
                  << " " << m.params[i].name;
            }
            o << ")\n";
        }
    }
    for (auto& c : p.classes) {
        o << "Class " << c.name;
        if (!c.extendsName.empty()) o << " extends " << c.extendsName;
        if (!c.implementsNames.empty()) {
            o << " implements ";
            for (size_t i = 0; i < c.implementsNames.size(); ++i) {
                if (i) o << ", ";
                o << c.implementsNames[i];
            }
        }
        o << "\n";
        for (auto& f : c.fields) {
            o << "  Field(" << f.type.base << (f.type.isArray ? "[]" : "") << " " << f.name << ")"
              << (f.isStatic ? " [static]" : "") << "\n";
        }
        for (auto& m : c.methods) {
            o << "  " << (m.isCtor ? "Ctor " : "Method ")
              << m.retType.base << (m.retType.isArray ? "[]" : "") << " " << m.name << "(";
            for (size_t i = 0; i < m.params.size(); ++i) {
                if (i) o << ", ";
                o << m.params[i].type.base << (m.params[i].type.isArray ? "[]" : "")
                  << " " << m.params[i].name;
            }
            o << ")" << (m.isStatic ? " [static]" : "") << "\n";
            if (m.body) for (auto& s : m.body->stmts) dumpStmt(s, o, 2);
        }
    }
}
