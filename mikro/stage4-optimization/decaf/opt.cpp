// opt.cpp -- implementation of the IR optimizer (stage 4).
#include "opt.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {

IrExprPtr intLiteral(long long value, const IrExprPtr& like) {
    auto lit = std::make_shared<IrIntLit>();
    lit->value = value;
    lit->raw = std::to_string(value);
    lit->type = like->type;
    lit->line = like->line;
    lit->col = like->col;
    return lit;
}

IrExprPtr boolLiteral(bool value, const IrExprPtr& like) {
    auto lit = std::make_shared<IrBoolLit>();
    lit->value = value;
    lit->type = like->type;
    lit->line = like->line;
    lit->col = like->col;
    return lit;
}

bool intValue(const IrExprPtr& expr, long long& out) {
    if (auto lit = dynamic_cast<IrIntLit*>(expr.get())) {
        out = lit->value;
        return true;
    }
    return false;
}

bool boolValue(const IrExprPtr& expr, bool& out) {
    if (auto lit = dynamic_cast<IrBoolLit*>(expr.get())) {
        out = lit->value;
        return true;
    }
    return false;
}

// Reading a variable, `this` or a literal has no side effects and cannot trap,
// so it may be dropped by an algebraic rewrite. Calls, assignments, indexing
// and field access are not pure: indexing may fail a run-time bounds check.
bool isPure(const IrExprPtr& expr) {
    return dynamic_cast<IrVar*>(expr.get()) || dynamic_cast<IrThis*>(expr.get()) ||
           dynamic_cast<IrIntLit*>(expr.get()) || dynamic_cast<IrBoolLit*>(expr.get()) ||
           dynamic_cast<IrStrLit*>(expr.get()) || dynamic_cast<IrNullLit*>(expr.get());
}

bool isTerminator(const IrStmtPtr& stmt) {
    return dynamic_cast<IrReturnStmt*>(stmt.get()) ||
           dynamic_cast<IrBreakStmt*>(stmt.get()) ||
           dynamic_cast<IrContinueStmt*>(stmt.get());
}

}  // namespace

