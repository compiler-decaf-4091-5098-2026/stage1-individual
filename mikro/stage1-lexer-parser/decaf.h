#pragma once
#include <string>
#include <vector>
#include <memory>
#include <stdexcept>
#include <iostream>
#include <unordered_map>
#include <cstdint>

enum class TokenType {
    KwClass, KwExtends, KwImplements, KwInterface,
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
    TokenType type;
    std::string lexeme;
    int line;
    int col;
};

const char* tokenTypeName(TokenType t);

class Lexer {
public:
    explicit Lexer(std::string source);
    std::vector<Token> tokenize();
private:
    std::string src;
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
    [[noreturn]] void error(const std::string& msg, int l, int c);
};

struct Expr { virtual ~Expr() = default; };
using ExprPtr = std::shared_ptr<Expr>;

struct IntLitExpr   : Expr { long long value = 0; };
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
struct NewArrayExpr : Expr { std::string elemType; ExprPtr size; };
struct NewObjectExpr: Expr { std::string className; std::vector<ExprPtr> args; };

struct Stmt { virtual ~Stmt() = default; };
using StmtPtr = std::shared_ptr<Stmt>;

struct BlockStmt    : Stmt { std::vector<StmtPtr> stmts; };
struct IfStmt       : Stmt { ExprPtr cond; StmtPtr thenB, elseB; };
struct WhileStmt    : Stmt { ExprPtr cond; StmtPtr body; };
struct ForStmt      : Stmt { StmtPtr init; ExprPtr cond; StmtPtr update; StmtPtr body; };
struct ReturnStmt   : Stmt { ExprPtr value; };
struct BreakStmt    : Stmt {};
struct ContinueStmt : Stmt {};
struct ExprStmt     : Stmt { ExprPtr expr; };
struct VarDeclStmt  : Stmt { std::string type; bool isArray = false;
                             std::string name; ExprPtr init; };

struct Type      { std::string base; bool isArray = false; };
struct Param     { Type type; std::string name; };
struct FieldDecl { Type type; std::string name; bool isStatic = false; };
struct MethodDecl{
    Type retType; std::string name; bool isStatic = false;
    std::vector<Param> params;
    std::shared_ptr<BlockStmt> body;
};
struct ClassDecl {
    std::string name, extendsName;
    std::vector<std::string> implementsNames;
    std::vector<FieldDecl> fields;
    std::vector<MethodDecl> methods;
};
struct Program { std::vector<ClassDecl> classes; };

void dumpProgram(const Program& p, std::ostream& out);
void dumpExpr   (const ExprPtr&  e, std::ostream& out, int indent);
void dumpStmt   (const StmtPtr&  s, std::ostream& out, int indent);

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);
    Program parse();
private:
    std::vector<Token> tokens;
    size_t pos = 0;

    const Token& peek(int offset = 0) const;
    const Token& advance();
    bool check(TokenType t) const;
    bool match(TokenType t);
    const Token& expect(TokenType t, const std::string& what);
    [[noreturn]] void error(const std::string& msg);

    ClassDecl parseClass();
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