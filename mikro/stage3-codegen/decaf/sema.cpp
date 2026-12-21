// sema.cpp -- semantic analysis: builds the typed IR, symbol tables and
// performs every static check required by the Decaf specification.
//
// The analyzer works in three steps:
//   1. collect global declarations (classes, interfaces, imported functions);
//   2. resolve every class (super class, interfaces, field layout, method
//      signatures) -- no method bodies are looked at yet, so classes and
//      methods may refer to each other in any order;
//   3. walk every method body top-down with an environment stack, resolving
//      identifiers to symbols and checking all semantic rules while building
//      the IR.
#include "ir.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <sstream>

namespace {

// Parses the magnitude of an integer literal (decimal or 0x...) into an
// unsigned 64-bit value; returns false on overflow.
bool parseMagnitude(const std::string& raw, unsigned long long& out) {
    unsigned long long value = 0;
    size_t i = 0;
    unsigned base = 10;
    if (raw.size() > 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) {
        base = 16;
        i = 2;
    }
    if (i >= raw.size()) return false;
    const unsigned long long limit = std::numeric_limits<unsigned long long>::max();
    for (; i < raw.size(); ++i) {
        char c = raw[i];
        unsigned digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<unsigned>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<unsigned>(c - 'A' + 10);
        else return false;
        if (digit >= base) return false;
        if (value > (limit - digit) / base) return false;
        value = value * base + digit;
    }
    out = value;
    return true;
}

constexpr unsigned long long kInt64MaxMagnitude = 9223372036854775807ULL;   // 2^63-1
constexpr unsigned long long kInt64MinMagnitude = 9223372036854775808ULL;   // 2^63

std::string quoted(const std::string& s) { return "'" + s + "'"; }

}  // namespace

struct SemanticAnalyzer::MethodContext {
    IrClass* cls = nullptr;
    IrMethod* method = nullptr;
    std::vector<std::unordered_map<std::string, IrSymbol*>> scopes;
    int nextSlot = 0;
    int loopDepth = 0;
};

SemanticAnalyzer::SemanticAnalyzer(const Program& ast, DiagnosticSink& diags)
    : ast(ast), diags(diags) {}

// ---------------------------------------------------------------------------
// Driver
// ---------------------------------------------------------------------------

IrProgram SemanticAnalyzer::analyze() {
    createObjectClass();
    collectGlobals();

    for (auto& iface : program.interfaces) resolveInterface(*iface);

    // Class resolution is recursive through the super class; the visited state
    // also detects inheritance cycles.
    for (const auto& decl : ast.classes) {
        if (classDecls.find(decl.name) == classDecls.end() ||
            classDecls[decl.name] != &decl) {
            continue;  // duplicate declaration: already reported, keep the first
        }
        resolveClass(decl);
    }

    // Bodies are built only after every signature is known, so methods and
    // classes may be used before their declaration.
    for (const auto& decl : ast.classes) {
        auto it = program.classTable.find(decl.name);
        if (it == program.classTable.end()) continue;
        IrClass* cls = it->second;
        if (classDecls[decl.name] != &decl) continue;
        for (size_t i = 0; i < decl.methods.size() && i < cls->methods.size(); ++i) {
            buildMethodBody(*cls, *cls->methods[i], decl.methods[i]);
        }
    }

    checkMainMethod();
    return std::move(program);
}

void SemanticAnalyzer::createObjectClass() {
    auto object = std::make_unique<IrClass>();
    object->name = "Object";
    object->super = nullptr;
    object->instanceSize = 0;
    program.objectClass = object.get();
    program.classTable["Object"] = object.get();
    program.classes.push_back(std::move(object));
}

void SemanticAnalyzer::collectGlobals() {
    std::unordered_map<std::string, std::string> globalNames;  // name -> kind

    // Imported (external) functions live in the global scope as well.
    program.imports.reserve(ast.imports.size());
    for (const auto& imp : ast.imports) {
        auto found = globalNames.find(imp.name);
        if (found != globalNames.end()) {
            error(imp.line, imp.col, "redefinition of " + quoted(imp.name) +
                                        " in the global scope (already declared as " +
                                        found->second + ")");
            continue;
        }
        globalNames[imp.name] = "an imported function";
        program.imports.push_back(IrImport{imp.name, imp.line, imp.col});
    }
    for (auto& imp : program.imports) program.importTable[imp.name] = &imp;

    for (const auto& decl : ast.interfaces) {
        if (globalNames.count(decl.name)) {
            error(decl.line, decl.col, "redefinition of " + quoted(decl.name) +
                                          " in the global scope");
            continue;
        }
        globalNames[decl.name] = "an interface";
        interfaceDecls[decl.name] = &decl;
        auto iface = std::make_unique<IrInterface>();
        iface->name = decl.name;
        iface->line = decl.line;
        iface->col = decl.col;
        program.interfaceTable[decl.name] = iface.get();
        program.interfaces.push_back(std::move(iface));
    }

    for (const auto& decl : ast.classes) {
        if (decl.name == "Object") {
            error(decl.line, decl.col,
                  "class name 'Object' is reserved for the built-in root class");
            continue;
        }
        if (globalNames.count(decl.name)) {
            error(decl.line, decl.col, "redefinition of " + quoted(decl.name) +
                                          " in the global scope");
            continue;
        }
        globalNames[decl.name] = "a class";
        classDecls[decl.name] = &decl;
        auto cls = std::make_unique<IrClass>();
        cls->name = decl.name;
        cls->line = decl.line;
        cls->col = decl.col;
        program.classTable[decl.name] = cls.get();
        program.classes.push_back(std::move(cls));
    }
}

// ---------------------------------------------------------------------------
// Types
// ---------------------------------------------------------------------------

