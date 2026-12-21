#include "decaf.h"
#include <sstream>

Parser::Parser(std::vector<Token> t) : tokens(std::move(t)) {}

const Token& Parser::peek(int off) const {
    size_t i = pos + off;
    if (i >= tokens.size()) i = tokens.size() - 1;
    return tokens[i];
}
const Token& Parser::advance() { return tokens[pos++]; }
bool Parser::check(TokenType t) const { return peek().type == t; }
bool Parser::match(TokenType t) { if (check(t)) { advance(); return true; } return false; }

const Token& Parser::expect(TokenType t, const std::string& what) {
    if (!check(t)) error("expected " + what);
    return advance();
}

void Parser::error(const std::string& msg) {
    const Token& tk = peek();
    std::ostringstream os;
    os << "Parser error at " << tk.line << ":" << tk.col
       << ": " << msg << " (got '" << tk.lexeme << "', "
       << tokenTypeName(tk.type) << ")";
    throw std::runtime_error(os.str());
}

// ---------- Program / classes ----------
Program Parser::parse() {
    Program p;
    while (!check(TokenType::Eof)) p.classes.push_back(parseClass());
    return p;
}

ClassDecl Parser::parseClass() {
    ClassDecl c;
    expect(TokenType::KwClass, "'class'");
    c.name = expect(TokenType::Id, "class name").lexeme;
    if (match(TokenType::KwExtends))
        c.extendsName = expect(TokenType::Id, "parent class name").lexeme;
    if (match(TokenType::KwImplements)) {
        c.implementsNames.push_back(expect(TokenType::Id, "interface name").lexeme);
        while (match(TokenType::Comma))
            c.implementsNames.push_back(expect(TokenType::Id, "interface name").lexeme);
    }
    expect(TokenType::LBrace, "'{'");
    while (!check(TokenType::RBrace) && !check(TokenType::Eof)) {
        bool isStatic = match(TokenType::KwStatic);
        Type t = parseType();
        std::string name = expect(TokenType::Id, "member name").lexeme;
        if (check(TokenType::LParen)) {
            MethodDecl m;
            m.retType = t; m.name = name; m.isStatic = isStatic;
            advance(); // (
            if (!check(TokenType::RParen)) m.params = parseParams();
            expect(TokenType::RParen, "')'");
            m.body = parseBlock();
            c.methods.push_back(std::move(m));
        } else {
            FieldDecl f;
            f.type = t; f.name = name; f.isStatic = isStatic;
            expect(TokenType::Semi, "';'");
            c.fields.push_back(std::move(f));
        }
    }
    expect(TokenType::RBrace, "'}'");
    return c;
}

Type Parser::parseType() {
    Type t;
    if      (match(TokenType::KwInt))    t.base = "int";
    else if (match(TokenType::KwBool))   t.base = "bool";
    else if (match(TokenType::KwString)) t.base = "string";
    else if (match(TokenType::KwVoid))   t.base = "void";
    else if (check(TokenType::Id))       t.base = advance().lexeme;
    else error("expected type");
    if (match(TokenType::LBracket)) {
        expect(TokenType::RBracket, "']'");
        t.isArray = true;
    }
    return t;
}

std::vector<Param> Parser::parseParams() {
    std::vector<Param> ps;
    ps.push_back({parseType(), expect(TokenType::Id, "parameter name").lexeme});
    while (match(TokenType::Comma))
        ps.push_back({parseType(), expect(TokenType::Id, "parameter name").lexeme});
    return ps;
}

std::shared_ptr<BlockStmt> Parser::parseBlock() {
    auto b = std::make_shared<BlockStmt>();
    expect(TokenType::LBrace, "'{'");
    while (!check(TokenType::RBrace) && !check(TokenType::Eof))
        b->stmts.push_back(parseStmt());
    expect(TokenType::RBrace, "'}'");
    return b;
}

// ---------- Statements ----------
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
    Type t = parseType();
    s->type = t.base; s->isArray = t.isArray;
    s->name = expect(TokenType::Id, "variable name").lexeme;
    if (match(TokenType::Assign)) s->init = parseExpr();
    expect(TokenType::Semi, "';'");
    return s;
}

