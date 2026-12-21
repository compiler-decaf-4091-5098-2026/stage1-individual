#include "ir.h"

#include <cstdint>
#include <limits>
#include <sstream>

// ---------------------------------------------------------------------------
// Type helpers
// ---------------------------------------------------------------------------

IrType irIntType()    { return IrType(IrTypeKind::Int); }
IrType irBoolType()   { return IrType(IrTypeKind::Bool); }
IrType irStringType() { return IrType(IrTypeKind::String); }
IrType irVoidType()   { return IrType(IrTypeKind::Void); }
IrType irNullType()   { return IrType(IrTypeKind::Null); }
IrType irErrorType()  { return IrType(IrTypeKind::Error); }

IrType irClassType(const std::string& name) {
    IrType t(IrTypeKind::Class);
    t.name = name;
    return t;
}

IrType irArrayType(const IrType& elem) {
    IrType t(IrTypeKind::Array);
    t.elem = std::make_shared<IrType>(elem);
    return t;
}

bool sameType(const IrType& a, const IrType& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
        case IrTypeKind::Class: return a.name == b.name;
        case IrTypeKind::Array:
            if (!a.elem || !b.elem) return a.elem == b.elem;
            return sameType(*a.elem, *b.elem);
        default: return true;
    }
}

std::string typeToString(const IrType& t) {
    switch (t.kind) {
        case IrTypeKind::Error:  return "<error>";
        case IrTypeKind::Void:   return "void";
        case IrTypeKind::Int:    return "int";
        case IrTypeKind::Bool:   return "bool";
        case IrTypeKind::String: return "string";
        case IrTypeKind::Null:   return "null";
        case IrTypeKind::Class:  return t.name;
        case IrTypeKind::Array:
            return (t.elem ? typeToString(*t.elem) : std::string("<error>")) + "[]";
    }
    return "<error>";
}

// ---------------------------------------------------------------------------
// Integer literals
// ---------------------------------------------------------------------------

int64_t parseIntegerLiteral(const std::string& raw, bool& ok) {
    uint64_t value = 0;
    size_t i = 0;
    unsigned base = 10;
    if (raw.size() > 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) {
        base = 16;
        i = 2;
    }
    if (i >= raw.size()) { ok = false; return 0; }
    uint64_t limit = std::numeric_limits<uint64_t>::max();
    for (; i < raw.size(); ++i) {
        char c = raw[i];
        unsigned digit;
        if (c >= '0' && c <= '9') digit = static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<unsigned>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<unsigned>(c - 'A' + 10);
        else { ok = false; return 0; }
        if (digit >= base) { ok = false; return 0; }
        if (value > (limit - digit) / base) { ok = false; return 0; }
        value = value * base + digit;
    }
    if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
        ok = false;
        return 0;
    }
    ok = true;
    return static_cast<int64_t>(value);
}

// ---------------------------------------------------------------------------
// IR dump
// ---------------------------------------------------------------------------

static void ind(std::ostream& o, int n) { for (int i = 0; i < n; ++i) o << "  "; }

static std::string exprName(const IrExprPtr& e) {
    if (!e) return "<null>";
    if (dynamic_cast<IrIntLit*>(e.get()))   return "IntLit";
    if (dynamic_cast<IrBoolLit*>(e.get()))  return "BoolLit";
    if (dynamic_cast<IrStrLit*>(e.get()))   return "StrLit";
    if (dynamic_cast<IrNullLit*>(e.get()))  return "NullLit";
    if (dynamic_cast<IrThis*>(e.get()))     return "This";
    if (dynamic_cast<IrVar*>(e.get()))      return "Var";
    if (dynamic_cast<IrFieldAccess*>(e.get())) return "FieldAccess";
    if (dynamic_cast<IrIndex*>(e.get()))    return "Index";
    if (dynamic_cast<IrCall*>(e.get()))     return "Call";
    if (dynamic_cast<IrNewObject*>(e.get())) return "NewObject";
    if (dynamic_cast<IrNewArray*>(e.get())) return "NewArray";
    if (dynamic_cast<IrAssign*>(e.get()))   return "Assign";
    if (dynamic_cast<IrBinary*>(e.get()))   return "Binary";
    if (dynamic_cast<IrUnary*>(e.get()))    return "Unary";
    if (dynamic_cast<IrErrorExpr*>(e.get())) return "Error";
    return "?";
}

