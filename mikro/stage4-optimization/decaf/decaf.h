// decaf.h -- lexer, AST and parser of the Decaf compiler.
//
// The language is the object-oriented Decaf dialect used in stage 1: classes,
// interfaces, single inheritance, static members, methods, arrays and strings.
// Stage 2 keeps the syntax of stage 1 and adds interface declarations, import
// declarations (external C functions, needed by stage 3) and multiple-error
// reporting instead of aborting on the first problem.
#pragma once

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------------------
// Diagnostics
// ---------------------------------------------------------------------------

struct Diagnostic {
    int line = 0;
    int col = 0;
    std::string stage;    // "lexer", "parser", "semantic"
    std::string message;
};

// Collects every diagnostic instead of aborting on the first error, so that a
// single compiler run reports as many independent problems as it can find.
class DiagnosticSink {
public:
    explicit DiagnosticSink(std::string file) : fileName(std::move(file)) {}

    void error(int line, int col, const std::string& stage, const std::string& message);
    bool hasErrors() const { return !diags.empty(); }
    size_t errorCount() const { return diags.size(); }
    const std::vector<Diagnostic>& all() const { return diags; }

    // Renders "file:line:col: error: message" lines, one per diagnostic.
    void print(std::ostream& os) const;

private:
    std::string fileName;
    std::vector<Diagnostic> diags;
    // Hard limit: a badly broken file must not produce thousands of follow-up
    // errors.  Once the limit is reached only one final note is emitted.
    static const size_t kMaxErrors = 200;
    bool limitReported = false;
};

// ---------------------------------------------------------------------------
// Tokens
// ---------------------------------------------------------------------------

enum class TokenType {
    KwClass, KwExtends, KwImplements, KwInterface, KwImport,
    KwIf, KwElse, KwWhile, KwFor, KwReturn, KwBreak, KwContinue,
    KwNew, KwThis, KwNull, KwTrue, KwFalse,
    KwInt, KwBool, KwString, KwVoid, KwStatic,
    Id, IntLit, StringLit, CharLit,
    Plus, Minus, Star, Slash, Percent,
    Assign, Eq, Neq, Lt, Le, Gt, Ge,
    AndAnd, OrOr, Not,
    Comma, Semi, Colon, Dot,
    LParen, RParen, LBracket, RBracket, LBrace, RBrace,
    Eof, Error
};

struct Token {
    TokenType type = TokenType::Error;
    std::string lexeme;
    int line = 0;
    int col = 0;
};

const char* tokenTypeName(TokenType t);

class Lexer {
public:
    Lexer(std::string source, DiagnosticSink& sink);
    std::vector<Token> tokenize();

private:
    std::string src;
    DiagnosticSink& diags;
    size_t pos = 0;
    int line = 1, col = 1;

    char peek(int offset = 0) const;
    char advance();
    bool isAtEnd() const;
    void skipWhitespaceAndComments();
    Token identOrKeyword();
    Token number();
    Token stringLit();
    Token charLit();
    Token punct();
    void error(const std::string& msg, int l, int c);
};

// ---------------------------------------------------------------------------
// Abstract syntax tree (produced by the parser, consumed by the semantic
// analyzer).  Every node carries the source position of its first token so
// that later phases can report file:line:column.
// ---------------------------------------------------------------------------

// Surface syntax of a type: base name plus optional single "[]" suffix.
struct Type {
    std::string base;
    bool isArray = false;
    int line = 0, col = 0;
};

struct Expr {
    int line = 0, col = 0;
    virtual ~Expr() = default;
};
using ExprPtr = std::shared_ptr<Expr>;

struct IntLitExpr   : Expr { std::string raw; };  // decimal or 0x text; value is computed by sema
struct StrLitExpr   : Expr { std::string value; };
struct CharLitExpr  : Expr { char value = 0; };
struct BoolLitExpr  : Expr { bool value = false; };
struct NullLitExpr  : Expr {};
struct ThisExpr     : Expr {};
struct IdentExpr    : Expr { std::string name; };
struct BinaryExpr   : Expr { std::string op; ExprPtr lhs, rhs; };
struct UnaryExpr    : Expr { std::string op; ExprPtr operand; };
struct AssignExpr   : Expr { ExprPtr target, value; };
struct CallExpr     : Expr { ExprPtr callee; std::vector<ExprPtr> args; };
struct IndexExpr    : Expr { ExprPtr array, index; };
struct FieldExpr    : Expr { ExprPtr object; std::string field; };
struct NewArrayExpr : Expr { Type elemType; ExprPtr size; };
struct NewObjectExpr: Expr { std::string className; std::vector<ExprPtr> args; };