StmtPtr Parser::parseStmt() {
    if (check(TokenType::LBrace)) return parseBlock();

    if (match(TokenType::KwIf)) {
        auto s = std::make_shared<IfStmt>();
        expect(TokenType::LParen, "'('");
        s->cond = parseExpr();
        expect(TokenType::RParen, "')'");
        s->thenB = parseStmt();
        if (match(TokenType::KwElse)) s->elseB = parseStmt();
        return s;
    }
    if (match(TokenType::KwWhile)) {
        auto s = std::make_shared<WhileStmt>();
        expect(TokenType::LParen, "'('");
        s->cond = parseExpr();
        expect(TokenType::RParen, "')'");
        s->body = parseStmt();
        return s;
    }
    if (match(TokenType::KwFor)) {
        auto s = std::make_shared<ForStmt>();
        expect(TokenType::LParen, "'('");
        if (!check(TokenType::Semi)) {
            if (looksLikeVarDecl()) s->init = parseVarDecl();
            else {
                auto es = std::make_shared<ExprStmt>();
                es->expr = parseExpr();
                expect(TokenType::Semi, "';'");
                s->init = es;
            }
        } else advance();
        if (!check(TokenType::Semi)) s->cond = parseExpr();
        expect(TokenType::Semi, "';'");
        if (!check(TokenType::RParen)) {
            auto es = std::make_shared<ExprStmt>();
            es->expr = parseExpr();
            s->update = es;
        }
        expect(TokenType::RParen, "')'");
        s->body = parseStmt();
        return s;
    }
    if (match(TokenType::KwReturn)) {
        auto s = std::make_shared<ReturnStmt>();
        if (!check(TokenType::Semi)) s->value = parseExpr();
        expect(TokenType::Semi, "';'");
        return s;
    }
    if (match(TokenType::KwBreak))    { expect(TokenType::Semi, "';'");
                                        return std::make_shared<BreakStmt>(); }
    if (match(TokenType::KwContinue)) { expect(TokenType::Semi, "';'");
                                        return std::make_shared<ContinueStmt>(); }
    if (match(TokenType::Semi))       { return std::make_shared<ExprStmt>(); }

    if (looksLikeVarDecl()) return parseVarDecl();

    auto es = std::make_shared<ExprStmt>();
    es->expr = parseExpr();
    expect(TokenType::Semi, "';'");
    return es;
}

// ---------- Expressions ----------
ExprPtr Parser::parseExpr() { return parseAssign(); }

ExprPtr Parser::parseAssign() {
    auto lhs = parseOr();
    if (match(TokenType::Assign)) {
        auto e = std::make_shared<AssignExpr>();
        e->target = lhs;
        e->value  = parseAssign();
        return e;
    }
    return lhs;
}

