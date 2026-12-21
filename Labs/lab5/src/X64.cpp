#include "X64.h"

#include <algorithm>
#include <array>
#include <limits>
#include <ostream>
#include <string_view>
#include <unordered_map>

namespace {

using Op = Instruction::Op;
using End = Terminator::Kind;
using SymbolKind = Symbol::Kind;

constexpr std::array argumentRegisters{"%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9"};
constexpr std::array savedRegisters{"%r12", "%r13", "%r14", "%r15", "%rbx"};

int width(Type type) {
    return type == Type::Long ? 8 : 4;
}

std::string globalLabel(int id) {
    return ".Ldecaf_global_" + std::to_string(id);
}

std::string stringLabel(int id) {
    return ".Ldecaf_string_" + std::to_string(id);
}

std::string methodLabel(int id, const Symbol& symbol) {
    if (symbol.kind == SymbolKind::Import || symbol.name.lexeme == "main") return symbol.name.lexeme;
    return ".Ldecaf_method_" + std::to_string(id);
}

std::string blockLabel(int method, int block) {
    return ".Ldecaf_block_" + std::to_string(method) + '_' + std::to_string(block);
}

std::string errorLabel(int id) {
    return ".Ldecaf_missing_return_" + std::to_string(id);
}

std::string missingReturnMessage(const Symbol& method) {
    return "Decaf runtime error at line " + std::to_string(method.name.line) + ": method '" +
           method.name.lexeme + "' ended without a return value\n";
}

bool hasMissingReturn(const Function& function) {
    return std::any_of(function.blocks.begin(), function.blocks.end(), [](const BasicBlock& block) {
        return block.end.kind == End::MissingReturn;
    });
}

// Лаб. 5. Самые частые виртуальные регистры принадлежат методу целиком.
// Один физический регистр хранит одно значение IR между инструкциями и вызовами.
std::vector<const char*> chooseRegisters(const Function& function, bool enabled) {
    std::vector<const char*> locations(function.registerCount, nullptr);
    if (!enabled) return locations;

    std::vector<int> weight(function.registerCount, 0);
    for (const auto& block : function.blocks) {
        for (const auto& instruction : block.instructions) {
            if (instruction.result >= 0) ++weight[instruction.result];
            for (const auto value : instruction.operands) {
                if (value.isRegister()) ++weight[value.index()];
            }
        }
        if (block.end.value && block.end.value->isRegister()) {
            ++weight[block.end.value->index()];
        }
    }
    for (const char* physical : savedRegisters) {
        auto best = std::max_element(weight.begin(), weight.end());
        if (best == weight.end() || *best < 2) break;
        locations[best - weight.begin()] = physical;
        *best = 0;
    }
    return locations;
}

class Emitter {
public:
    Emitter(std::ostream& out, const Module& module, bool allocateRegisters)
        : out(out), module(module), allocateRegisters(allocateRegisters) {}
    void run();

private:
    std::ostream& out;
    const Module& module;
    bool allocateRegisters;
    int method = -1;
    std::vector<const char*> registers;
    std::vector<std::int64_t> slots;
    std::vector<std::pair<const char*, std::int64_t>> saved;
    std::unordered_map<int, std::int64_t> arrays;

