#include "Optimizer.h"
#include "DataFlow.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace {

using Op = Instruction::Op;
using End = Terminator::Kind;

template <typename Map, typename Predicate>
void removeFacts(Map& facts, Predicate remove) {
    for (auto item = facts.begin(); item != facts.end();) {
        if (remove(*item)) {
            item = facts.erase(item);
        } else {
            ++item;
        }
    }
}

template <typename Map>
void intersect(Map& facts, const Map& other) {
    removeFacts(facts, [&](const auto& entry) {
        const auto found = other.find(entry.first);
        return found == other.end() || found->second != entry.second;
    });
}

template <typename Facts, typename Update>
FlowResult<Facts> findGuaranteedFacts(const Function& function, const FlowGraph& graph, Update update) {
    return solveFlow<Facts>(graph, Direction::Forward, intersect<Facts>, [&](int id, Facts facts) {
        for (const auto& instruction : function.blocks[id].instructions) update(facts, instruction);
        return facts;
    });
}

template <typename Facts, typename Update, typename RewriteInstruction, typename RewriteValue>
bool rewriteBlocks(Function& function, Update update, RewriteInstruction rewriteInstruction,
                   RewriteValue rewriteValue) {
    const FlowGraph graph(function);
    const auto flow = findGuaranteedFacts<Facts>(function, graph, update);
    bool changed = false;
    for (std::size_t id = 0; id < function.blocks.size(); ++id) {
        if (!graph.reachable[id]) continue;
        auto facts = flow.in[id];
        auto& block = function.blocks[id];
        for (auto& instruction : block.instructions) {
            changed |= rewriteInstruction(facts, instruction);
            update(facts, instruction);
        }
        if (block.end.value) changed |= rewriteValue(facts, *block.end.value);
    }
    return changed;
}

using Copies = std::map<int, int>;

void noteCopy(Copies& copies, const Instruction& instruction) {
    const int destination = instruction.result;
    if (destination < 0) return;
    if (instruction.op == Op::Copy && instruction.operands[0] == Value::reg(destination)) return;
    // Новая запись меняет как саму копию, так и значение, откуда она была взята.
    removeFacts(copies, [destination](const auto& copy) {
        return copy.first == destination || copy.second == destination;
    });
    if (instruction.op == Op::Copy && instruction.operands[0].isRegister()) {
        copies[destination] = instruction.operands[0].index();
    }
}

bool replaceCopy(const Copies& copies, Value& value) {
    if (!value.isRegister()) return false;
    const auto found = copies.find(value.index());
    if (found == copies.end()) return false;
    value = Value::reg(found->second);
    return true;
}

bool propagateCopies(Function& function) {
    return rewriteBlocks<Copies>(function, noteCopy,
        [](const Copies& copies, Instruction& instruction) {
            bool changed = false;
            for (auto& value : instruction.operands) changed |= replaceCopy(copies, value);
            return changed;
        }, replaceCopy);
}

struct ExpressionKey {
    Op op;
    Type type;
    std::string operation;
    Value left;
    Value right;

    bool operator<(const ExpressionKey& other) const {
        return fields() < other.fields();
    }

    bool operator==(const ExpressionKey& other) const {
        return fields() == other.fields();
    }

    auto fields() const -> std::tuple<Op, Type, const std::string&, Value::Kind, std::int64_t,
                                      Value::Kind, std::int64_t> {
        return {op, type, operation, left.kind, left.number, right.kind, right.number};
    }
};

using Expressions = std::map<ExpressionKey, int>;

std::optional<ExpressionKey> expressionKey(const Instruction& instruction) {
    if (instruction.op != Op::Unary && instruction.op != Op::Binary) return std::nullopt;
    return ExpressionKey{instruction.op, instruction.type, instruction.operation,
                         instruction.operands[0],
                         instruction.op == Op::Binary ? instruction.operands[1] : Value::constant(0)};
}

void noteExpression(Expressions& expressions, const Instruction& instruction) {
    const int destination = instruction.result;
    if (destination < 0) return;
    const auto written = Value::reg(destination);
    removeFacts(expressions, [&](const auto& entry) {
        return entry.second == destination || entry.first.left == written || entry.first.right == written;
    });
    if (const auto key = expressionKey(instruction);
        key && key->left != written && key->right != written) {
        expressions[*key] = destination;
    }
}