struct Stmt {
    int line = 0, col = 0;
    virtual ~Stmt() = default;
};
using StmtPtr = std::shared_ptr<Stmt>;

struct BlockStmt    : Stmt { std::vector<StmtPtr> stmts; };
struct IfStmt       : Stmt { ExprPtr cond; StmtPtr thenB, elseB; };
struct WhileStmt    : Stmt { ExprPtr cond; StmtPtr body; };
struct ForStmt      : Stmt { StmtPtr init; ExprPtr cond; StmtPtr update; StmtPtr body; };
struct ReturnStmt   : Stmt { ExprPtr value; };
struct BreakStmt    : Stmt {};
struct ContinueStmt : Stmt {};
struct ExprStmt     : Stmt { ExprPtr expr; };
struct VarDeclStmt  : Stmt { Type type; std::string name; ExprPtr init; };

// ---------------------------------------------------------------------------
// Declarations
// ---------------------------------------------------------------------------

struct Param { Type type; std::string name; int line = 0, col = 0; };

struct FieldDecl {
    Type type;
    std::string name;
    bool isStatic = false;
    int line = 0, col = 0;
};

struct MethodDecl {
    Type retType;               // "void" for constructors
    std::string name;
    bool isStatic = false;
    bool isCtor = false;
    std::vector<Param> params;
    std::shared_ptr<BlockStmt> body;
    int line = 0, col = 0;
};

struct ClassDecl {
    std::string name;
    std::string extendsName;
    std::vector<std::string> implementsNames;
    std::vector<FieldDecl> fields;
    std::vector<MethodDecl> methods;   // methods and constructors, in source order
    int line = 0, col = 0;
};

// Signature of a method declared inside an interface.
struct InterfaceMethod { Type retType; std::string name; std::vector<Param> params; int line = 0, col = 0; };

struct InterfaceDecl {
    std::string name;
    std::vector<InterfaceMethod> methods;
    int line = 0, col = 0;
};

struct ImportDecl { std::string name; int line = 0, col = 0; };

struct Program {
    std::vector<ClassDecl> classes;
    std::vector<InterfaceDecl> interfaces;
    std::vector<ImportDecl> imports;
};

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

class Parser {
public:
    Parser(std::vector<Token> tokens, DiagnosticSink& sink);
    Program parse();

private:
    std::vector<Token> tokens;
    DiagnosticSink& diags;
    size_t pos = 0;

    const Token& peek(int offset = 0) const;
    const Token& advance();
    bool check(TokenType t) const;
    bool match(TokenType t);
    const Token& expect(TokenType t, const std::string& what);

    // Recovery helpers: a parse error is recorded and signalled with ParseError,
    // the nearest recovery point (statement, member, top-level declaration)
    // skips tokens until it can continue.
    [[noreturn]] void error(const std::string& msg);
    void synchronizeStatement();
    void synchronizeMember();
    void synchronizeTopLevel();

    bool isAtEnd() const { return peek().type == TokenType::Eof; }

    ClassDecl parseClass();
    InterfaceDecl parseInterface();
    Type parseType();
    std::vector<Param> parseParams();
    std::shared_ptr<BlockStmt> parseBlock();
    StmtPtr parseStmt();
    StmtPtr parseVarDecl();
    bool looksLikeVarDecl() const;

    ExprPtr parseExpr();
    ExprPtr parseAssign();
    ExprPtr parseOr();
    ExprPtr parseAnd();
    ExprPtr parseEquality();
    ExprPtr parseRelational();
    ExprPtr parseAdditive();
    ExprPtr parseMultiplicative();
    ExprPtr parseUnary();
    ExprPtr parsePostfix();
    ExprPtr parsePrimary();
    std::vector<ExprPtr> parseArgs();
};

// Debug printers (stage "parse" output, also useful while debugging).
void dumpProgram(const Program& p, std::ostream& out);
void dumpExpr   (const ExprPtr&  e, std::ostream& out, int indent);
void dumpStmt   (const StmtPtr&  s, std::ostream& out, int indent);
