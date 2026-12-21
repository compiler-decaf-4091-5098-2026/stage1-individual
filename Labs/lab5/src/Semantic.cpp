#include "Semantic.h"

#include <charconv>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace {

using ExprKind = Expression::Kind;
using StmtKind = Statement::Kind;
using SymbolKind = Symbol::Kind;

Type integerType(const Token& token) {
    return token.type == TokenType::LongLiteral ? Type::Long : Type::Int;
}

bool readInteger(std::string_view text, Type type, bool negative, std::int64_t& value) {
    if (type == Type::Long) text.remove_suffix(1);
    const int base = text.substr(0, 2) == "0x" ? 16 : 10;
    if (base == 16) text.remove_prefix(2);

    std::uint64_t magnitude = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), magnitude, base);
    const auto maximum = static_cast<std::uint64_t>(type == Type::Int
        ? std::numeric_limits<std::int32_t>::max() : std::numeric_limits<std::int64_t>::max());
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        magnitude > maximum + negative) {
        return false;
    }
    // Для минимального long модуль на единицу больше максимального long.
    if (negative && magnitude == maximum + 1) {
        value = -static_cast<std::int64_t>(maximum) - 1;
    } else {
        value = static_cast<std::int64_t>(magnitude);
        if (negative) value = -value;
    }
    return true;
}

std::string decodeQuoted(std::string_view text) {
    std::string value;
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        char current = text[i];
        if (current == '\\') {
            current = text[++i];
            switch (current) {
                case 'n': current = '\n'; break;
                case 't': current = '\t'; break;
                case 'r': current = '\r'; break;
                case 'f': current = '\f'; break;
                default: break; // Кавычки и обратная косая черта.
            }
        }
        value += current;
    }
    return value;
}

class Analyzer {
public:
    SemanticResult run(Program& program);

private:
    SemanticResult result;
    std::vector<std::unordered_map<std::string, int>> scopes;
    Type returnType = Type::Void;
    int loopDepth = 0;

    void checkMethod(Method& method);
    void checkBlock(Block& block, bool nested = true);
    void checkStatement(Statement& statement);
    void checkLoop(Statement& statement);
    void checkAssignment(Statement& statement);
    void checkCondition(Expression& expression);
    void checkExpression(Expression& expression);
    void checkLiteral(Expression& expression);
    void checkLocation(Expression& expression);
    void checkCall(Expression& expression);
    void checkUnary(Expression& expression);
    void checkBinary(Expression& expression);
    void declareVariable(Variable& variable, SymbolKind kind);
    int declare(Symbol symbol);
    int lookup(const Token& name);
    void error(const Token& token, std::string message);
};

SemanticResult Analyzer::run(Program& program) {
    scopes.emplace_back();
    for (const auto& name : program.imports) {
        declare({SymbolKind::Import, name, Type::Int, 0, {}});
    }
    for (auto& variable : program.globals) {
        declareVariable(variable, SymbolKind::Global);
    }

    bool hasMain = false;
    for (auto& method : program.methods) {
        if (method.name.lexeme == "main") {
            hasMain = true;
            if (method.result != Type::Void || !method.parameters.empty()) {
                error(method.name, "'main' must be declared as void main()");
            }
        }
        checkMethod(method);
    }
    if (!hasMain) {
        error({TokenType::Identifier, "main", 1, 1}, "Missing method 'void main()'");
    }
    return std::move(result);
}

void Analyzer::checkMethod(Method& method) {
    Symbol symbol{SymbolKind::Method, method.name, method.result, 0, {}};
    for (const auto& parameter : method.parameters) {
        symbol.parameters.push_back(parameter.type);
    }
    // Заголовок уже виден своему телу, поэтому рекурсия допустима.
    method.symbol = declare(std::move(symbol));
    scopes.emplace_back();
    for (auto& parameter : method.parameters) {
        declareVariable(parameter, SymbolKind::Parameter);
    }
    returnType = method.result;
    // Объявления верхнего блока не могут повторять имена параметров.
    checkBlock(*method.body, false);
    scopes.pop_back();
}

void Analyzer::checkBlock(Block& block, bool nested) {
    if (nested) scopes.emplace_back();
    for (auto& variable : block.variables) {
        declareVariable(variable, SymbolKind::Local);
    }
    for (auto& statement : block.statements) {
        checkStatement(*statement);
    }
    if (nested) scopes.pop_back();
}