void dumpIrExpr(const IrExprPtr& e, std::ostream& o, int d) {
    if (!e) { ind(o, d); o << "<null>\n"; return; }
    ind(o, d);
    o << exprName(e) << " [type=" << typeToString(e->type) << "]";
    if (auto intLit = dynamic_cast<IrIntLit*>(e.get())) {
        o << " " << intLit->raw << " => " << intLit->value;
    } else if (auto boolLit = dynamic_cast<IrBoolLit*>(e.get())) {
        o << " " << (boolLit->value ? "true" : "false");
    } else if (auto strLit = dynamic_cast<IrStrLit*>(e.get())) {
        o << " \"" << strLit->value << "\"";
    } else if (auto varExpr = dynamic_cast<IrVar*>(e.get())) {
        o << " " << (varExpr->symbol ? varExpr->symbol->name : "?") << " (kind "
          << (varExpr->symbol ? static_cast<int>(varExpr->symbol->kind) : -1) << ")";
    } else if (auto fieldExpr = dynamic_cast<IrFieldAccess*>(e.get())) {
        o << " ." << (fieldExpr->field ? fieldExpr->field->name : "?")
          << " offset " << (fieldExpr->field ? fieldExpr->field->offset : -1);
    } else if (auto callExpr = dynamic_cast<IrCall*>(e.get())) {
        if (callExpr->external) {
            o << " external " << callExpr->external->name;
        } else {
            o << " " << (callExpr->method
                             ? callExpr->method->owner->name + "." + callExpr->method->name
                             : "?");
        }
        o << " argc=" << callExpr->args.size();
        if (callExpr->method) o << (callExpr->receiver ? " (instance)" : " (static)");
    } else if (auto newObjExpr = dynamic_cast<IrNewObject*>(e.get())) {
        o << " " << (newObjExpr->cls ? newObjExpr->cls->name : "?")
          << (newObjExpr->ctor ? " (constructor)" : " (default)");
    } else if (dynamic_cast<IrAssign*>(e.get())) {
        o << " =";
    } else if (auto binaryExpr = dynamic_cast<IrBinary*>(e.get())) {
        o << " op '" << binaryExpr->op << "'";
    } else if (auto unaryExpr = dynamic_cast<IrUnary*>(e.get())) {
        o << " op '" << unaryExpr->op << "'";
    }
    o << "\n";

    if (auto fieldChild = dynamic_cast<IrFieldAccess*>(e.get())) {
        dumpIrExpr(fieldChild->object, o, d + 1);
    } else if (auto indexChild = dynamic_cast<IrIndex*>(e.get())) {
        dumpIrExpr(indexChild->array, o, d + 1);
        dumpIrExpr(indexChild->index, o, d + 1);
    } else if (auto callChild = dynamic_cast<IrCall*>(e.get())) {
        if (callChild->receiver) dumpIrExpr(callChild->receiver, o, d + 1);
        for (auto& arg : callChild->args) dumpIrExpr(arg, o, d + 1);
    } else if (auto newObjChild = dynamic_cast<IrNewObject*>(e.get())) {
        for (auto& arg : newObjChild->args) dumpIrExpr(arg, o, d + 1);
    } else if (auto newArrChild = dynamic_cast<IrNewArray*>(e.get())) {
        dumpIrExpr(newArrChild->size, o, d + 1);
    } else if (auto assignChild = dynamic_cast<IrAssign*>(e.get())) {
        dumpIrExpr(assignChild->target, o, d + 1);
        dumpIrExpr(assignChild->value, o, d + 1);
    } else if (auto binaryChild = dynamic_cast<IrBinary*>(e.get())) {
        dumpIrExpr(binaryChild->lhs, o, d + 1);
        dumpIrExpr(binaryChild->rhs, o, d + 1);
    } else if (auto unaryChild = dynamic_cast<IrUnary*>(e.get())) {
        dumpIrExpr(unaryChild->operand, o, d + 1);
    }
}