IrType SemanticAnalyzer::resolveType(const Type& t, bool allowVoid) {
    IrType base;
    if (t.base == "int") base = irIntType();
    else if (t.base == "bool") base = irBoolType();
    else if (t.base == "string") base = irStringType();
    else if (t.base == "void") base = irVoidType();
    else {
        auto it = program.classTable.find(t.base);
        if (it != program.classTable.end()) {
            base = irClassType(t.base);
        } else if (program.interfaceTable.count(t.base)) {
            error(t.line, t.col, "interface " + quoted(t.base) +
                                     " cannot be used as a type; only classes can be "
                                     "instantiated and passed as values");
            base = irErrorType();
        } else {
            error(t.line, t.col, "unknown type " + quoted(t.base));
            base = irErrorType();
        }
    }
    if (t.isArray) {
        if (base.kind == IrTypeKind::Void) {
            error(t.line, t.col, "array of 'void' is not allowed");
            return irErrorType();
        }
        if (base.isError()) return irErrorType();
        return irArrayType(base);
    }
    if (base.kind == IrTypeKind::Void && !allowVoid) {
        error(t.line, t.col, "type 'void' is not allowed here");
        return irErrorType();
    }
    return base;
}

bool SemanticAnalyzer::isSubclassOf(const IrClass* derived, const IrClass* base) const {
    if (!derived || !base) return false;
    for (const IrClass* c = derived; c; c = c->super) {
        if (c == base) return true;
    }
    return false;
}

bool SemanticAnalyzer::assignable(const IrType& to, const IrType& from) const {
    if (to.isError() || from.isError()) return true;  // suppress cascades
    if (to.kind == from.kind) {
        switch (to.kind) {
            case IrTypeKind::Class: {
                if (to.name == from.name) return true;
                auto fromCls = program.classTable.find(from.name);
                auto toCls = program.classTable.find(to.name);
                if (fromCls == program.classTable.end() || toCls == program.classTable.end())
                    return false;
                return isSubclassOf(fromCls->second, toCls->second);
            }
            case IrTypeKind::Array:
                if (!to.elem || !from.elem) return to.elem == from.elem;
                return sameType(*to.elem, *from.elem);
            default:
                return true;
        }
    }
    if (from.kind == IrTypeKind::Null &&
        (to.kind == IrTypeKind::Class || to.kind == IrTypeKind::Array ||
         to.kind == IrTypeKind::String)) {
        return true;
    }
    return false;
}

IrClass* SemanticAnalyzer::classOf(const IrType& t) const {
    if (t.kind != IrTypeKind::Class) return nullptr;
    auto it = program.classTable.find(t.name);
    return it == program.classTable.end() ? nullptr : it->second;
}

// ---------------------------------------------------------------------------
// Interfaces
// ---------------------------------------------------------------------------

void SemanticAnalyzer::resolveInterface(IrInterface& iface) {
    auto declIt = interfaceDecls.find(iface.name);
    if (declIt == interfaceDecls.end()) return;
    const InterfaceDecl& decl = *declIt->second;

    std::unordered_map<std::string, bool> seen;
    for (const auto& m : decl.methods) {
        IrType ret = resolveType(m.retType, true);
        std::vector<IrType> params;
        std::unordered_map<std::string, bool> paramNames;
        for (const auto& p : m.params) {
            IrType pt = resolveType(p.type, false);
            if (paramNames.count(p.name)) {
                error(p.line, p.col, "duplicate parameter name " + quoted(p.name) +
                                         " in interface method " + quoted(m.name));
            }
            paramNames[p.name] = true;
            params.push_back(pt);
        }
        std::string key = m.name + "(";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i) key += ",";
            key += typeToString(params[i]);
        }
        key += ")";
        if (seen.count(key)) {
            error(m.line, m.col, "duplicate method " + quoted(m.name) +
                                     " in interface " + quoted(iface.name));
            continue;
        }
        seen[key] = true;
        iface.signatures.push_back(IrInterface::Signature{ret, m.name, params, m.line, m.col});
    }
}

// ---------------------------------------------------------------------------
// Classes
// ---------------------------------------------------------------------------

IrClass* SemanticAnalyzer::resolveClass(const ClassDecl& decl) {
    auto it = program.classTable.find(decl.name);
    if (it == program.classTable.end()) return nullptr;
    IrClass* cls = it->second;
    if (cls->name == "Object") return cls;

    ClassState& state = classStates[&decl];
    if (state.done) return cls;
    if (state.inProgress) {
        error(decl.line, decl.col,
              "cyclic inheritance: class " + quoted(decl.name) + " is its own ancestor");
        return program.objectClass;
    }
    state.inProgress = true;

    // Super class.
    if (!decl.extendsName.empty()) {
        auto superIt = program.classTable.find(decl.extendsName);
        if (superIt == program.classTable.end()) {
            if (program.interfaceTable.count(decl.extendsName)) {
                error(decl.line, decl.col, "class " + quoted(decl.name) + " cannot extend interface " +
                                               quoted(decl.extendsName));
            } else {
                error(decl.line, decl.col, "unknown super class " + quoted(decl.extendsName));
            }
            cls->super = program.objectClass;
        } else if (decl.extendsName == decl.name) {
            error(decl.line, decl.col, "class " + quoted(decl.name) + " cannot extend itself");
            cls->super = program.objectClass;
        } else {
            auto superDeclIt = classDecls.find(decl.extendsName);
            IrClass* super = superIt->second;
            if (superDeclIt != classDecls.end()) super = resolveClass(*superDeclIt->second);
            cls->super = super ? super : program.objectClass;
        }
    } else {
        cls->super = program.objectClass;
    }
    cls->superName = cls->super ? cls->super->name : "";

    // Interfaces.
    std::unordered_map<std::string, bool> seenInterfaces;
    for (const auto& name : decl.implementsNames) {
        if (seenInterfaces.count(name)) {
            error(decl.line, decl.col, "interface " + quoted(name) +
                                           " is listed more than once in the implements clause");
            continue;
        }
        seenInterfaces[name] = true;
        auto ifaceIt = program.interfaceTable.find(name);
        if (ifaceIt == program.interfaceTable.end()) {
            if (program.classTable.count(name)) {
                error(decl.line, decl.col, "class " + quoted(decl.name) +
                                               " cannot implement class " + quoted(name) +
                                               "; only interfaces may be implemented");
            } else {
                error(decl.line, decl.col, "unknown interface " + quoted(name));
            }
            continue;
        }
        cls->interfaces.push_back(ifaceIt->second);
        cls->interfaceNames.push_back(name);
    }

    resolveClassMembers(*cls, decl);
    state.inProgress = false;
    state.done = true;
    return cls;
}