    void emitData();
    void emitBytes(std::string_view bytes, bool terminate);
    void emitFunction(const Function& function);
    void emitInstruction(const Instruction& instruction);
    void emitBinary(const Instruction& instruction);
    void emitAddress(const Instruction& instruction);
    void emitCall(const Instruction& instruction);
    void emitEnd(const Terminator& end);
    std::int64_t planFrame(const Function& function);
    void read(Value value, std::string_view destination);
    void save(int result, std::string_view source);
    void adjustStack(std::int64_t bytes, bool subtract);
};

void Emitter::run() {
    emitData();
    out << "\t.text\n";
    for (const auto& function : module.functions) emitFunction(function);
    out << "\t.section .note.GNU-stack,\"\",@progbits\n";
}

void Emitter::emitData() {
    out << "\t.bss\n";
    for (std::size_t id = 0; id < module.symbols.size(); ++id) {
        const auto& symbol = module.symbols[id];
        if (symbol.kind != SymbolKind::Global) continue;
        const int alignment = width(symbol.type);
        const auto bytes = static_cast<std::int64_t>(alignment) * std::max(1, symbol.length);
        out << "\t.balign " << alignment << '\n'
            << globalLabel(static_cast<int>(id)) << ":\n\t.zero " << bytes << '\n';
    }

    out << "\t.section .rodata\n";
    for (std::size_t i = 0; i < module.strings.size(); ++i) {
        out << stringLabel(static_cast<int>(i)) << ":\n";
        emitBytes(module.strings[i], true);
    }
    for (const auto& function : module.functions) {
        if (hasMissingReturn(function)) {
            out << errorLabel(function.symbol) << ":\n";
            emitBytes(missingReturnMessage(module.symbols[function.symbol]), false);
        }
    }
}

void Emitter::emitBytes(std::string_view bytes, bool terminate) {
    const std::size_t count = bytes.size() + terminate;
    for (std::size_t i = 0; i < count; ++i) {
        out << (i % 16 == 0 ? "\t.byte " : ", ");
        out << (i < bytes.size() ? static_cast<unsigned int>(static_cast<unsigned char>(bytes[i])) : 0);
        if (i % 16 == 15 || i + 1 == count) out << '\n';
    }
}

void Emitter::emitFunction(const Function& function) {
    method = function.symbol;
    const auto& symbol = module.symbols[method];
    const std::string label = methodLabel(method, symbol);
    const auto frame = planFrame(function);

    if (label == "main") out << "\t.globl main\n";
    out << "\t.type " << label << ", @function\n" << label << ":\n"
        << "\tpushq %rbp\n\tmovq %rsp, %rbp\n";
    adjustStack(frame, true);
    for (const auto& entry : saved) {
        out << "\tmovq " << entry.first << ", " << entry.second << "(%rbp)\n";
    }

    for (std::size_t i = 0; i < function.parameters.size(); ++i) {
        if (i < argumentRegisters.size()) {
            save(function.parameters[i], argumentRegisters[i]);
        } else {
            const auto offset = 16 + 8 * (i - argumentRegisters.size());
            out << "\tmovq " << offset << "(%rbp), %rax\n";
            save(function.parameters[i], "%rax");
        }
    }

    for (std::size_t i = 0; i < function.blocks.size(); ++i) {
        out << blockLabel(method, static_cast<int>(i)) << ":\n";
        for (const auto& instruction : function.blocks[i].instructions) emitInstruction(instruction);
        emitEnd(function.blocks[i].end);
    }
    out << "\t.size " << label << ", .-" << label << '\n';
}

void Emitter::emitInstruction(const Instruction& instruction) {
    switch (instruction.op) {
        case Op::Copy:
            read(instruction.operands[0], "%rax");
            break;
        case Op::Unary:
            read(instruction.operands[0], "%rax");
            if (instruction.operation == "-") out << "\tnegq %rax\n";
            if (instruction.operation == "!") out << "\txorq $1, %rax\n";
            if (instruction.type == Type::Int) out << "\tmovslq %eax, %rax\n";
            break;
        case Op::Binary:
            emitBinary(instruction);
            break;
        case Op::Address:
            emitAddress(instruction);
            break;
        case Op::String:
            out << "\tleaq " << stringLabel(instruction.reference) << "(%rip), %rax\n";
            break;
        case Op::Load:
            read(instruction.operands[0], "%rax");
            out << (instruction.type == Type::Long ? "\tmovq (%rax), %rax\n" : "\tmovslq (%rax), %rax\n");
            break;
        case Op::Store:
            read(instruction.operands[0], "%rax");
            read(instruction.operands[1], "%rcx");
            out << (instruction.type == Type::Long ? "\tmovq %rcx, (%rax)\n" : "\tmovl %ecx, (%rax)\n");
            return;
        case Op::Call:
            emitCall(instruction);
            break;
    }
    if (instruction.result >= 0) save(instruction.result, "%rax");
}

void Emitter::emitBinary(const Instruction& instruction) {
    const auto& op = instruction.operation;
    read(instruction.operands[0], "%rax");
    read(instruction.operands[1], "%rcx");

    if (op == "+") {
        out << "\taddq %rcx, %rax\n";
    } else if (op == "-") {
        out << "\tsubq %rcx, %rax\n";
    } else if (op == "*") {
        out << "\timulq %rcx, %rax\n";
    } else if (op == "/" || op == "%") {
        out << "\tcqto\n\tidivq %rcx\n";
        if (op == "%") out << "\tmovq %rdx, %rax\n";
    } else {
        const char* condition = op == "==" ? "e" : op == "!=" ? "ne" :
            op == "<" ? "l" : op == ">" ? "g" : op == "<=" ? "le" : "ge";
        out << "\tcmpq %rcx, %rax\n\tset" << condition << " %al\n\tmovzbq %al, %rax\n";
    }
    // В IR int всегда хранится со знаком, даже если выделено 8 байт.
    if (instruction.type == Type::Int) out << "\tmovslq %eax, %rax\n";
}

void Emitter::emitAddress(const Instruction& instruction) {
    const auto& symbol = module.symbols[instruction.reference];
    if (symbol.kind == SymbolKind::Global) {
        out << "\tleaq " << globalLabel(instruction.reference) << "(%rip), %rax\n";
    } else {
        const auto offset = arrays.at(instruction.reference);
        if (offset >= std::numeric_limits<std::int32_t>::min()) {
            out << "\tleaq " << offset << "(%rbp), %rax\n";
        } else {
            out << "\tmovabsq $" << offset << ", %rax\n\taddq %rbp, %rax\n";
        }
    }
    if (!instruction.operands.empty()) {
        read(instruction.operands[0], "%rcx");
        out << "\tleaq (%rax,%rcx," << width(symbol.type) << "), %rax\n";
    }
}

void Emitter::emitCall(const Instruction& instruction) {
    const auto& arguments = instruction.operands;
    const std::size_t inRegisters = std::min(arguments.size(), argumentRegisters.size());
    const std::size_t onStack = arguments.size() - inRegisters;
    const std::size_t padding = onStack % 2;
    // Заполнитель идёт до аргументов. В момент call %rsp кратен 16.
    if (padding) adjustStack(8, true);
    for (std::size_t i = arguments.size(); i > inRegisters; --i) {
        read(arguments[i - 1], "%rax");
        out << "\tpushq %rax\n";
    }
    for (std::size_t i = 0; i < inRegisters; ++i) {
        read(arguments[i], argumentRegisters[i]);
    }

    const auto& called = module.symbols[instruction.reference];
    if (called.kind == SymbolKind::Import) out << "\txorl %eax, %eax\n"; // Нет аргументов в XMM.
    out << "\tcall " << methodLabel(instruction.reference, called);
    if (called.kind == SymbolKind::Import) out << "@PLT";
    out << '\n';
    adjustStack(static_cast<std::int64_t>(8 * (onStack + padding)), false);
    if (instruction.type == Type::Int) out << "\tmovslq %eax, %rax\n";
}

void Emitter::emitEnd(const Terminator& end) {
    switch (end.kind) {
        case End::Jump:
            out << "\tjmp " << blockLabel(method, end.first) << '\n';
            break;
        case End::Branch:
            read(*end.value, "%rax");
            out << "\ttestq %rax, %rax\n\tjne " << blockLabel(method, end.first)
                << "\n\tjmp " << blockLabel(method, end.second) << '\n';
            break;
        case End::Return:
            if (end.value) {
                read(*end.value, "%rax");
            } else {
                out << "\txorl %eax, %eax\n";
            }
            for (const auto& entry : saved) {
                out << "\tmovq " << entry.second << "(%rbp), " << entry.first << '\n';
            }
            out << "\tleave\n\tret\n";
            break;
        case End::MissingReturn:
            out << "\tmovl $2, %edi\n\tleaq " << errorLabel(method) << "(%rip), %rsi\n"
                << "\tmovl $" << missingReturnMessage(module.symbols[method]).size() << ", %edx\n"
                << "\tcall write@PLT\n\tmovl $-1, %edi\n\tcall exit@PLT\n\tud2\n";
            break;
        case End::None:
            out << "\tud2\n";
            break;
    }
}

std::int64_t Emitter::planFrame(const Function& function) {
    registers = chooseRegisters(function, allocateRegisters);
    slots.assign(function.registerCount, 0);
    saved.clear();
    arrays.clear();

    std::int64_t bytes = 0;
    for (int i = 0; i < function.registerCount; ++i) {
        bytes += 8;
        if (registers[i]) {
            saved.emplace_back(registers[i], -bytes);
        } else {
            slots[i] = -bytes;
        }
    }
    for (const int id : function.localArrays) {
        const auto& array = module.symbols[id];
        // Все массивы начинаются по 8-байтовой границе.
        const auto size = static_cast<std::int64_t>(array.length) * width(array.type);
        bytes += (size + 7) / 8 * 8;
        arrays.emplace(id, -bytes);
    }
    return (bytes + 15) / 16 * 16;
}

void Emitter::read(Value value, std::string_view destination) {
    if (!value.isRegister()) {
        out << "\tmovabsq $" << value.number << ", " << destination << '\n';
    } else if (const char* physical = registers[value.index()]) {
        if (physical != destination) out << "\tmovq " << physical << ", " << destination << '\n';
    } else {
        out << "\tmovq " << slots[value.index()] << "(%rbp), " << destination << '\n';
    }
}

void Emitter::save(int result, std::string_view source) {
    if (const char* physical = registers[result]) {
        if (physical != source) out << "\tmovq " << source << ", " << physical << '\n';
    } else {
        out << "\tmovq " << source << ", " << slots[result] << "(%rbp)\n";
    }
}

void Emitter::adjustStack(std::int64_t bytes, bool subtract) {
    if (bytes == 0) return;
    const auto instruction = subtract ? "\tsubq " : "\taddq ";
    if (bytes <= std::numeric_limits<std::int32_t>::max()) {
        out << instruction << '$' << bytes << ", %rsp\n";
    } else {
        out << "\tmovabsq $" << bytes << ", %r11\n" << instruction << "%r11, %rsp\n";
    }
}

} // namespace

void emitX64(std::ostream& out, const Module& module, bool allocateRegisters) {
    Emitter(out, module, allocateRegisters).run();
}
