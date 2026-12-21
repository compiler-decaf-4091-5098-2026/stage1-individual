// ir.h -- intermediate representation of the Decaf compiler.
//
// The IR is a typed, resolved tree: every identifier has been bound to a
// symbol (local, parameter, field or method), every expression has a type and
// every class has its layout (field offsets, instance size) and its method
// table.  All semantic checks are performed while this tree is built; later
// stages (code generation) only walk the IR and never look at the AST again.
#pragma once

#include "decaf.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct IrClass;
struct IrMethod;
struct IrInterface;

// ---------------------------------------------------------------------------
// Types
// ---------------------------------------------------------------------------

enum class IrTypeKind { Error, Void, Int, Bool, String, Null, Class, Array };

struct IrType {
    IrTypeKind kind = IrTypeKind::Error;
    std::string name;                 // class name for Class types
    std::shared_ptr<IrType> elem;     // element type for Array types

    IrType() = default;
    explicit IrType(IrTypeKind k) : kind(k) {}

    bool isError() const { return kind == IrTypeKind::Error; }
    bool isVoid() const { return kind == IrTypeKind::Void; }
    bool isReference() const {
        return kind == IrTypeKind::Class || kind == IrTypeKind::Array ||
               kind == IrTypeKind::String || kind == IrTypeKind::Null;
    }
};

IrType irIntType();
IrType irBoolType();
IrType irStringType();
IrType irVoidType();
IrType irNullType();
IrType irErrorType();
IrType irClassType(const std::string& name);
IrType irArrayType(const IrType& elem);

bool sameType(const IrType& a, const IrType& b);
// Human readable spelling, e.g. "int", "C[]", "string".
std::string typeToString(const IrType& t);

// ---------------------------------------------------------------------------
// Symbols
// ---------------------------------------------------------------------------

enum class IrSymbolKind { LocalVar, Param, Field, StaticField };

struct IrSymbol {
    std::string name;
    IrType type;
    IrSymbolKind kind = IrSymbolKind::LocalVar;
    IrClass* ownerClass = nullptr;
    IrMethod* ownerMethod = nullptr;
    int slot = -1;      // frame slot for locals/parameters (8 bytes each)
    int offset = 0;     // byte offset inside an object for instance fields
    int line = 0, col = 0;
};

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

struct IrNode {
    int line = 0, col = 0;
    virtual ~IrNode() = default;
};

struct IrExpr : IrNode {
    IrType type;
};
using IrExprPtr = std::shared_ptr<IrExpr>;

struct IrIntLit : IrExpr {
    long long value = 0;
    std::string raw;   // original spelling, kept for the IR dump
};
struct IrBoolLit : IrExpr { bool value = false; };
struct IrStrLit  : IrExpr { std::string value; };
struct IrNullLit : IrExpr {};
struct IrThis    : IrExpr { IrSymbol* symbol = nullptr; };
struct IrVar     : IrExpr { IrSymbol* symbol = nullptr; };

struct IrFieldAccess : IrExpr {
    IrExprPtr object;
    IrSymbol* field = nullptr;
};

struct IrIndex : IrExpr {
    IrExprPtr array;
    IrExprPtr index;
};

struct IrImport;

struct IrCall : IrExpr {
    IrMethod* method = nullptr;
    IrImport* external = nullptr;
    IrExprPtr receiver;             // null for static and external calls
    std::vector<IrExprPtr> args;
};

struct IrNewObject : IrExpr {
    IrClass* cls = nullptr;
    IrMethod* ctor = nullptr;       // null when the default (zero-arg) one is used
    std::vector<IrExprPtr> args;
};

struct IrNewArray : IrExpr {
    IrType elemType;
    IrExprPtr size;
};

struct IrAssign : IrExpr {
    IrExprPtr target;
    IrExprPtr value;
};

struct IrBinary : IrExpr {
    std::string op;
    IrExprPtr lhs, rhs;
};