void SemanticAnalyzer::resolveClassMembers(IrClass& cls, const ClassDecl& decl) {
    // ---- fields ----
    cls.instanceSize = cls.super ? cls.super->instanceSize : 0;
    if (cls.super) {
        cls.fieldMap = cls.super->fieldMap;
        cls.instanceFields = cls.super->instanceFields;
    }

    for (const auto& f : decl.fields) {
        IrType type = resolveType(f.type, false);
        if (cls.fieldMap.count(f.name)) {
            bool inherited = cls.super && cls.super->fieldMap.count(f.name);
            if (inherited) {
                error(f.line, f.col, "field " + quoted(f.name) + " is already inherited from " +
                                         quoted(cls.superName));
            } else {
                error(f.line, f.col, "field " + quoted(f.name) + " is already declared in class " +
                                         quoted(cls.name));
            }
            continue;
        }
        auto sym = std::make_unique<IrSymbol>();
        sym->name = f.name;
        sym->type = type;
        sym->ownerClass = &cls;
        sym->line = f.line;
        sym->col = f.col;
        if (f.isStatic) {
            sym->kind = IrSymbolKind::StaticField;
            cls.staticFields.push_back(sym.get());
        } else {
            sym->kind = IrSymbolKind::Field;
            sym->offset = cls.instanceSize;
            cls.instanceSize += 8;
            cls.instanceFields.push_back(sym.get());
        }
        cls.fieldMap[f.name] = sym.get();
        cls.ownedFields.push_back(std::move(sym));
    }

    // ---- methods and constructors ----
    if (cls.super) cls.methodMap = cls.super->methodMap;

    for (const auto& md : decl.methods) {
        auto method = std::make_unique<IrMethod>();
        method->name = md.name;
        method->isStatic = md.isStatic;
        method->isCtor = md.isCtor;
        method->owner = &cls;
        method->line = md.line;
        method->col = md.col;
        method->retType = md.isCtor ? irVoidType() : resolveType(md.retType, true);

        if (md.isCtor) {
            if (md.isStatic) {
                error(md.line, md.col, "constructor of class " + quoted(cls.name) +
                                           " cannot be declared static");
            }
            if (cls.ctor) {
                error(md.line, md.col, "class " + quoted(cls.name) +
                                           " already declares a constructor");
            }
        } else if (cls.methodMap.count(md.name)) {
            error(md.line, md.col, "method " + quoted(md.name) +
                                       " is already declared in class " + quoted(cls.name) +
                                       " or inherited; overriding and overloading are not supported");
        }

        std::unordered_map<std::string, bool> paramNames;
        for (const auto& p : md.params) {
            IrType pt = resolveType(p.type, false);
            if (paramNames.count(p.name)) {
                error(p.line, p.col, "duplicate parameter name " + quoted(p.name) +
                                         " in method " + quoted(md.name));
            }
            paramNames[p.name] = true;
            auto sym = std::make_unique<IrSymbol>();
            sym->name = p.name;
            sym->type = pt;
            sym->kind = IrSymbolKind::Param;
            sym->ownerClass = &cls;
            sym->ownerMethod = method.get();
            sym->line = p.line;
            sym->col = p.col;
            method->params.push_back(sym.get());
            method->symbols.push_back(std::move(sym));
        }

        if (md.isCtor) {
            if (!cls.ctor) cls.ctor = method.get();
        } else if (!cls.methodMap.count(md.name)) {
            cls.methodMap[md.name] = method.get();
        }
        cls.methods.push_back(std::move(method));
    }

    // ---- interface conformance ----
    for (IrInterface* iface : cls.interfaces) {
        for (const auto& sig : iface->signatures) {
            IrMethod* m = lookupMethod(&cls, sig.name);
            if (!m) {
                error(cls.line, cls.col, "class " + quoted(cls.name) +
                                            " does not implement method " + quoted(sig.name) +
                                            " declared in interface " + quoted(iface->name));
                continue;
            }
            if (m->isStatic) {
                error(m->line, m->col, "method " + quoted(sig.name) +
                                           " implementing interface " + quoted(iface->name) +
                                           " must be an instance method");
                continue;
            }
            bool matches = sameType(m->retType, sig.retType) &&
                           m->params.size() == sig.paramTypes.size();
            if (matches) {
                for (size_t i = 0; i < m->params.size(); ++i) {
                    if (!sameType(m->params[i]->type, sig.paramTypes[i])) {
                        matches = false;
                        break;
                    }
                }
            }
            if (!matches) {
                error(m->line, m->col, "signature of method " + quoted(sig.name) +
                                           " in class " + quoted(cls.name) +
                                           " does not match its declaration in interface " +
                                           quoted(iface->name));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Symbol tables
// ---------------------------------------------------------------------------

IrSymbol* SemanticAnalyzer::lookupLocal(const std::string& name) const {
    if (!currentMethod) return nullptr;
    for (auto it = currentMethod->scopes.rbegin(); it != currentMethod->scopes.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) return found->second;
    }
    return nullptr;
}

IrSymbol* SemanticAnalyzer::lookupField(IrClass* cls, const std::string& name) const {
    if (!cls) return nullptr;
    auto it = cls->fieldMap.find(name);
    return it == cls->fieldMap.end() ? nullptr : it->second;
}

IrMethod* SemanticAnalyzer::lookupMethod(IrClass* cls, const std::string& name) const {
    if (!cls) return nullptr;
    auto it = cls->methodMap.find(name);
    return it == cls->methodMap.end() ? nullptr : it->second;
}

IrSymbol* SemanticAnalyzer::addLocal(const std::string& name, const IrType& type,
                                     int line, int col, IrSymbolKind kind) {
    auto sym = std::make_unique<IrSymbol>();
    sym->name = name;
    sym->type = type;
    sym->kind = kind;
    sym->ownerClass = currentMethod->cls;
    sym->ownerMethod = currentMethod->method;
    sym->line = line;
    sym->col = col;
    sym->slot = currentMethod->nextSlot++;

    IrSymbol* raw = sym.get();
    currentMethod->method->symbols.push_back(std::move(sym));

    auto& scope = currentMethod->scopes.back();
    if (scope.count(name)) {
        error(line, col, "variable " + quoted(name) + " is already declared in this scope");
    }
    scope[name] = raw;
    return raw;
}

// ---------------------------------------------------------------------------
// Method bodies
// ---------------------------------------------------------------------------

void SemanticAnalyzer::buildMethodBody(IrClass& cls, IrMethod& method, const MethodDecl& decl) {
    MethodContext ctx;
    ctx.cls = &cls;
    ctx.method = &method;
    ctx.scopes.push_back({});

    int slot = 0;
    if (!method.isStatic) {
        auto thisSym = std::make_unique<IrSymbol>();
        thisSym->name = "this";
        thisSym->type = irClassType(cls.name);
        thisSym->kind = IrSymbolKind::Param;
        thisSym->ownerClass = &cls;
        thisSym->ownerMethod = &method;
        thisSym->slot = slot++;
        thisSym->line = decl.line;
        thisSym->col = decl.col;
        method.thisSymbol = thisSym.get();
        method.symbols.push_back(std::move(thisSym));
        ctx.scopes[0]["this"] = method.thisSymbol;
    }
    for (IrSymbol* p : method.params) {
        p->slot = slot++;
        ctx.scopes[0][p->name] = p;
    }
    ctx.nextSlot = slot;

    MethodContext* previous = currentMethod;
    currentMethod = &ctx;

    auto body = std::make_shared<IrBlock>();
    body->line = decl.body ? decl.body->line : decl.line;
    body->col = decl.body ? decl.body->col : decl.col;
    if (decl.body) buildBlockInto(*body, *decl.body, false);
    method.body = body;
    method.frameSlots = ctx.nextSlot;

    currentMethod = previous;
}

void SemanticAnalyzer::buildBlockInto(IrBlock& out, const BlockStmt& block, bool newScope) {
    if (newScope) currentMethod->scopes.push_back({});
    for (const auto& stmt : block.stmts) {
        if (!stmt) continue;
        IrStmtPtr built = buildStmt(stmt);
        if (built) out.stmts.push_back(std::move(built));
    }
    if (newScope) currentMethod->scopes.pop_back();
}

IrStmtPtr SemanticAnalyzer::buildStmt(const StmtPtr& s) {
    if (!s) return nullptr;

    if (auto x = dynamic_cast<BlockStmt*>(s.get())) {
        auto b = std::make_shared<IrBlock>();
        b->line = x->line;
        b->col = x->col;
        buildBlockInto(*b, *x, true);
        return b;
    }

    if (auto x = dynamic_cast<IfStmt*>(s.get())) {
        auto st = std::make_shared<IrIfStmt>();
        st->line = x->line;
        st->col = x->col;
        st->cond = buildExpr(x->cond);
        if (st->cond) {
            ensureValue(st->cond, "an if condition");
            if (!st->cond->type.isError() && st->cond->type.kind != IrTypeKind::Bool) {
                error(x->cond->line, x->cond->col,
                      "condition of 'if' must have type bool, got " +
                          typeToString(st->cond->type));
            }
        }
        st->thenB = buildStmt(x->thenB);
        st->elseB = x->elseB ? buildStmt(x->elseB) : nullptr;
        return st;
    }

    if (auto x = dynamic_cast<WhileStmt*>(s.get())) {
        auto st = std::make_shared<IrWhileStmt>();
        st->line = x->line;
        st->col = x->col;
        st->cond = buildExpr(x->cond);
        if (st->cond) {
            ensureValue(st->cond, "a while condition");
            if (!st->cond->type.isError() && st->cond->type.kind != IrTypeKind::Bool) {
                error(x->cond->line, x->cond->col,
                      "condition of 'while' must have type bool, got " +
                          typeToString(st->cond->type));
            }
        }
        currentMethod->loopDepth++;
        st->body = buildStmt(x->body);
        currentMethod->loopDepth--;
        return st;
    }

    if (auto x = dynamic_cast<ForStmt*>(s.get())) {
        currentMethod->scopes.push_back({});  // the loop index is local to the for
        auto st = std::make_shared<IrForStmt>();
        st->line = x->line;
        st->col = x->col;
        st->init = x->init ? buildStmt(x->init) : nullptr;
        if (x->cond) {
            st->cond = buildExpr(x->cond);
            ensureValue(st->cond, "a for condition");
            if (!st->cond->type.isError() && st->cond->type.kind != IrTypeKind::Bool) {
                error(x->cond->line, x->cond->col,
                      "condition of 'for' must have type bool, got " +
                          typeToString(st->cond->type));
            }
        }
        currentMethod->loopDepth++;
        st->update = x->update ? buildStmt(x->update) : nullptr;
        st->body = buildStmt(x->body);
        currentMethod->loopDepth--;
        currentMethod->scopes.pop_back();
        return st;
    }

    if (auto x = dynamic_cast<ReturnStmt*>(s.get())) {
        auto st = std::make_shared<IrReturnStmt>();
        st->line = x->line;
        st->col = x->col;
        IrMethod* m = currentMethod->method;
        if (m->isCtor || m->retType.kind == IrTypeKind::Void) {
            if (x->value) {
                error(x->line, x->col,
                      std::string("method ") + quoted(m->name) +
                          " has return type void and must not return a value");
                st->value = buildExpr(x->value);  // still check the expression
            }
        } else if (!x->value) {
            error(x->line, x->col, "method " + quoted(m->name) +
                                       " must return a value of type " +
                                       typeToString(m->retType));
        } else {
            st->value = buildExpr(x->value);
            if (st->value) {
                ensureValue(st->value, "a return value");
                if (!st->value->type.isError() && !st->value->type.isVoid() &&
                    !assignable(m->retType, st->value->type)) {
                    error(x->value->line, x->value->col,
                          "returned value has type " + typeToString(st->value->type) +
                              " but method " + quoted(m->name) + " must return " +
                              typeToString(m->retType));
                }
            }
        }
        return st;
    }

    if (dynamic_cast<BreakStmt*>(s.get())) {
        if (currentMethod->loopDepth == 0) {
            error(s->line, s->col, "'break' is only allowed inside a loop");
        }
        auto st = std::make_shared<IrBreakStmt>();
        st->line = s->line;
        st->col = s->col;
        return st;
    }

    if (dynamic_cast<ContinueStmt*>(s.get())) {
        if (currentMethod->loopDepth == 0) {
            error(s->line, s->col, "'continue' is only allowed inside a loop");
        }
        auto st = std::make_shared<IrContinueStmt>();
        st->line = s->line;
        st->col = s->col;
        return st;
    }

    if (auto x = dynamic_cast<ExprStmt*>(s.get())) {
        if (!x->expr) {
            auto st = std::make_shared<IrEmptyStmt>();
            st->line = s->line;
            st->col = s->col;
            return st;
        }
        auto st = std::make_shared<IrExprStmt>();
        st->line = s->line;
        st->col = s->col;
        st->expr = buildExpr(x->expr);
        return st;
    }

    if (auto x = dynamic_cast<VarDeclStmt*>(s.get())) {
        auto st = std::make_shared<IrVarDeclStmt>();
        st->line = x->line;
        st->col = x->col;
        IrType type = resolveType(x->type, false);

        IrExprPtr init;
        if (x->init) {
            init = buildExpr(x->init);
            if (init) {
                ensureValue(init, "an initializer");
                if (!type.isError() && !init->type.isError() && !init->type.isVoid() &&
                    !assignable(type, init->type)) {
                    error(x->init->line, x->init->col,
                          "cannot initialize variable " + quoted(x->name) + " of type " +
                              typeToString(type) + " with a value of type " +
                              typeToString(init->type));
                }
            }
        }
        // The symbol becomes visible only after its initializer, so that
        // "int x = x;" refers to an outer x (or is an undeclared-identifier
        // error) instead of reading an uninitialized slot.
        IrSymbol* sym = addLocal(x->name, type, x->line, x->col, IrSymbolKind::LocalVar);
        st->symbol = sym;
        st->init = init;
        return st;
    }

    auto st = std::make_shared<IrEmptyStmt>();
    st->line = s->line;
    st->col = s->col;
    return st;
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

IrExprPtr SemanticAnalyzer::errorExpr() {
    auto e = std::make_shared<IrErrorExpr>();
    e->type = irErrorType();
    return e;
}

bool SemanticAnalyzer::ensureValue(const IrExprPtr& e, const std::string& where) {
    if (!e) return false;
    if (e->type.isVoid()) {
        error(e->line, e->col, "an expression of type 'void' cannot be used as " + where);
        return false;
    }
    return true;
}

bool SemanticAnalyzer::isClassReference(const ExprPtr& e) const {
    auto id = dynamic_cast<IdentExpr*>(e.get());
    if (!id) return false;
    if (lookupLocal(id->name)) return false;
    return program.classTable.count(id->name) != 0;
}

IrExprPtr SemanticAnalyzer::makeThis(int line, int col) {
    auto e = std::make_shared<IrThis>();
    e->line = line;
    e->col = col;
    e->symbol = currentMethod ? currentMethod->method->thisSymbol : nullptr;
    e->type = currentMethod ? irClassType(currentMethod->cls->name) : irErrorType();
    return e;
}

IrExprPtr SemanticAnalyzer::buildExpr(const ExprPtr& e) {
    if (!e) return errorExpr();

    if (auto x = dynamic_cast<IntLitExpr*>(e.get())) {
        auto lit = std::make_shared<IrIntLit>();
        lit->line = x->line;
        lit->col = x->col;
        lit->raw = x->raw;
        unsigned long long magnitude = 0;
        if (!parseMagnitude(x->raw, magnitude)) {
            error(x->line, x->col, "integer literal '" + x->raw +
                                       "' does not fit into a 64-bit signed integer");
        } else if (magnitude > kInt64MaxMagnitude) {
            error(x->line, x->col, "integer literal '" + x->raw + "' is out of range for type 'int'");
        } else {
            lit->value = static_cast<long long>(magnitude);
        }
        lit->type = irIntType();
        return lit;
    }

    if (auto x = dynamic_cast<StrLitExpr*>(e.get())) {
        auto lit = std::make_shared<IrStrLit>();
        lit->line = x->line;
        lit->col = x->col;
        lit->value = x->value;
        lit->type = irStringType();
        return lit;
    }

    if (auto x = dynamic_cast<CharLitExpr*>(e.get())) {
        auto lit = std::make_shared<IrIntLit>();
        lit->line = x->line;
        lit->col = x->col;
        lit->value = static_cast<unsigned char>(x->value);
        lit->raw = std::to_string(lit->value);
        lit->type = irIntType();
        return lit;
    }

    if (auto x = dynamic_cast<BoolLitExpr*>(e.get())) {
        auto lit = std::make_shared<IrBoolLit>();
        lit->line = x->line;
        lit->col = x->col;
        lit->value = x->value;
        lit->type = irBoolType();
        return lit;
    }

    if (dynamic_cast<NullLitExpr*>(e.get())) {
        auto lit = std::make_shared<IrNullLit>();
        lit->line = e->line;
        lit->col = e->col;
        lit->type = irNullType();
        return lit;
    }

    if (dynamic_cast<ThisExpr*>(e.get())) {
        if (!currentMethod) return errorExpr();
        if (currentMethod->method->isStatic) {
            error(e->line, e->col, "'this' cannot be used in a static method");
            return errorExpr();
        }
        return makeThis(e->line, e->col);
    }

    if (auto x = dynamic_cast<IdentExpr*>(e.get())) {
        if (IrSymbol* local = lookupLocal(x->name)) {
            auto v = std::make_shared<IrVar>();
            v->line = x->line;
            v->col = x->col;
            v->symbol = local;
            v->type = local->type;
            return v;
        }
        IrClass* cls = currentMethod ? currentMethod->cls : nullptr;
        if (IrSymbol* field = lookupField(cls, x->name)) {
            if (field->kind == IrSymbolKind::StaticField) {
                auto v = std::make_shared<IrVar>();
                v->line = x->line;
                v->col = x->col;
                v->symbol = field;
                v->type = field->type;
                return v;
            }
            if (!currentMethod || currentMethod->method->isStatic) {
                error(x->line, x->col, "instance field " + quoted(x->name) +
                                           " cannot be used in a static method");
                return errorExpr();
            }
            auto access = std::make_shared<IrFieldAccess>();
            access->line = x->line;
            access->col = x->col;
            access->object = makeThis(x->line, x->col);
            access->field = field;
            access->type = field->type;
            return access;
        }
        if (program.classTable.count(x->name)) {
            error(x->line, x->col, "class name " + quoted(x->name) + " cannot be used as a value");
        } else if (lookupMethod(cls, x->name)) {
            error(x->line, x->col, "method " + quoted(x->name) +
                                       " cannot be used as a value; call it instead");
        } else if (program.importTable.count(x->name)) {
            error(x->line, x->col, "function " + quoted(x->name) +
                                       " cannot be used as a value; call it instead");
        } else {
            error(x->line, x->col, "use of undeclared identifier " + quoted(x->name));
        }
        return errorExpr();
    }

    if (auto x = dynamic_cast<FieldExpr*>(e.get())) {
        if (isClassReference(x->object)) {
            auto* id = static_cast<IdentExpr*>(x->object.get());
            IrClass* cls = program.classTable[id->name];
            IrSymbol* field = lookupField(cls, x->field);
            if (!field) {
                error(x->line, x->col, "class " + quoted(cls->name) + " has no field " +
                                           quoted(x->field));
                return errorExpr();
            }
            if (field->kind != IrSymbolKind::StaticField) {
                error(x->line, x->col, "instance field " + quoted(x->field) + " of class " +
                                           quoted(cls->name) +
                                           " cannot be accessed through the class name");
                return errorExpr();
            }
            auto v = std::make_shared<IrVar>();
            v->line = x->line;
            v->col = x->col;
            v->symbol = field;
            v->type = field->type;
            return v;
        }
        IrExprPtr object = buildExpr(x->object);
        if (!object) return errorExpr();
        ensureValue(object, "a field access");
        IrClass* cls = classOf(object->type);
        if (!cls) {
            if (!object->type.isError()) {
                error(x->line, x->col, "cannot access field " + quoted(x->field) +
                                           " of a value of type " +
                                           typeToString(object->type));
            }
            return errorExpr();
        }
        return buildFieldRead(object, cls, x->field, x->line, x->col);
    }

    if (auto x = dynamic_cast<CallExpr*>(e.get())) return buildCall(*x);
    if (auto x = dynamic_cast<IndexExpr*>(e.get())) return buildIndex(*x);
    if (auto x = dynamic_cast<AssignExpr*>(e.get())) return buildAssignment(*x);
    if (auto x = dynamic_cast<BinaryExpr*>(e.get())) return buildBinary(*x);
    if (auto x = dynamic_cast<UnaryExpr*>(e.get())) return buildUnary(*x);

    if (auto x = dynamic_cast<NewArrayExpr*>(e.get())) {
        auto node = std::make_shared<IrNewArray>();
        node->line = x->line;
        node->col = x->col;
        node->elemType = resolveType(x->elemType, false);
        node->size = buildExpr(x->size);
        if (node->size) {
            ensureValue(node->size, "an array size");
            if (!node->size->type.isError() && node->size->type.kind != IrTypeKind::Int) {
                error(x->size->line, x->size->col,
                      "array size must have type int, got " +
                          typeToString(node->size->type));
            }
            if (auto lit = dynamic_cast<IrIntLit*>(node->size.get())) {
                if (lit->value <= 0) {
                    error(x->size->line, x->size->col,
                          "array size must be greater than zero");
                }
            }
        }
        node->type = node->elemType.isError() ? irErrorType() : irArrayType(node->elemType);
        return node;
    }

    if (auto x = dynamic_cast<NewObjectExpr*>(e.get())) return buildNewObject(*x);

    return errorExpr();
}

IrExprPtr SemanticAnalyzer::buildFieldRead(const IrExprPtr& object, IrClass* objectClass,
                                           const std::string& field, int line, int col) {
    IrSymbol* sym = lookupField(objectClass, field);
    if (!sym) {
        error(line, col, "class " + quoted(objectClass->name) + " has no field " +
                             quoted(field));
        return errorExpr();
    }
    if (sym->kind == IrSymbolKind::StaticField) {
        error(line, col, "static field " + quoted(field) +
                              " must be accessed through its class name");
        return errorExpr();
    }
    auto access = std::make_shared<IrFieldAccess>();
    access->line = line;
    access->col = col;
    access->object = object;
    access->field = sym;
    access->type = sym->type;
    return access;
}

IrExprPtr SemanticAnalyzer::buildIndex(const IndexExpr& e) {
    auto node = std::make_shared<IrIndex>();
    node->line = e.line;
    node->col = e.col;
    node->array = buildExpr(e.array);
    node->index = buildExpr(e.index);

    if (node->array) ensureValue(node->array, "a subscripted value");
    if (node->index) {
        ensureValue(node->index, "an array index");
        if (!node->index->type.isError() && node->index->type.kind != IrTypeKind::Int) {
            error(e.index->line, e.index->col, "array index must have type int, got " +
                                                    typeToString(node->index->type));
        }
    }
    if (node->array) {
        if (node->array->type.kind == IrTypeKind::Array) {
            node->type = node->array->type.elem ? *node->array->type.elem : irErrorType();
        } else {
            if (!node->array->type.isError()) {
                error(e.array->line, e.array->col,
                      "subscripted value has type " + typeToString(node->array->type) +
                          ", which is not an array");
            }
            node->type = irErrorType();
        }
    } else {
        node->type = irErrorType();
    }
    return node;
}

IrExprPtr SemanticAnalyzer::buildAssignment(const AssignExpr& e) {
    auto target = buildExpr(e.target);
    auto value = buildExpr(e.value);
    if (value) ensureValue(value, "an assignment value");

    bool isLocation = dynamic_cast<IrVar*>(target.get()) ||
                      dynamic_cast<IrFieldAccess*>(target.get()) ||
                      dynamic_cast<IrIndex*>(target.get());
    if (!isLocation && target && !target->type.isError()) {
        error(e.target->line, e.target->col,
              "the left-hand side of an assignment must be a variable, a field "
              "or an array element");
    }
    if (target && value && isLocation && !target->type.isError() && !value->type.isError() &&
        !value->type.isVoid() && !assignable(target->type, value->type)) {
        error(e.line, e.col, "cannot assign a value of type " + typeToString(value->type) +
                                 " to a location of type " + typeToString(target->type));
    }
    auto node = std::make_shared<IrAssign>();
    node->line = e.line;
    node->col = e.col;
    node->target = target;
    node->value = value;
    node->type = target ? target->type : irErrorType();
    return node;
}

IrExprPtr SemanticAnalyzer::buildBinary(const BinaryExpr& e) {
    auto node = std::make_shared<IrBinary>();
    node->line = e.line;
    node->col = e.col;
    node->op = e.op;
    node->lhs = buildExpr(e.lhs);
    node->rhs = buildExpr(e.rhs);
    if (node->lhs) ensureValue(node->lhs, "an operand");
    if (node->rhs) ensureValue(node->rhs, "an operand");

    const IrType L = node->lhs ? node->lhs->type : irErrorType();
    const IrType R = node->rhs ? node->rhs->type : irErrorType();

    auto requireInt = [&](const IrType& t, const Expr* at) {
        if (t.isError()) return;
        if (t.kind != IrTypeKind::Int) {
            error(at ? at->line : e.line, at ? at->col : e.col,
                  "operand of '" + e.op + "' must have type int, got " + typeToString(t));
        }
    };
    auto requireBool = [&](const IrType& t, const Expr* at) {
        if (t.isError()) return;
        if (t.kind != IrTypeKind::Bool) {
            error(at ? at->line : e.line, at ? at->col : e.col,
                  "operand of '" + e.op + "' must have type bool, got " + typeToString(t));
        }
    };

    if (e.op == "+" || e.op == "-" || e.op == "*" || e.op == "/" || e.op == "%") {
        requireInt(L, e.lhs.get());
        requireInt(R, e.rhs.get());
        node->type = irIntType();
    } else if (e.op == "<" || e.op == "<=" || e.op == ">" || e.op == ">=") {
        requireInt(L, e.lhs.get());
        requireInt(R, e.rhs.get());
        node->type = irBoolType();
    } else if (e.op == "&&" || e.op == "||") {
        requireBool(L, e.lhs.get());
        requireBool(R, e.rhs.get());
        node->type = irBoolType();
    } else if (e.op == "==" || e.op == "!=") {
        bool compatible = true;
        if (!L.isError() && !R.isError()) {
            if (L.kind == IrTypeKind::Null && R.isReference()) compatible = true;
            else if (R.kind == IrTypeKind::Null && L.isReference()) compatible = true;
            else if (L.kind == R.kind) {
                if (L.kind == IrTypeKind::Class) {
                    IrClass* lc = classOf(L);
                    IrClass* rc = classOf(R);
                    compatible = (lc && rc) && (isSubclassOf(lc, rc) || isSubclassOf(rc, lc));
                } else if (L.kind == IrTypeKind::Array) {
                    compatible = L.elem && R.elem && sameType(*L.elem, *R.elem);
                }
            } else {
                compatible = false;
            }
        }
        if (!compatible) {
            error(e.line, e.col, "operands of '" + e.op + "' must have compatible types, got " +
                                     typeToString(L) + " and " + typeToString(R));
        }
        node->type = irBoolType();
    } else {
        error(e.line, e.col, "unknown binary operator '" + e.op + "'");
        node->type = irErrorType();
    }
    return node;
}

IrExprPtr SemanticAnalyzer::buildUnary(const UnaryExpr& e) {
    // Unary minus applied directly to an integer literal is folded, which is
    // also what makes -9223372036854775808 representable (the positive
    // magnitude alone does not fit into a signed 64-bit integer).
    if (e.op == "-") {
        if (auto lit = dynamic_cast<IntLitExpr*>(e.operand.get())) {
            unsigned long long magnitude = 0;
            auto folded = std::make_shared<IrIntLit>();
            folded->line = e.line;
            folded->col = e.col;
            folded->raw = "-" + lit->raw;
            folded->type = irIntType();
            if (!parseMagnitude(lit->raw, magnitude)) {
                error(e.line, e.col, "integer literal '" + lit->raw +
                                         "' does not fit into a 64-bit signed integer");
            } else if (magnitude == kInt64MinMagnitude) {
                folded->value = static_cast<long long>(kInt64MinMagnitude);
            } else if (magnitude <= kInt64MaxMagnitude) {
                folded->value = -static_cast<long long>(magnitude);
            } else {
                error(e.line, e.col, "integer literal '-" + lit->raw +
                                         "' is out of range for type 'int'");
            }
            return folded;
        }
    }

    auto node = std::make_shared<IrUnary>();
    node->line = e.line;
    node->col = e.col;
    node->op = e.op;
    node->operand = buildExpr(e.operand);
    if (node->operand) {
        ensureValue(node->operand, "an operand");
        const IrType& t = node->operand->type;
        if (!t.isError()) {
            if (e.op == "-") {
                if (t.kind != IrTypeKind::Int) {
                    error(e.line, e.col, "operand of unary '-' must have type int, got " +
                                             typeToString(t));
                }
                node->type = irIntType();
            } else if (e.op == "!") {
                if (t.kind != IrTypeKind::Bool) {
                    error(e.line, e.col, "operand of '!' must have type bool, got " +
                                             typeToString(t));
                }
                node->type = irBoolType();
            } else {
                error(e.line, e.col, "unknown unary operator '" + e.op + "'");
                node->type = irErrorType();
            }
        } else {
            node->type = e.op == "!" ? irBoolType() : irIntType();
        }
    } else {
        node->type = irErrorType();
    }
    return node;
}

// ---------------------------------------------------------------------------
// Calls
// ---------------------------------------------------------------------------

IrExprPtr SemanticAnalyzer::buildCall(const CallExpr& call) {
    if (auto fe = dynamic_cast<FieldExpr*>(call.callee.get())) {
        if (isClassReference(fe->object)) {
            auto* id = static_cast<IdentExpr*>(fe->object.get());
            IrClass* cls = program.classTable[id->name];
            return buildMethodCall(nullptr, cls, fe->field, call.args, call.line, call.col);
        }
        IrExprPtr receiver = buildExpr(fe->object);
        if (!receiver) return errorExpr();
        ensureValue(receiver, "a method receiver");
        IrClass* cls = classOf(receiver->type);
        if (!cls) {
            if (!receiver->type.isError()) {
                error(call.line, call.col, "cannot call method " + quoted(fe->field) +
                                               " on a value of type " +
                                               typeToString(receiver->type));
            }
            return errorExpr();
        }
        return buildMethodCall(receiver, cls, fe->field, call.args, call.line, call.col);
    }

    if (auto id = dynamic_cast<IdentExpr*>(call.callee.get())) {
        if (lookupLocal(id->name)) {
            error(call.line, call.col, quoted(id->name) +
                                           " is a variable, not a method; it cannot be called");
            return errorExpr();
        }
        if (IrMethod* method = lookupMethod(currentMethod ? currentMethod->cls : nullptr, id->name)) {
            if (method->isStatic) {
                return buildMethodCall(nullptr, currentMethod->cls, id->name, call.args,
                                       call.line, call.col);
            }
            if (currentMethod->method->isStatic) {
                error(call.line, call.col, "instance method " + quoted(id->name) +
                                               " cannot be called from a static method");
                return errorExpr();
            }
            return buildMethodCall(makeThis(call.line, call.col), currentMethod->cls, id->name,
                                   call.args, call.line, call.col);
        }
        auto impIt = program.importTable.find(id->name);
        if (impIt != program.importTable.end()) {
            return buildImportCall(*impIt->second, call.args, call.line, call.col);
        }
        error(call.line, call.col, "call to undeclared method " + quoted(id->name));
        return errorExpr();
    }

    error(call.line, call.col, "this expression is not callable");
    return errorExpr();
}

IrExprPtr SemanticAnalyzer::buildMethodCall(IrExprPtr receiver, IrClass* receiverClass,
                                            const std::string& name,
                                            const std::vector<ExprPtr>& args,
                                            int line, int col) {
    IrMethod* method = lookupMethod(receiverClass, name);
    if (!method) {
        error(line, col, "class " + quoted(receiverClass->name) + " has no method " +
                             quoted(name));
        return errorExpr();
    }
    if (!receiver && !method->isStatic) {
        error(line, col, "instance method " + quoted(name) +
                             " cannot be called without an object");
    } else if (receiver && method->isStatic) {
        error(line, col, "static method " + quoted(name) +
                             " must be called through its class name");
    }

    std::vector<IrExprPtr> builtArgs;
    builtArgs.reserve(args.size());
    for (const auto& a : args) {
        IrExprPtr built = buildExpr(a);
        if (built) ensureValue(built, "a method argument");
        builtArgs.push_back(built);
    }

    std::vector<IrType> paramTypes;
    for (IrSymbol* p : method->params) paramTypes.push_back(p->type);
    checkArgs("call of method " + quoted(name), builtArgs, paramTypes, line, col);

    auto node = std::make_shared<IrCall>();
    node->line = line;
    node->col = col;
    node->method = method;
    node->receiver = receiver;
    node->args = std::move(builtArgs);
    node->type = method->retType;
    return node;
}

IrExprPtr SemanticAnalyzer::buildImportCall(IrImport& import,
                                            const std::vector<ExprPtr>& args,
                                            int line, int col) {
    std::vector<IrExprPtr> builtArgs;
    builtArgs.reserve(args.size());
    for (const auto& a : args) {
        IrExprPtr built = buildExpr(a);
        if (built) ensureValue(built, "an argument of an imported function");
        builtArgs.push_back(built);
    }
    auto node = std::make_shared<IrCall>();
    node->line = line;
    node->col = col;
    node->external = &import;
    node->args = std::move(builtArgs);
    node->type = irIntType();  // C functions are treated as returning int
    return node;
}

IrExprPtr SemanticAnalyzer::buildNewObject(const NewObjectExpr& e) {
    auto it = program.classTable.find(e.className);
    if (it == program.classTable.end()) {
        if (program.interfaceTable.count(e.className)) {
            error(e.line, e.col, "cannot instantiate interface " + quoted(e.className));
        } else {
            error(e.line, e.col, "unknown class " + quoted(e.className));
        }
        return errorExpr();
    }
    IrClass* cls = it->second;

    std::vector<IrExprPtr> builtArgs;
    builtArgs.reserve(e.args.size());
    for (const auto& a : e.args) {
        IrExprPtr built = buildExpr(a);
        if (built) ensureValue(built, "a constructor argument");
        builtArgs.push_back(built);
    }

    IrMethod* ctor = cls->ctor;
    if (ctor) {
        std::vector<IrType> paramTypes;
        for (IrSymbol* p : ctor->params) paramTypes.push_back(p->type);
        checkArgs("constructor of " + quoted(cls->name), builtArgs, paramTypes, e.line, e.col);
    } else if (!builtArgs.empty()) {
        error(e.line, e.col, "class " + quoted(cls->name) +
                                 " has no constructor, so 'new " + cls->name +
                                 "()' takes no arguments");
    }

    auto node = std::make_shared<IrNewObject>();
    node->line = e.line;
    node->col = e.col;
    node->cls = cls;
    node->ctor = ctor;
    node->args = std::move(builtArgs);
    node->type = irClassType(cls->name);
    return node;
}

void SemanticAnalyzer::checkArgs(const std::string& what,
                                 const std::vector<IrExprPtr>& args,
                                 const std::vector<IrType>& params,
                                 int line, int col) {
    if (args.size() != params.size()) {
        error(line, col, what + ": expected " + std::to_string(params.size()) +
                             " argument(s), got " + std::to_string(args.size()));
        return;
    }
    for (size_t i = 0; i < args.size(); ++i) {
        if (!args[i]) continue;
        if (args[i]->type.isVoid()) continue;  // already reported by ensureValue
        if (!assignable(params[i], args[i]->type)) {
            error(args[i]->line, args[i]->col,
                  what + ": argument " + std::to_string(i + 1) + " has type " +
                      typeToString(args[i]->type) + ", expected " +
                      typeToString(params[i]));
        }
    }
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

void SemanticAnalyzer::checkMainMethod() {
    struct Candidate { IrClass* cls; IrMethod* method; };
    std::vector<Candidate> candidates;
    for (auto& clsPtr : program.classes) {
        IrClass& cls = *clsPtr;
        if (cls.name == "Object") continue;
        for (auto& mPtr : cls.methods) {
            IrMethod& m = *mPtr;
            if (m.name == "main" && m.isStatic && m.params.empty() &&
                m.retType.kind == IrTypeKind::Void) {
                candidates.push_back({&cls, &m});
            }
        }
    }
    if (candidates.empty()) {
        error(1, 1, "program does not declare the entry point 'static void main()'");
        return;
    }
    if (candidates.size() > 1) {
        for (size_t i = 1; i < candidates.size(); ++i) {
            error(candidates[i].method->line, candidates[i].method->col,
                  "multiple entry points: 'main' is already defined in class " +
                      quoted(candidates[0].cls->name));
        }
    }
    program.mainClass = candidates[0].cls;
    program.mainMethod = candidates[0].method;
}