OptimizationStats Optimizer::run() {
    for (auto& cls : program.classes) {
        for (auto& method : cls->methods) {
            if (method->body) {
                method->body = optimizeStmt(method->body);
            }
        }
    }
    return stats;
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

IrExprPtr Optimizer::optimizeExpr(const IrExprPtr& expr) {
    if (!expr) return expr;

    if (auto node = std::dynamic_pointer_cast<IrBinary>(expr)) {
        node->lhs = optimizeExpr(node->lhs);
        node->rhs = optimizeExpr(node->rhs);
        return foldBinary(node);
    }
    if (auto node = std::dynamic_pointer_cast<IrUnary>(expr)) {
        node->operand = optimizeExpr(node->operand);
        return foldUnary(node);
    }
    if (auto node = std::dynamic_pointer_cast<IrFieldAccess>(expr)) {
        node->object = optimizeExpr(node->object);
        return expr;
    }
    if (auto node = std::dynamic_pointer_cast<IrIndex>(expr)) {
        node->array = optimizeExpr(node->array);
        node->index = optimizeExpr(node->index);
        return expr;
    }
    if (auto node = std::dynamic_pointer_cast<IrCall>(expr)) {
        if (node->receiver) node->receiver = optimizeExpr(node->receiver);
        for (auto& arg : node->args) arg = optimizeExpr(arg);
        return expr;
    }
    if (auto node = std::dynamic_pointer_cast<IrNewObject>(expr)) {
        for (auto& arg : node->args) arg = optimizeExpr(arg);
        return expr;
    }
    if (auto node = std::dynamic_pointer_cast<IrNewArray>(expr)) {
        node->size = optimizeExpr(node->size);
        return expr;
    }
    if (auto node = std::dynamic_pointer_cast<IrAssign>(expr)) {
        node->target = optimizeExpr(node->target);
        node->value = optimizeExpr(node->value);
        return expr;
    }
    return expr;
}

IrExprPtr Optimizer::foldBinary(const std::shared_ptr<IrBinary>& node) {
    const std::string& op = node->op;
    const IrExprPtr& lhs = node->lhs;
    const IrExprPtr& rhs = node->rhs;

    // Short-circuit logical operators: only the left operand is evaluated when
    // it decides the result, so dropping the other side is safe.
    bool leftBool = false, rightBool = false;
    if (op == "&&" || op == "||") {
        if (boolValue(lhs, leftBool)) {
            if (op == "&&") {
                if (!leftBool) {
                    ++stats.foldedConstants;
                    return boolLiteral(false, node);
                }
                return rhs;  // true && x  ->  x
            }
            if (leftBool) {
                ++stats.foldedConstants;
                return boolLiteral(true, node);
            }
            return rhs;      // false || x ->  x
        }
        if (boolValue(rhs, rightBool)) {
            if (op == "&&" && rightBool) return lhs;    // x && true  ->  x
            if (op == "||" && !rightBool) return lhs;   // x || false ->  x
        }
        return node;
    }

    // Equality of two boolean literals.
    if ((op == "==" || op == "!=") && boolValue(lhs, leftBool) && boolValue(rhs, rightBool)) {
        const bool equal = (leftBool == rightBool);
        ++stats.foldedConstants;
        return boolLiteral(op == "==" ? equal : !equal, node);
    }

    long long leftInt = 0, rightInt = 0;
    if (intValue(lhs, leftInt) && intValue(rhs, rightInt)) {
        const auto l = static_cast<uint64_t>(leftInt);
        const auto r = static_cast<uint64_t>(rightInt);

        if (op == "+" || op == "-" || op == "*") {
            uint64_t value = 0;
            if (op == "+") value = l + r;
            else if (op == "-") value = l - r;
            else value = l * r;
            ++stats.foldedConstants;
            return intLiteral(static_cast<long long>(value), node);
        }
        if (op == "/" || op == "%") {
            // Division by zero and INT64_MIN / -1 trap at run time; keep them.
            if (rightInt == 0 ||
                (leftInt == std::numeric_limits<long long>::min() && rightInt == -1)) {
                return node;
            }
            const long long value = (op == "/") ? leftInt / rightInt : leftInt % rightInt;
            ++stats.foldedConstants;
            return intLiteral(value, node);
        }
        bool result = false;
        bool compare = true;
        if (op == "<") result = leftInt < rightInt;
        else if (op == "<=") result = leftInt <= rightInt;
        else if (op == ">") result = leftInt > rightInt;
        else if (op == ">=") result = leftInt >= rightInt;
        else if (op == "==") result = leftInt == rightInt;
        else if (op == "!=") result = leftInt != rightInt;
        else compare = false;
        if (compare) {
            ++stats.foldedConstants;
            return boolLiteral(result, node);
        }
    }

    // Algebraic identities for integer arithmetic. The simplified operand must
    // be pure, otherwise the rewrite would drop or duplicate a side effect.
    if (isPure(lhs) || isPure(rhs)) {
        if (op == "+" || op == "-" || op == "*" || op == "/") {
            if (isPure(rhs) && intValue(rhs, rightInt)) {
                if ((op == "+" || op == "-") && rightInt == 0) return lhs;
                if (op == "*" && rightInt == 1) return lhs;
                if (op == "*" && rightInt == 0) {
                    ++stats.foldedConstants;
                    return intLiteral(0, node);
                }
                if (op == "/" && rightInt == 1) return lhs;
            }
            if (isPure(lhs) && intValue(lhs, leftInt)) {
                if (op == "+" && leftInt == 0) return rhs;
                if (op == "*" && leftInt == 1) return rhs;
                if (op == "*" && leftInt == 0) {
                    ++stats.foldedConstants;
                    return intLiteral(0, node);
                }
            }
        }
    }
    return node;
}

IrExprPtr Optimizer::foldUnary(const std::shared_ptr<IrUnary>& node) {
    long long value = 0;
    if (node->op == "-" && intValue(node->operand, value) &&
        value != std::numeric_limits<long long>::min()) {
        ++stats.foldedConstants;
        return intLiteral(-value, node);
    }
    bool flag = false;
    if (node->op == "!" && boolValue(node->operand, flag)) {
        ++stats.foldedConstants;
        return boolLiteral(!flag, node);
    }
    return node;
}

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

IrStmtPtr Optimizer::optimizeStmt(const IrStmtPtr& stmt) {
    if (!stmt) return stmt;

    if (auto block = std::dynamic_pointer_cast<IrBlock>(stmt)) {
        return optimizeBlock(block);
    }
    if (auto decl = std::dynamic_pointer_cast<IrVarDeclStmt>(stmt)) {
        if (decl->init) decl->init = optimizeExpr(decl->init);
        return stmt;
    }
    if (auto exprStmt = std::dynamic_pointer_cast<IrExprStmt>(stmt)) {
        if (exprStmt->expr) exprStmt->expr = optimizeExpr(exprStmt->expr);
        return stmt;
    }
    if (auto ifStmt = std::dynamic_pointer_cast<IrIfStmt>(stmt)) {
        ifStmt->cond = optimizeExpr(ifStmt->cond);
        ifStmt->thenB = optimizeStmt(ifStmt->thenB);
        if (ifStmt->elseB) ifStmt->elseB = optimizeStmt(ifStmt->elseB);
        bool value = false;
        if (boolValue(ifStmt->cond, value)) {
            ++stats.simplifiedConditions;
            return value ? ifStmt->thenB : ifStmt->elseB;
        }
        return stmt;
    }
    if (auto whileStmt = std::dynamic_pointer_cast<IrWhileStmt>(stmt)) {
        whileStmt->cond = optimizeExpr(whileStmt->cond);
        whileStmt->body = optimizeStmt(whileStmt->body);
        bool value = false;
        if (boolValue(whileStmt->cond, value) && !value) {
            ++stats.simplifiedConditions;
            return nullptr;
        }
        return stmt;
    }
    if (auto forStmt = std::dynamic_pointer_cast<IrForStmt>(stmt)) {
        forStmt->init = optimizeStmt(forStmt->init);
        if (forStmt->cond) forStmt->cond = optimizeExpr(forStmt->cond);
        if (forStmt->update) forStmt->update = optimizeStmt(forStmt->update);
        forStmt->body = optimizeStmt(forStmt->body);
        bool value = false;
        if (forStmt->cond && boolValue(forStmt->cond, value) && !value) {
            ++stats.simplifiedConditions;
            return forStmt->init;  // the loop is never entered
        }
        return stmt;
    }
    if (auto returnStmt = std::dynamic_pointer_cast<IrReturnStmt>(stmt)) {
        if (returnStmt->value) returnStmt->value = optimizeExpr(returnStmt->value);
        return stmt;
    }
    return stmt;
}

IrStmtPtr Optimizer::optimizeBlock(const std::shared_ptr<IrBlock>& block) {
    std::vector<IrStmtPtr> kept;
    bool terminated = false;
    for (const auto& stmt : block->stmts) {
        if (terminated) {
            ++stats.removedStatements;  // unreachable code after return/break/continue
            continue;
        }
        IrStmtPtr optimized = optimizeStmt(stmt);
        if (!optimized) {
            ++stats.removedStatements;
            continue;
        }
        kept.push_back(optimized);
        if (isTerminator(optimized)) terminated = true;
    }
    block->stmts = std::move(kept);
    return block;
}