bool removeCommonExpressions(Function& function) {
    const FlowGraph graph(function);
    const auto flow = findGuaranteedFacts<Expressions>(function, graph, noteExpression);
    bool changed = false;
    for (std::size_t id = 0; id < function.blocks.size(); ++id) {
        if (!graph.reachable[id]) continue;
        auto facts = flow.in[id];
        for (auto& instruction : function.blocks[id].instructions) {
            const auto key = expressionKey(instruction);
            const auto found = key ? facts.find(*key) : facts.end();
            const int holder = found == facts.end() ? -1 : found->second;
            // После замены результат всё равно равен исходному выражению.
            noteExpression(facts, instruction);
            if (holder >= 0) {
                instruction = {Op::Copy, instruction.result, {Value::reg(holder)}, instruction.type, {}, -1};
                changed = true;
            }
        }
    }
    return changed;
}

using Live = std::set<int>;

void addUse(Live& live, Value value) {
    if (value.isRegister()) live.insert(value.index());
}

void updateLiveness(Live& live, const Instruction& instruction) {
    if (instruction.result >= 0) live.erase(instruction.result);
    for (const auto value : instruction.operands) addUse(live, value);
}

bool canDiscard(const Instruction& instruction) {
    if (instruction.op == Op::Call || instruction.op == Op::Store || instruction.op == Op::Load) {
        return false;
    }
    return instruction.operation != "/" && instruction.operation != "%";
}

bool isDead(const Instruction& instruction, const Live& live) {
    return instruction.result >= 0 && live.count(instruction.result) == 0 &&
           canDiscard(instruction);
}

bool removeDeadCode(Function& function) {
    const FlowGraph graph(function);
    const auto flow = solveFlow<Live>(graph, Direction::Backward,
        [](Live& current, const Live& other) { current.insert(other.begin(), other.end()); },
        [&](int id, Live live) {
            const auto& block = function.blocks[id];
            if (block.end.value) addUse(live, *block.end.value);
            for (auto instruction = block.instructions.rbegin(); instruction != block.instructions.rend();
                 ++instruction) {
                // Мёртвый результат не делает свои операнды живыми даже в цикле.
                if (!isDead(*instruction, live)) updateLiveness(live, *instruction);
            }
            return live;
        });

    bool changed = false;
    for (std::size_t id = 0; id < function.blocks.size(); ++id) {
        if (!graph.reachable[id]) continue;
        auto& block = function.blocks[id];
        auto live = flow.out[id];
        if (block.end.value) addUse(live, *block.end.value);
        std::vector<Instruction> kept;
        for (auto instruction = block.instructions.rbegin(); instruction != block.instructions.rend();
             ++instruction) {
            if (isDead(*instruction, live)) {
                changed = true;
                continue;
            }
            if (instruction->op == Op::Call && instruction->result >= 0 &&
                live.count(instruction->result) == 0) {
                instruction->result = -1;
                changed = true;
            }
            updateLiveness(live, *instruction);
            kept.push_back(std::move(*instruction));
        }
        std::reverse(kept.begin(), kept.end());
        block.instructions = std::move(kept);
    }
    return changed;
}

// Лаб. 5. Константы вычисляются с той же разрядностью, что и в генераторе.
using Constants = std::map<int, std::int64_t>;

std::int64_t signedValue(std::uint64_t bits, Type type) {
    if (type == Type::Int) bits &= 0xffffffffu;
    const std::uint64_t high = type == Type::Int ? 0x80000000u : std::uint64_t{1} << 63;
    if (bits < high) return static_cast<std::int64_t>(bits);
    return static_cast<std::int64_t>(bits - high) - static_cast<std::int64_t>(high - 1) - 1;
}

bool replaceConstant(const Constants& constants, Value& value) {
    if (!value.isRegister()) return false;
    const auto found = constants.find(value.index());
    if (found == constants.end()) return false;
    value = Value::constant(found->second);
    return true;
}

