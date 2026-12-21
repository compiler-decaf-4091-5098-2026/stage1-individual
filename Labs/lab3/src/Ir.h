#pragma once

#include "Semantic.h"

#include <iosfwd>

// Лаб. 3. Скалярные локальные переменные и временные значения живут в регистрах IR.
struct Value {
    enum class Kind { Constant, Register };

    Kind kind = Kind::Constant;
    std::int64_t number = 0;

    static Value constant(std::int64_t number) { return {Kind::Constant, number}; }
    static Value reg(int index) { return {Kind::Register, index}; }
    bool isRegister() const { return kind == Kind::Register; }
    int index() const { return static_cast<int>(number); }

    bool operator==(const Value& other) const {
        return kind == other.kind && number == other.number;
    }
    bool operator!=(const Value& other) const { return !(*this == other); }
};

struct Instruction {
    enum class Op { Copy, Unary, Binary, Address, String, Load, Store, Call };

    Op op;
    int result;                      // -1, если значение отсутствует или отброшено.
    std::vector<Value> operands;
    Type type;
    std::string operation;           // Знак у арифметики, сравнения или приведения.
    int reference;                   // ID объявления или строки для Address, Call, String.
};

struct Terminator {
    enum class Kind { None, Jump, Branch, Return, MissingReturn };

    Kind kind = Kind::None;
    int first = -1;                  // Цель перехода. Для Branch это ветка true.
    int second = -1;                 // Ветка false.
    std::optional<Value> value;      // Условие Branch или значение Return.
};

struct BasicBlock {
    std::vector<Instruction> instructions;
    Terminator end;
};

struct Function {
    int symbol;
    std::vector<BasicBlock> blocks;   // Вход имеет индекс 0.
    int registerCount = 0;
    std::vector<int> parameters;     // Номера регистров IR в порядке параметров.
    std::vector<int> localArrays;    // ID объявлений массивов для размещения в стеке.
};

struct Module {
    std::vector<Symbol> symbols;
    std::vector<std::string> strings;
    std::vector<Function> functions;
};

Module lower(const Program& program, std::vector<Symbol> symbols);
std::vector<int> successors(const BasicBlock& block);
void printIr(std::ostream& out, const Module& module);