void Analyzer::checkStatement(Statement& statement) {
    switch (statement.kind) {
        case StmtKind::Assign:
            checkAssignment(statement);
            break;
        case StmtKind::Call:
            checkCall(*statement.value); // Возвращаемое значение можно проигнорировать.
            break;
        case StmtKind::If:
            checkCondition(*statement.value);
            checkBlock(*statement.body);
            if (statement.alternative) checkBlock(*statement.alternative);
            break;
        case StmtKind::For:
        case StmtKind::While:
            checkLoop(statement);
            break;
        case StmtKind::Return:
            if (statement.value) {
                checkExpression(*statement.value);
                if (statement.value->type != Type::Error &&
                    (returnType == Type::Void || statement.value->array ||
                     statement.value->type != returnType)) {
                    error(statement.token, std::string("Return value must match method type ") +
                                           typeName(returnType));
                }
            } else if (returnType != Type::Void) {
                error(statement.token, "This method must return a value");
            }
            break;
        case StmtKind::Break:
        case StmtKind::Continue:
            if (loopDepth == 0) {
                error(statement.token, "'" + statement.token.lexeme + "' requires a loop");
            }
            break;
    }
}

void Analyzer::checkLoop(Statement& statement) {
    if (statement.initial) {
        checkAssignment(*statement.initial);
        const auto& index = *statement.initial->target;
        if (index.type == Type::Bool && !index.array) {
            error(index.token, "The for index must be int or long");
        }
    }
    checkCondition(*statement.value);
    if (statement.update) checkAssignment(*statement.update);
    ++loopDepth;
    checkBlock(*statement.body);
    --loopDepth;
}

void Analyzer::checkAssignment(Statement& statement) {
    auto& target = *statement.target;
    checkLocation(target);
    if (statement.value) checkExpression(*statement.value);
    const auto* value = statement.value.get();

    if (target.type == Type::Error || (value && value->type == Type::Error)) return;
    if (target.array || (value && value->array)) {
        error(statement.token, "An assignment requires scalar operands");
    } else if (statement.token.lexeme == "=") {
        if (target.type != value->type) error(statement.token, "Assignment types must match");
    } else if (!isNumber(target.type) || (value && !isNumber(value->type))) {
        error(statement.token, "This assignment operator requires int or long");
    }
}

void Analyzer::checkCondition(Expression& expression) {
    checkExpression(expression);
    if (expression.type != Type::Error && (expression.type != Type::Bool || expression.array)) {
        error(expression.token, "Condition must have type bool");
    }
}

void Analyzer::checkExpression(Expression& expression) {
    switch (expression.kind) {
        case ExprKind::Literal:
            checkLiteral(expression);
            break;
        case ExprKind::Location:
            checkLocation(expression);
            break;
        case ExprKind::Call:
            checkCall(expression);
            if (expression.type == Type::Void) {
                error(expression.token, "Void method '" + expression.token.lexeme +
                                        "' cannot be used in an expression");
                expression.type = Type::Error;
            }
            break;
        case ExprKind::Length: {
            expression.symbol = lookup(expression.token);
            if (expression.symbol < 0) break;
            const auto& symbol = result.symbols[expression.symbol];
            if (symbol.type == Type::Error) break;
            if (symbol.length == 0) {
                error(expression.token, "'len' requires an array");
            } else {
                expression.type = Type::Int;
                expression.value = symbol.length;
            }
            break;
        }
        case ExprKind::Cast:
        case ExprKind::Unary:
            checkUnary(expression);
            break;
        case ExprKind::Binary:
            checkBinary(expression);
            break;
    }
}

void Analyzer::checkLiteral(Expression& expression) {
    const auto& token = expression.token;
    switch (token.type) {
        case TokenType::BooleanLiteral:
            expression.type = Type::Bool;
            expression.value = token.lexeme == "true";
            break;
        case TokenType::CharLiteral:
            expression.type = Type::Int;
            expression.value = static_cast<unsigned char>(decodeQuoted(token.lexeme).front());
            break;
        case TokenType::StringLiteral:
            expression.type = Type::String;
            expression.stringValue = decodeQuoted(token.lexeme);
            break;
        default: {
            const Type type = integerType(token);
            if (readInteger(token.lexeme, type, false, expression.value)) {
                expression.type = type;
            } else {
                error(token, std::string("Literal is outside the range of ") + typeName(type));
            }
            break;
        }
    }
}

void Analyzer::checkLocation(Expression& expression) {
    expression.symbol = lookup(expression.token);
    Expression* index = expression.operands.empty() ? nullptr : expression.operands.front().get();
    if (index) checkExpression(*index);
    if (expression.symbol < 0) return;

    const auto& symbol = result.symbols[expression.symbol];
    if (symbol.type == Type::Error) return;
    if (symbol.kind == SymbolKind::Method || symbol.kind == SymbolKind::Import) {
        error(expression.token, "'" + symbol.name.lexeme + "' is a method, expected a variable");
        return;
    }
    if (index) {
        if (symbol.length == 0) {
            error(expression.token, "'" + symbol.name.lexeme + "' is not an array");
            return;
        }
        if (index->type == Type::Error) return;
        if (index->type != Type::Int || index->array) {
            error(index->token, "Array index must have type int");
            return;
        }
    }
    expression.type = symbol.type;
    expression.array = !index && symbol.length > 0;
}

