#include "Ir.h"

#include <ostream>

namespace {

using Op = Instruction::Op;
using End = Terminator::Kind;

void printValue(std::ostream& out, Value value) {
    if (value.isRegister()) out << '%';
    out << value.number;
}

void printInstruction(std::ostream& out, const Module& module, const Instruction& instruction) {
    out << "    ";
    if (instruction.result >= 0) out << '%' << instruction.result << " = ";
    switch (instruction.op) {
        case Op::Copy: out << "copy"; break;
        case Op::Unary:
        case Op::Binary: out << instruction.operation; break;
        case Op::Address:
            out << "address " << module.symbols[instruction.reference].name.lexeme
                << '#' << instruction.reference;
            break;
        case Op::String: out << "string #" << instruction.reference; break;
        case Op::Load: out << "load"; break;
        case Op::Store: out << "store"; break;
        case Op::Call: out << "call " << module.symbols[instruction.reference].name.lexeme; break;
    }
    for (const auto value : instruction.operands) {
        out << ' ';
        printValue(out, value);
    }
    out << '\n';
}

void printEnd(std::ostream& out, const Terminator& end) {
    out << "    ";
    switch (end.kind) {
        case End::Jump: out << "jump B" << end.first; break;
        case End::Branch:
            out << "branch ";
            printValue(out, *end.value);
            out << " B" << end.first << " B" << end.second;
            break;
        case End::Return:
            out << "return";
            if (end.value) {
                out << ' ';
                printValue(out, *end.value);
            }
            break;
        case End::MissingReturn: out << "missing return"; break;
        case End::None: out << "<no terminator>"; break;
    }
    out << '\n';
}

} // namespace

std::vector<int> successors(const BasicBlock& block) {
    const auto& end = block.end;
    if (end.kind == End::Jump) return {end.first};
    if (end.kind == End::Branch) return {end.first, end.second};
    return {};
}

void printIr(std::ostream& out, const Module& module) {
    for (const auto& function : module.functions) {
        out << "IR " << module.symbols[function.symbol].name.lexeme << '(';
        for (std::size_t i = 0; i < function.parameters.size(); ++i) {
            if (i) out << ", ";
            out << '%' << function.parameters[i];
        }
        out << ")\n";
        for (std::size_t i = 0; i < function.blocks.size(); ++i) {
            out << "  B" << i << ":\n";
            for (const auto& instruction : function.blocks[i].instructions) {
                printInstruction(out, module, instruction);
            }
            printEnd(out, function.blocks[i].end);
        }
    }
}