std::optional<std::int64_t> evaluate(const Constants& constants, const Instruction& instruction) {
    if (instruction.op != Op::Copy && instruction.op != Op::Binary && instruction.op != Op::Unary) {
        return std::nullopt;
    }
    auto left = instruction.operands[0];
    replaceConstant(constants, left);
    if (left.isRegister()) return std::nullopt;

    const auto x = left.number;
    const auto ux = static_cast<std::uint64_t>(x);
    const auto& op = instruction.operation;
    const auto type = instruction.type;
    if (instruction.op == Op::Copy) return x;
    if (instruction.op == Op::Unary) {
        if (op == "-") return signedValue(0 - ux, type);
        if (op == "!") return !x;
        return signedValue(ux, type);
    }

    auto right = instruction.operands[1];
    replaceConstant(constants, right);
    if (right.isRegister()) return std::nullopt;
    const auto y = right.number;
    const auto uy = static_cast<std::uint64_t>(y);

    if (op == "+") return signedValue(ux + uy, type);
    if (op == "-") return signedValue(ux - uy, type);
    if (op == "*") return signedValue(ux * uy, type);
    if (op == "==") return x == y;
    if (op == "!=") return x != y;
    if (op == "<") return x < y;
    if (op == ">") return x > y;
    if (op == "<=") return x <= y;
    if (op == ">=") return x >= y;
    if (y == 0 || (x == std::numeric_limits<std::int64_t>::min() && y == -1)) {
        return std::nullopt;   // Компилятор не должен сам выполнять аварийное деление.
    }
    const auto result = op == "/" ? x / y : x % y;
    return signedValue(static_cast<std::uint64_t>(result), type);
}

void noteConstant(Constants& constants, const Instruction& instruction) {
    if (instruction.result < 0) return;
    const auto value = evaluate(constants, instruction);
    if (value) {
        constants[instruction.result] = *value;
    } else {
        constants.erase(instruction.result);
    }
}

bool propagateConstants(Function& function) {
    return rewriteBlocks<Constants>(function, noteConstant,
        [](const Constants& constants, Instruction& item) {
            bool changed = false;
            for (auto& value : item.operands) changed |= replaceConstant(constants, value);
            if (item.op == Op::Unary || item.op == Op::Binary) {
                if (const auto folded = evaluate(constants, item)) {
                    item = {Op::Copy, item.result, {Value::constant(*folded)}, item.type, {}, -1};
                    changed = true;
                }
            }
            return changed;
        }, replaceConstant);
}

bool simplifyBranches(Function& function) {
    bool changed = false;
    for (auto& block : function.blocks) {
        auto& end = block.end;
        if (end.kind == End::Branch && !end.value->isRegister()) {
            end = {End::Jump, end.value->number ? end.first : end.second, -1, std::nullopt};
            changed = true;
        }
    }

    const FlowGraph graph(function);
    std::vector<int> newId(function.blocks.size(), -1);
    int count = 0;
    for (std::size_t i = 0; i < graph.reachable.size(); ++i) {
        if (graph.reachable[i]) newId[i] = count++;
    }
    if (static_cast<std::size_t>(count) == function.blocks.size()) return changed;

    std::vector<BasicBlock> kept;
    kept.reserve(count);
    for (std::size_t i = 0; i < function.blocks.size(); ++i) {
        if (!graph.reachable[i]) continue;
        auto& block = function.blocks[i];
        if (block.end.first >= 0) block.end.first = newId[block.end.first];
        if (block.end.second >= 0) block.end.second = newId[block.end.second];
        kept.push_back(std::move(block));
    }
    function.blocks = std::move(kept);
    return true;
}

void setOptimization(Optimizations& options, std::string_view name, bool enabled) {
    if (name == "all") options = {enabled, enabled, enabled, enabled, enabled, enabled};
    else if (name == "copy") options.copy = enabled;
    else if (name == "cse") options.cse = enabled;
    else if (name == "dce") options.dce = enabled;
    else if (name == "const") options.constants = enabled;
    else if (name == "branch") options.branches = enabled;
    else if (name == "reg") options.registers = enabled;
    else throw std::runtime_error("Unknown optimization: " + std::string(name));
}

} // namespace

void selectOptimizations(Optimizations& options, std::string_view list) {
    for (;;) {
        const auto comma = list.find(',');
        auto name = list.substr(0, comma);
        const bool enabled = name.empty() || name.front() != '-';
        if (!enabled) name.remove_prefix(1);
        setOptimization(options, name, enabled);
        if (comma == std::string_view::npos) break;
        list.remove_prefix(comma + 1);
    }
}

void optimize(Module& module, const Optimizations& options) {
    if (!options.copy && !options.cse && !options.dce && !options.constants && !options.branches) return;
    for (auto& function : module.functions) {
        // Проходы открывают возможности друг для друга. Ограничение касается только
        // числа преобразований, а каждый анализ внутри них сходится до конца.
        for (int iteration = 0; iteration < 10; ++iteration) {
            bool changed = false;
            if (options.copy) changed |= propagateCopies(function);
            if (options.constants) changed |= propagateConstants(function);
            if (options.cse) changed |= removeCommonExpressions(function);
            if (options.branches) changed |= simplifyBranches(function);
            if (options.dce) changed |= removeDeadCode(function);
            if (!changed) break;
        }
    }
}