void Analyzer::checkCall(Expression& expression) {
    expression.symbol = lookup(expression.token);
    bool valid = true;
    for (auto& argument : expression.operands) {
        checkExpression(*argument);
        if (argument->type == Type::Error) valid = false;
    }
    if (expression.symbol < 0) return;

    const auto& symbol = result.symbols[expression.symbol];
    if (symbol.kind == SymbolKind::Import) {
        if (valid) expression.type = Type::Int;
        return;
    }
    if (symbol.kind != SymbolKind::Method) {
        error(expression.token, "'" + symbol.name.lexeme + "' is not callable");
        return;
    }
    if (expression.operands.size() != symbol.parameters.size()) {
        error(expression.token, "Wrong number of arguments for '" + symbol.name.lexeme + "'");
        return;
    }
    for (std::size_t i = 0; i < expression.operands.size(); ++i) {
        const auto& argument = *expression.operands[i];
        if (argument.type == Type::Error) continue;
        if (argument.array || argument.type != symbol.parameters[i]) {
            error(argument.token, "Argument " + std::to_string(i + 1) + " of '" +
                                  symbol.name.lexeme + "' must have type " +
                                  typeName(symbol.parameters[i]));
            valid = false;
        }
    }
    if (valid) expression.type = symbol.type;
}

void Analyzer::checkUnary(Expression& expression) {
    auto& operand = *expression.operands.front();
    const auto& op = expression.token.lexeme;

    // Объединяем минус и целочисленный литерал до проверки диапазона.
    if (op == "-" && operand.kind == ExprKind::Literal &&
        (operand.token.type == TokenType::IntLiteral || operand.token.type == TokenType::LongLiteral)) {
        const Type type = integerType(operand.token);
        if (!readInteger(operand.token.lexeme, type, true, expression.value)) {
            error(expression.token, std::string("Literal is outside the range of ") + typeName(type));
            return;
        }
        expression.token.lexeme += operand.token.lexeme;
        expression.kind = ExprKind::Literal;
        expression.type = type;
        expression.operands.clear();
        return;
    }

    checkExpression(operand);
    if (operand.type == Type::Error) return;
    if (operand.array || (op == "!" ? operand.type != Type::Bool : !isNumber(operand.type))) {
        error(expression.token, "Invalid operand for '" + op + "'");
        return;
    }
    expression.type = op == "int" ? Type::Int : op == "long" ? Type::Long : operand.type;
}

void Analyzer::checkBinary(Expression& expression) {
    auto& left = *expression.operands[0];
    auto& right = *expression.operands[1];
    checkExpression(left);
    checkExpression(right);
    if (left.type == Type::Error || right.type == Type::Error) return;

    const auto& op = expression.token.lexeme;
    const bool matching = left.type == right.type;
    const bool numbers = isNumber(left.type) && isNumber(right.type);
    bool valid = false;
    Type type = Type::Bool;
    if (op == "&&" || op == "||") {
        valid = matching && left.type == Type::Bool;
    } else if (op == "==" || op == "!=") {
        valid = matching && (numbers || left.type == Type::Bool);
    } else if (op == "<" || op == ">" || op == "<=" || op == ">=") {
        valid = numbers;
    } else {
        valid = numbers && matching;
        type = left.type;
    }

    if (valid && !left.array && !right.array) {
        expression.type = type;
    } else {
        error(expression.token, "Invalid operands for '" + op + "'");
    }
}

void Analyzer::declareVariable(Variable& variable, SymbolKind kind) {
    std::int64_t length = 0;
    Type type = variable.type;
    if (variable.size && (!readInteger(variable.size->lexeme, Type::Int, false, length) || length < 1)) {
        error(*variable.size, "Array size must be a positive int");
        type = Type::Error;
        length = 0;
    }
    variable.symbol = declare({kind, variable.name, type, static_cast<int>(length), {}});
}

int Analyzer::declare(Symbol symbol) {
    const int id = static_cast<int>(result.symbols.size());
    if (!scopes.back().emplace(symbol.name.lexeme, id).second) {
        error(symbol.name, "Duplicate declaration of '" + symbol.name.lexeme + "'");
        return -1;
    }
    result.symbols.push_back(std::move(symbol));
    return id;
}

int Analyzer::lookup(const Token& name) {
    for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
        const auto found = scope->find(name.lexeme);
        if (found != scope->end()) return found->second;
    }
    error(name, "Undeclared identifier '" + name.lexeme + "'");
    return -1;
}

void Analyzer::error(const Token& token, std::string message) {
    result.errors.push_back({token, std::move(message)});
}

} // namespace

SemanticResult analyze(Program& program) {
    return Analyzer().run(program);
}
