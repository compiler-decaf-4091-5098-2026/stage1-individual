#include "Ast.h"

#include <ostream>
#include <string>

namespace {

std::string indent(int depth) {
    return std::string(2 * depth, ' ');
}

void printVariable(std::ostream& out, const Variable& variable, int depth) {
    out << indent(depth) << typeName(variable.type) << ' ' << variable.name.lexeme;
    if (variable.size) out << '[' << variable.size->lexeme << ']';
    out << " #" << variable.symbol << '\n';
}

void printExpression(std::ostream& out, const Expression& expression, int depth) {
    out << indent(depth);
    if (expression.kind == Expression::Kind::Length) out << "len ";
    out << expression.token.lexeme << " (" << typeName(expression.type);
    if (expression.array) out << "[]";
    out << ')';
    if (expression.symbol >= 0) out << " #" << expression.symbol;
    out << '\n';
    for (const auto& operand : expression.operands) {
        printExpression(out, *operand, depth + 1);
    }
}

void printBlock(std::ostream& out, const Block& block, int depth);

void printStatement(std::ostream& out, const Statement& statement, int depth) {
    out << indent(depth) << statement.token.lexeme << '\n';
    if (statement.initial) printStatement(out, *statement.initial, depth + 1);
    if (statement.target) printExpression(out, *statement.target, depth + 1);
    if (statement.value) printExpression(out, *statement.value, depth + 1);
    if (statement.body) printBlock(out, *statement.body, depth + 1);
    if (statement.alternative) {
        out << indent(depth + 1) << "else\n";
        printBlock(out, *statement.alternative, depth + 2);
    }
    if (statement.update) printStatement(out, *statement.update, depth + 1);
}

void printBlock(std::ostream& out, const Block& block, int depth) {
    out << indent(depth) << "block\n";
    for (const auto& variable : block.variables) printVariable(out, variable, depth + 1);
    for (const auto& statement : block.statements) printStatement(out, *statement, depth + 1);
}

} // namespace

void printAst(std::ostream& out, const Program& program) {
    out << "AST\n";
    for (const auto& name : program.imports) out << "  import " << name.lexeme << '\n';
    for (const auto& variable : program.globals) printVariable(out, variable, 1);
    for (const auto& method : program.methods) {
        out << "  " << typeName(method.result) << ' ' << method.name.lexeme
            << " #" << method.symbol << '\n';
        for (const auto& parameter : method.parameters) printVariable(out, parameter, 2);
        printBlock(out, *method.body, 2);
    }
}