struct IrUnary : IrExpr {
    std::string op;
    IrExprPtr operand;
};

// A node that carries an error and no meaningful type; keeps the tree shape
// intact so that checking can continue after an error.
struct IrErrorExpr : IrExpr {};

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

struct IrStmt : IrNode { virtual ~IrStmt() = default; };
using IrStmtPtr = std::shared_ptr<IrStmt>;

struct IrBlock : IrStmt {
    std::vector<IrStmtPtr> stmts;
};
struct IrVarDeclStmt : IrStmt {
    IrSymbol* symbol = nullptr;
    IrExprPtr init;                 // may be null (undefined value, default zero)
};
struct IrExprStmt : IrStmt { IrExprPtr expr; };
struct IrIfStmt : IrStmt {
    IrExprPtr cond;
    IrStmtPtr thenB, elseB;
};
struct IrWhileStmt : IrStmt {
    IrExprPtr cond;
    IrStmtPtr body;
};
struct IrForStmt : IrStmt {
    IrStmtPtr init;
    IrExprPtr cond;
    IrStmtPtr update;
    IrStmtPtr body;
};
struct IrReturnStmt : IrStmt { IrExprPtr value; };
struct IrBreakStmt : IrStmt {};
struct IrContinueStmt : IrStmt {};
struct IrEmptyStmt : IrStmt {};

// ---------------------------------------------------------------------------
// Declarations
// ---------------------------------------------------------------------------

struct IrImport {
    std::string name;
    int line = 0, col = 0;
};

struct IrMethod {
    std::string name;
    IrType retType;
    bool isStatic = false;
    bool isCtor = false;
    IrClass* owner = nullptr;

    std::vector<std::unique_ptr<IrSymbol>> symbols;  // owns parameters and locals
    std::vector<IrSymbol*> params;
    IrSymbol* thisSymbol = nullptr;                  // null for static methods
    IrStmtPtr body;

    int frameSlots = 0;                              // number of 8-byte slots
    std::string asmName;                             // filled by the code generator
    int line = 0, col = 0;
};

struct IrClass {
    std::string name;
    IrClass* super = nullptr;
    std::string superName;
    std::vector<std::string> interfaceNames;
    std::vector<IrInterface*> interfaces;

    std::vector<std::unique_ptr<IrSymbol>> ownedFields;   // fields declared here
    std::vector<IrSymbol*> instanceFields;                // inherited first, layout order
    std::vector<IrSymbol*> staticFields;
    std::unordered_map<std::string, IrSymbol*> fieldMap;  // name -> field, inherited included
    std::unordered_map<std::string, IrMethod*> methodMap; // name -> method, inherited included

    std::vector<std::unique_ptr<IrMethod>> methods;       // own methods and constructors
    IrMethod* ctor = nullptr;                             // the single constructor, if any
    int instanceSize = 0;                                 // bytes, 8-byte aligned fields
    int line = 0, col = 0;
};

struct IrInterface {
    std::string name;
    std::vector<InterfaceMethod> methods;   // types already resolved later into IrType
    struct Signature {
        IrType retType;
        std::string name;
        std::vector<IrType> paramTypes;
        int line = 0, col = 0;
    };
    std::vector<Signature> signatures;
    int line = 0, col = 0;
};

struct IrProgram {
    std::vector<std::unique_ptr<IrClass>> classes;
    std::vector<std::unique_ptr<IrInterface>> interfaces;
    std::vector<IrImport> imports;   // stable addresses: filled before calls are built

    std::unordered_map<std::string, IrClass*> classTable;
    std::unordered_map<std::string, IrInterface*> interfaceTable;
    std::unordered_map<std::string, IrImport*> importTable;

    IrClass* objectClass = nullptr;  // built-in root class
    IrClass* mainClass = nullptr;
    IrMethod* mainMethod = nullptr;
};