void dumpIrStmt(const IrStmtPtr& s, std::ostream& o, int d) {
    if (!s) { ind(o, d); o << "<null>\n"; return; }
    ind(o, d);
    if (auto block = dynamic_cast<IrBlock*>(s.get())) {
        o << "Block\n";
        for (auto& st : block->stmts) dumpIrStmt(st, o, d + 1);
    } else if (auto decl = dynamic_cast<IrVarDeclStmt*>(s.get())) {
        o << "VarDecl " << (decl->symbol ? decl->symbol->name : "?") << " : "
          << (decl->symbol ? typeToString(decl->symbol->type) : "?")
          << " slot=" << (decl->symbol ? decl->symbol->slot : -1) << "\n";
        if (decl->init) dumpIrExpr(decl->init, o, d + 1);
    } else if (auto exprStmt = dynamic_cast<IrExprStmt*>(s.get())) {
        o << "ExprStmt\n";
        dumpIrExpr(exprStmt->expr, o, d + 1);
    } else if (auto ifStmt = dynamic_cast<IrIfStmt*>(s.get())) {
        o << "If\n";
        ind(o, d + 1); o << "cond:\n"; dumpIrExpr(ifStmt->cond, o, d + 2);
        ind(o, d + 1); o << "then:\n"; dumpIrStmt(ifStmt->thenB, o, d + 2);
        if (ifStmt->elseB) { ind(o, d + 1); o << "else:\n"; dumpIrStmt(ifStmt->elseB, o, d + 2); }
    } else if (auto whileStmt = dynamic_cast<IrWhileStmt*>(s.get())) {
        o << "While\n";
        dumpIrExpr(whileStmt->cond, o, d + 1);
        dumpIrStmt(whileStmt->body, o, d + 1);
    } else if (auto forStmt = dynamic_cast<IrForStmt*>(s.get())) {
        o << "For\n";
        ind(o, d + 1); o << "init:\n"; dumpIrStmt(forStmt->init, o, d + 2);
        ind(o, d + 1); o << "cond:\n";
        if (forStmt->cond) dumpIrExpr(forStmt->cond, o, d + 2);
        else { ind(o, d + 2); o << "<empty>\n"; }
        ind(o, d + 1); o << "update:\n"; dumpIrStmt(forStmt->update, o, d + 2);
        ind(o, d + 1); o << "body:\n"; dumpIrStmt(forStmt->body, o, d + 2);
    } else if (auto returnStmt = dynamic_cast<IrReturnStmt*>(s.get())) {
        o << "Return\n";
        if (returnStmt->value) dumpIrExpr(returnStmt->value, o, d + 1);
    } else if (dynamic_cast<IrBreakStmt*>(s.get())) {
        o << "Break\n";
    } else if (dynamic_cast<IrContinueStmt*>(s.get())) {
        o << "Continue\n";
    } else if (dynamic_cast<IrEmptyStmt*>(s.get())) {
        o << "Empty\n";
    } else {
        o << "?\n";
    }
}

void dumpIr(const IrProgram& program, std::ostream& out) {
    out << "=== IR ===\n";
    for (auto& im : program.imports) out << "Import " << im.name << "\n";
    for (auto& iface : program.interfaces) {
        out << "Interface " << iface->name << "\n";
        for (auto& sig : iface->signatures) {
            out << "  " << typeToString(sig.retType) << " " << sig.name << "(";
            for (size_t i = 0; i < sig.paramTypes.size(); ++i) {
                if (i) out << ", ";
                out << typeToString(sig.paramTypes[i]);
            }
            out << ")\n";
        }
    }
    for (auto& clsPtr : program.classes) {
        const IrClass& c = *clsPtr;
        if (c.name == "Object") continue;  // synthetic root: noise in the dump
        out << "Class " << c.name;
        if (c.super && c.super->name != "Object") out << " extends " << c.super->name;
        if (!c.interfaces.empty()) {
            out << " implements ";
            for (size_t i = 0; i < c.interfaces.size(); ++i) {
                if (i) out << ", ";
                out << c.interfaces[i]->name;
            }
        }
        out << " (instance size " << c.instanceSize << ")\n";
        for (auto& f : c.ownedFields) {
            out << "  " << (f->kind == IrSymbolKind::StaticField ? "static " : "field ")
                << typeToString(f->type) << " " << f->name;
            if (f->kind == IrSymbolKind::Field) out << " offset=" << f->offset;
            out << "\n";
        }
        for (auto& mPtr : c.methods) {
            IrMethod& m = *mPtr;
            out << "  " << (m.isCtor ? "ctor " : "method ")
                << typeToString(m.retType) << " " << m.name << "(";
            bool first = true;
            if (m.thisSymbol) { out << "this : " << typeToString(m.thisSymbol->type); first = false; }
            for (auto* p : m.params) {
                if (!first) out << ", ";
                first = false;
                out << p->name << " : " << typeToString(p->type);
            }
            out << ")" << (m.isStatic ? " [static]" : "")
                << " frameSlots=" << m.frameSlots << "\n";
            if (m.body) dumpIrStmt(m.body, out, 2);
        }
    }
    if (program.mainMethod) {
        out << "Entry point: " << program.mainClass->name << ".main()\n";
    }
}