ExprPtr Parser::parseOr() {
    auto e = parseAnd();
    while (match(TokenType::OrOr)) {
        auto r = std::make_shared<BinaryExpr>();
        r->op = "||"; r->lhs = e; r->rhs = parseAnd();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseAnd() {
    auto e = parseEquality();
    while (match(TokenType::AndAnd)) {
        auto r = std::make_shared<BinaryExpr>();
        r->op = "&&"; r->lhs = e; r->rhs = parseEquality();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseEquality() {
    auto e = parseRelational();
    while (check(TokenType::Eq) || check(TokenType::Neq)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->op = op; r->lhs = e; r->rhs = parseRelational();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseRelational() {
    auto e = parseAdditive();
    while (check(TokenType::Lt)||check(TokenType::Le)||check(TokenType::Gt)||check(TokenType::Ge)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->op = op; r->lhs = e; r->rhs = parseAdditive();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseAdditive() {
    auto e = parseMultiplicative();
    while (check(TokenType::Plus) || check(TokenType::Minus)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->op = op; r->lhs = e; r->rhs = parseMultiplicative();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseMultiplicative() {
    auto e = parseUnary();
    while (check(TokenType::Star)||check(TokenType::Slash)||check(TokenType::Percent)) {
        std::string op = advance().lexeme;
        auto r = std::make_shared<BinaryExpr>();
        r->op = op; r->lhs = e; r->rhs = parseUnary();
        e = r;
    }
    return e;
}
ExprPtr Parser::parseUnary() {
    if (check(TokenType::Not) || check(TokenType::Minus)) {
        std::string op = advance().lexeme;
        auto u = std::make_shared<UnaryExpr>();
        u->op = op; u->operand = parseUnary();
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
    auto e = parsePrimary();
    while (true) {
        if (match(TokenType::LBracket)) {
            auto i = std::make_shared<IndexExpr>();
            i->array = e;
            i->index = parseExpr();
            expect(TokenType::RBracket, "']'");
            e = i;
        } else if (match(TokenType::Dot)) {
            auto f = std::make_shared<FieldExpr>();
            f->object = e;
            f->field = expect(TokenType::Id, "field name").lexeme;
            e = f;
        } else if (match(TokenType::LParen)) {
            auto c = std::make_shared<CallExpr>();
            c->callee = e;
            if (!check(TokenType::RParen)) c->args = parseArgs();
            expect(TokenType::RParen, "')'");
            e = c;
        } else break;
    }
    return e;
}

ExprPtr Parser::parsePrimary() {
    if (match(TokenType::IntLit)) {
        auto e = std::make_shared<IntLitExpr>();
        e->value = std::stoll(tokens[pos-1].lexeme);
        return e;
    }
    if (match(TokenType::StringLit)) {
        auto e = std::make_shared<StrLitExpr>();
        e->value = tokens[pos-1].lexeme;
        return e;
    }
    if (match(TokenType::CharLit)) {
        auto e = std::make_shared<CharLitExpr>();
        e->value = tokens[pos-1].lexeme.empty() ? '\0' : tokens[pos-1].lexeme[0];
        return e;
    }
    if (match(TokenType::KwTrue))  { auto e = std::make_shared<BoolLitExpr>(); e->value = true;  return e; }
    if (match(TokenType::KwFalse)) { auto e = std::make_shared<BoolLitExpr>(); e->value = false; return e; }
    if (match(TokenType::KwNull))  return std::make_shared<NullLitExpr>();
    if (match(TokenType::KwThis))  return std::make_shared<ThisExpr>();

    if (match(TokenType::Id)) {
        auto e = std::make_shared<IdentExpr>();
        e->name = tokens[pos-1].lexeme;
        return e;
    }
    if (match(TokenType::LParen)) {
        auto e = parseExpr();
        expect(TokenType::RParen, "')'");
        return e;
    }
    if (match(TokenType::KwNew)) {
        Type t = parseType();
        if (match(TokenType::LBracket)) {
            auto e = std::make_shared<NewArrayExpr>();
            e->elemType = t.base;
            e->size = parseExpr();
            expect(TokenType::RBracket, "']'");
            return e;
        }
        expect(TokenType::LParen, "'('");
        auto e = std::make_shared<NewObjectExpr>();
        e->className = t.base;
        if (!check(TokenType::RParen)) e->args = parseArgs();
        expect(TokenType::RParen, "')'");
        return e;
    }
    error("expected expression");
}

// ===================== AST printer =====================
static void ind(std::ostream& o, int n){ for(int i=0;i<n;i++) o << "  "; }

void dumpExpr(const ExprPtr& e, std::ostream& o, int d) {
    if (!e) { ind(o,d); o << "<null>\n"; return; }
    ind(o,d);
    if (auto x = dynamic_cast<IntLitExpr*>(e.get()))   o << "IntLit("  << x->value << ")\n";
    else if (auto x = dynamic_cast<StrLitExpr*>(e.get())) o << "StrLit(\"" << x->value << "\")\n";
    else if (auto x = dynamic_cast<CharLitExpr*>(e.get()))o << "CharLit('" << x->value << "')\n";
    else if (auto x = dynamic_cast<BoolLitExpr*>(e.get()))o << "BoolLit(" << (x->value?"true":"false") << ")\n";
    else if (dynamic_cast<NullLitExpr*>(e.get()))      o << "NullLit\n";
    else if (dynamic_cast<ThisExpr*>(e.get()))         o << "This\n";
    else if (auto x = dynamic_cast<IdentExpr*>(e.get()))o << "Ident(" << x->name << ")\n";
    else if (auto x = dynamic_cast<BinaryExpr*>(e.get())) {
        o << "Binary(" << x->op << ")\n";
        dumpExpr(x->lhs, o, d+1); dumpExpr(x->rhs, o, d+1);
    }
    else if (auto x = dynamic_cast<UnaryExpr*>(e.get())) {
        o << "Unary(" << x->op << ")\n";
        dumpExpr(x->operand, o, d+1);
    }
    else if (auto x = dynamic_cast<AssignExpr*>(e.get())) {
        o << "Assign\n";
        dumpExpr(x->target, o, d+1); dumpExpr(x->value, o, d+1);
    }
    else if (auto x = dynamic_cast<CallExpr*>(e.get())) {
        o << "Call\n";
        dumpExpr(x->callee, o, d+1);
        for (auto& a : x->args) dumpExpr(a, o, d+1);
    }
    else if (auto x = dynamic_cast<IndexExpr*>(e.get())) {
        o << "Index\n";
        dumpExpr(x->array, o, d+1); dumpExpr(x->index, o, d+1);
    }
    else if (auto x = dynamic_cast<FieldExpr*>(e.get())) {
        o << "Field(." << x->field << ")\n";
        dumpExpr(x->object, o, d+1);
    }
    else if (auto x = dynamic_cast<NewArrayExpr*>(e.get())) {
        o << "NewArray(" << x->elemType << ")\n";
        dumpExpr(x->size, o, d+1);
    }
    else if (auto x = dynamic_cast<NewObjectExpr*>(e.get())) {
        o << "NewObject(" << x->className << ")\n";
        for (auto& a : x->args) dumpExpr(a, o, d+1);
    }
    else o << "?\n";
}

void dumpStmt(const StmtPtr& s, std::ostream& o, int d) {
    if (!s) { ind(o,d); o << "<null>\n"; return; }
    ind(o,d);
    if (auto x = dynamic_cast<BlockStmt*>(s.get())) {
        o << "Block\n";
        for (auto& st : x->stmts) dumpStmt(st, o, d+1);
    } else if (auto x = dynamic_cast<IfStmt*>(s.get())) {
        o << "If\n"; ind(o,d+1); o << "cond:\n"; dumpExpr(x->cond, o, d+2);
        ind(o,d+1); o << "then:\n"; dumpStmt(x->thenB, o, d+2);
        if (x->elseB) { ind(o,d+1); o << "else:\n"; dumpStmt(x->elseB, o, d+2); }
    } else if (auto x = dynamic_cast<WhileStmt*>(s.get())) {
        o << "While\n"; dumpExpr(x->cond, o, d+1); dumpStmt(x->body, o, d+1);
    } else if (auto x = dynamic_cast<ForStmt*>(s.get())) {
        o << "For\n"; ind(o,d+1); o << "init:\n"; dumpStmt(x->init, o, d+2);
        ind(o,d+1); o << "cond:\n"; dumpExpr(x->cond, o, d+2);
        ind(o,d+1); o << "update:\n"; dumpStmt(x->update, o, d+2);
        ind(o,d+1); o << "body:\n"; dumpStmt(x->body, o, d+2);
    } else if (auto x = dynamic_cast<ReturnStmt*>(s.get())) {
        o << "Return\n"; if (x->value) dumpExpr(x->value, o, d+1);
    } else if (dynamic_cast<BreakStmt*>(s.get()))    o << "Break\n";
    else if (dynamic_cast<ContinueStmt*>(s.get()))   o << "Continue\n";
    else if (auto x = dynamic_cast<ExprStmt*>(s.get())) {
        o << "ExprStmt\n"; if (x->expr) dumpExpr(x->expr, o, d+1);
    } else if (auto x = dynamic_cast<VarDeclStmt*>(s.get())) {
        o << "VarDecl(" << x->type << (x->isArray?"[]":"") << " " << x->name << ")\n";
        if (x->init) dumpExpr(x->init, o, d+1);
    } else o << "?\n";
}

void dumpProgram(const Program& p, std::ostream& o) {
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
            o << "  Field(" << f.type.base << (f.type.isArray?"[]":"")
              << " " << f.name << ")"
              << (f.isStatic ? " [static]" : "") << "\n";
        }
        for (auto& m : c.methods) {
            o << "  Method " << m.retType.base << (m.retType.isArray?"[]":"")
              << " " << m.name << "(" << (m.isStatic?"[static] ":"");
            for (size_t i = 0; i < m.params.size(); ++i) {
                if (i) o << ", ";
                o << m.params[i].type.base
                  << (m.params[i].type.isArray?"[]":"")
                  << " " << m.params[i].name;
            }
            o << ")\n";
            if (m.body) for (auto& s : m.body->stmts) dumpStmt(s, o, 2);
        }
    }
}