// Debug dump of the IR (stage "ir").
void dumpIr(const IrProgram& program, std::ostream& out);
void dumpIrExpr(const IrExprPtr& e, std::ostream& out, int indent);
void dumpIrStmt(const IrStmtPtr& s, std::ostream& out, int indent);

// ---------------------------------------------------------------------------
// Semantic analysis: AST -> IR
// ---------------------------------------------------------------------------

class SemanticAnalyzer {
public:
    SemanticAnalyzer(const Program& ast, DiagnosticSink& diags);
    IrProgram analyze();

private:
    const Program& ast;
    DiagnosticSink& diags;
    IrProgram program;

    // Source order of classes and interfaces (for deterministic diagnostics).
    std::unordered_map<std::string, const ClassDecl*> classDecls;
    std::unordered_map<std::string, const InterfaceDecl*> interfaceDecls;

    struct ClassState { bool inProgress = false; bool done = false; };
    std::unordered_map<const ClassDecl*, ClassState> classStates;

    struct MethodContext;
    MethodContext* currentMethod = nullptr;

    void collectGlobals();
    void createObjectClass();
    void resolveInterface(IrInterface& iface);
    IrClass* resolveClass(const ClassDecl& decl);
    void resolveClassMembers(IrClass& cls, const ClassDecl& decl);
    void resolveMethodSignature(IrClass& cls, IrMethod& method, const MethodDecl& decl);

    // Type helpers.
    IrType resolveType(const Type& t, bool allowVoid);
    bool assignable(const IrType& to, const IrType& from) const;
    bool isSubclassOf(const IrClass* derived, const IrClass* base) const;
    IrClass* classOf(const IrType& t) const;

    // True when the expression is a class name used as a static receiver.
    bool isClassReference(const ExprPtr& e) const;
    IrExprPtr makeThis(int line, int col);
    bool ensureValue(const IrExprPtr& e, const std::string& where);

    // Declarations lookup.
    IrSymbol* lookupLocal(const std::string& name) const;
    IrSymbol* lookupField(IrClass* cls, const std::string& name) const;
    IrMethod* lookupMethod(IrClass* cls, const std::string& name) const;

    void declareSymbol(IrSymbol* sym);
    IrSymbol* addLocal(const std::string& name, const IrType& type, int line, int col,
                       IrSymbolKind kind);

    // Bodies.
    void buildMethodBody(IrClass& cls, IrMethod& method, const MethodDecl& decl);
    void buildBlockInto(IrBlock& out, const BlockStmt& block, bool newScope);
    IrStmtPtr buildStmt(const StmtPtr& s);
    IrExprPtr buildExpr(const ExprPtr& e);
    IrExprPtr buildLValueCheck(const ExprPtr& e, const std::string& what);

    IrExprPtr buildCall(const CallExpr& call);
    IrExprPtr buildMethodCall(IrExprPtr receiver, IrClass* receiverClass,
                              const std::string& name, const std::vector<ExprPtr>& args,
                              int line, int col);
    IrExprPtr buildImportCall(IrImport& import, const std::vector<ExprPtr>& args,
                              int line, int col);
    IrExprPtr buildNewObject(const NewObjectExpr& e);
    IrExprPtr buildAssignment(const AssignExpr& e);
    IrExprPtr buildBinary(const BinaryExpr& e);
    IrExprPtr buildUnary(const UnaryExpr& e);
    IrExprPtr buildFieldRead(const IrExprPtr& object, IrClass* objectClass,
                             const std::string& field, int line, int col);
    IrExprPtr buildIndex(const IndexExpr& e);
    IrExprPtr errorExpr();

    void checkCondition(const IrExprPtr& cond, const std::string& where);
    void checkArgs(const std::string& what, const std::vector<IrExprPtr>& args,
                   const std::vector<IrType>& params, int line, int col);

    void checkMainMethod();

    // Note helpers.
    void error(int line, int col, const std::string& msg) {
        diags.error(line, col, "semantic", msg);
    }
};

int64_t parseIntegerLiteral(const std::string& raw, bool& ok);
