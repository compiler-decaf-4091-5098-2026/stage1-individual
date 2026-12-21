#include "Ir.h"

#include <unordered_map>
#include <utility>

namespace {

using ExprKind = Expression::Kind;
using StmtKind = Statement::Kind;
using Op = Instruction::Op;
using End = Terminator::Kind;

class Lowerer {
public:
    explicit Lowerer(Module& module) : module(module) {}
    void lowerMethod(const Method& method);

private:
    Module& module;
    Function* function = nullptr;
    int current = 0;
    std::unordered_map<int, int> localRegisters;

    struct Loop {
        int exit;
        int next;
    };
    std::vector<Loop> loops;

    void lowerBlock(const Block& block);
    void lowerStatement(const Statement& statement);
    void lowerIf(const Statement& statement);
    void lowerLoop(const Statement& statement);
    void lowerAssignment(const Statement& statement);
    Value lowerExpression(const Expression& expression);
    Value lowerLogical(const Expression& expression);
    Value address(const Expression& expression);
    Value emitValue(Op op, Type type, std::vector<Value> operands = {},
                    std::string operation = {}, int reference = -1);
    void copy(int destination, Value value, Type type);
    int newBlock();
    int newRegister();
    void jump(int destination);
    void branch(Value condition, int yes, int no);
    BasicBlock& block();
};

void Lowerer::lowerMethod(const Method& method) {
    module.functions.push_back({method.symbol, {}, 0, {}, {}});
    function = &module.functions.back();
    localRegisters.clear();
    current = newBlock();
    for (const auto& parameter : method.parameters) {
        const int reg = newRegister();
        localRegisters.emplace(parameter.symbol, reg);
        function->parameters.push_back(reg);
    }
    lowerBlock(*method.body);
    if (block().end.kind == End::None) {
        block().end.kind = method.result == Type::Void ? End::Return : End::MissingReturn;
    }
}

void Lowerer::lowerBlock(const Block& source) {
    for (const auto& variable : source.variables) {
        if (variable.size) {
            function->localArrays.push_back(variable.symbol);
        } else {
            localRegisters.emplace(variable.symbol, newRegister());
        }
    }
    for (const auto& statement : source.statements) {
        if (block().end.kind != End::None) break;
        lowerStatement(*statement);
    }
}

void Lowerer::lowerStatement(const Statement& statement) {
    switch (statement.kind) {
        case StmtKind::Assign:
            lowerAssignment(statement);
            break;
        case StmtKind::Call:
            lowerExpression(*statement.value);
            break;
        case StmtKind::If:
            lowerIf(statement);
            break;
        case StmtKind::While:
        case StmtKind::For:
            lowerLoop(statement);
            break;
        case StmtKind::Return: {
            std::optional<Value> value;
            if (statement.value) value = lowerExpression(*statement.value);
            block().end = {End::Return, -1, -1, value};
            break;
        }
        case StmtKind::Break:
            jump(loops.back().exit);
            break;
        case StmtKind::Continue:
            jump(loops.back().next);
            break;
    }
}

void Lowerer::lowerIf(const Statement& statement) {
    const auto condition = lowerExpression(*statement.value);
    const int yes = newBlock();
    const int no = newBlock();
    const int done = statement.alternative ? newBlock() : no;
    branch(condition, yes, no);
    current = yes;
    lowerBlock(*statement.body);
    if (block().end.kind == End::None) jump(done);
    if (statement.alternative) {
        current = no;
        lowerBlock(*statement.alternative);
        if (block().end.kind == End::None) jump(done);
    }
    current = done;
}

void Lowerer::lowerLoop(const Statement& statement) {
    if (statement.initial) lowerAssignment(*statement.initial);
    const int test = newBlock();
    const int body = newBlock();
    const int exit = newBlock();
    // В for continue выполняет обновление, в while сразу проверяет условие.
    const int next = statement.update ? newBlock() : test;
    jump(test);
    current = test;
    const auto condition = lowerExpression(*statement.value);
    branch(condition, body, exit);

    loops.push_back({exit, next});
    current = body;
    lowerBlock(*statement.body);
    if (block().end.kind == End::None) jump(next);
    loops.pop_back();

    if (statement.update) {
        current = next;
        lowerAssignment(*statement.update);
        jump(test);
    }
    current = exit;
}

void Lowerer::lowerAssignment(const Statement& statement) {
    const auto& target = *statement.target;
    const auto& op = statement.token.lexeme;
    const auto local = localRegisters.find(target.symbol);
    const bool isLocal = local != localRegisters.end();
    // Индекс и адрес вычисляются один раз, до правой части.
    const auto place = isLocal ? Value::reg(local->second) : address(target);

    Value value;
    if (op == "=") {
        value = lowerExpression(*statement.value);
    } else {
        const auto old = isLocal ? place : emitValue(Op::Load, target.type, {place});
        const auto right = statement.value ? lowerExpression(*statement.value) : Value::constant(1);
        const Type arithmetic = statement.value && statement.value->type == Type::Long
            ? Type::Long : target.type;
        value = emitValue(Op::Binary, arithmetic, {old, right}, op.substr(0, 1));
        if (arithmetic != target.type) {
            value = emitValue(Op::Unary, target.type, {value}, "int");
        }
    }
    if (isLocal) {
        copy(place.index(), value, target.type);
    } else {
        block().instructions.push_back({Op::Store, -1, {place, value}, target.type, {}, -1});
    }
}

Value Lowerer::lowerExpression(const Expression& expression) {
    switch (expression.kind) {
        case ExprKind::Literal:
            if (expression.type == Type::String) {
                const int id = static_cast<int>(module.strings.size());
                module.strings.push_back(expression.stringValue);
                return emitValue(Op::String, Type::Long, {}, {}, id);
            }
            return Value::constant(expression.value);
        case ExprKind::Length:
            return Value::constant(expression.value);
        case ExprKind::Location: {
            const auto local = localRegisters.find(expression.symbol);
            if (local != localRegisters.end()) return Value::reg(local->second);
            const auto place = address(expression);
            return expression.array ? place : emitValue(Op::Load, expression.type, {place});
        }
        case ExprKind::Call: {
            std::vector<Value> arguments;
            for (const auto& argument : expression.operands) {
                arguments.push_back(lowerExpression(*argument));
            }
            return emitValue(Op::Call, expression.type, std::move(arguments), {}, expression.symbol);
        }
        case ExprKind::Cast:
        case ExprKind::Unary:
            return emitValue(Op::Unary, expression.type,
                             {lowerExpression(*expression.operands[0])}, expression.token.lexeme);
        case ExprKind::Binary: {
            const auto& op = expression.token.lexeme;
            if (op == "&&" || op == "||") return lowerLogical(expression);
            const auto left = lowerExpression(*expression.operands[0]);
            const auto right = lowerExpression(*expression.operands[1]);
            return emitValue(Op::Binary, expression.type, {left, right}, op);
        }
    }
    return {};
}

Value Lowerer::lowerLogical(const Expression& expression) {
    const bool conjunction = expression.token.lexeme == "&&";
    const auto left = lowerExpression(*expression.operands[0]);
    const int right = newBlock();
    const int shortcut = newBlock();
    const int done = newBlock();
    const int result = newRegister();
    // Правая часть может вызывать методы и выполняется только на нужной ветке.
    branch(left, conjunction ? right : shortcut, conjunction ? shortcut : right);
    current = shortcut;
    copy(result, Value::constant(!conjunction), Type::Bool);
    jump(done);
    current = right;
    const auto value = lowerExpression(*expression.operands[1]);
    copy(result, value, Type::Bool);
    jump(done);
    current = done;
    return Value::reg(result);
}

Value Lowerer::address(const Expression& expression) {
    std::vector<Value> index;
    if (!expression.operands.empty()) {
        index.push_back(lowerExpression(*expression.operands.front()));
    }
    return emitValue(Op::Address, Type::Long, std::move(index), {}, expression.symbol);
}

Value Lowerer::emitValue(Op op, Type type, std::vector<Value> operands,
                         std::string operation, int reference) {
    const int result = type == Type::Void ? -1 : newRegister();
    block().instructions.push_back({op, result, std::move(operands),
                                    type, std::move(operation), reference});
    return Value::reg(result);
}

void Lowerer::copy(int destination, Value value, Type type) {
    block().instructions.push_back({Op::Copy, destination, {value}, type, {}, -1});
}

int Lowerer::newBlock() {
    function->blocks.emplace_back();
    return static_cast<int>(function->blocks.size()) - 1;
}

int Lowerer::newRegister() {
    return function->registerCount++;
}

void Lowerer::jump(int destination) {
    block().end = {End::Jump, destination, -1, std::nullopt};
}

void Lowerer::branch(Value condition, int yes, int no) {
    block().end = {End::Branch, yes, no, condition};
}

BasicBlock& Lowerer::block() {
    return function->blocks[current];
}

} // namespace

Module lower(const Program& program, std::vector<Symbol> symbols) {
    Module module{std::move(symbols), {}, {}};
    Lowerer lowerer(module);
    for (const auto& method : program.methods) lowerer.lowerMethod(method);
    return module;
}
