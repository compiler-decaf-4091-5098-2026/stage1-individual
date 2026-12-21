// codegen.h -- x86-64 (System V AMD64) code generator for the Decaf compiler.
//
// The generator walks the typed IR and emits AT&T assembly directly.  It uses a
// simple stack machine: every expression leaves its value in %rax, temporary
// values are pushed on the machine stack.  No register allocation is attempted
// (stage 3 does not require it), but the generated code is correct: every call
// site is 16-byte aligned, variadic calls set %al, arrays carry their length and
// are bounds checked, and non-void methods trap when control falls off the end.
#pragma once

#include "ir.h"

#include <ostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

class CodeGenerator {
public:
    explicit CodeGenerator(const IrProgram& program);

    // Emits a complete assembly translation unit (AT&T syntax, GNU as).
    void generate(std::ostream& out);

private:
    const IrProgram& program;
    std::ostringstream text;
    std::vector<std::pair<std::string, std::string>> stringPool;  // label -> value
    int labelCounter = 0;
    int stackDepth = 0;  // bytes pushed below the frame base, for call alignment
    std::string currentRetLabel;
    std::vector<std::pair<std::string, std::string>> loopLabels;  // break, continue

    void emit(const char* fmt, ...);
    void emitLabel(const std::string& label);
    std::string newLabel(const std::string& prefix);
    void pushRax();
    void popTo(const char* reg);
    void callAligned(const std::string& target);

    std::string mangle(const IrClass* cls, const std::string& methodName) const;
    static std::string mangleStaticField(const IrSymbol* field);
    std::string internString(const std::string& value);
    static int slotOffset(const IrSymbol* sym);
    static int alignUp(int value, int alignment);

    void genMethod(const IrMethod& method);
    void genStmt(const IrStmtPtr& stmt);
    void genExpr(const IrExprPtr& expr);
    void genBinary(const IrBinary& binary);
    void genAssign(const IrAssign& assign);
    void genCall(const IrCall& call);
    void genNewObject(const IrNewObject& object);
    void genNewArray(const IrNewArray& array);
    void genBoundsCheck();

    // Shared call sequence: evaluates the receiver (or takes it from %rax) and
    // the arguments left to right, stores them in a reserved stack area, loads
    // the first six integer arguments into registers, moves the rest in place
    // and calls `target`.
    void callCommon(const std::string& target, bool receiverInRax,
                    const IrExprPtr& receiver, const std::vector<IrExprPtr>& args);

    void emitProgramPrologue();
    void emitRuntimeHelpers();
    void emitStaticStorage(std::ostream& out);
    void emitStrings(std::ostream& out);
};
