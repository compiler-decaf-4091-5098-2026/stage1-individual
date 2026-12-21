// opt.h -- local optimizations on the typed IR (stage 4).
//
// The optimizer is a tree pass over the IR built by the semantic analyzer.
// It performs three local transformations:
//
//   * constant folding of arithmetic, comparison and short-circuit expressions
//     (also algebraic identities such as x + 0, x * 1, x * 0);
//   * constant-condition simplification: if/while/for with a literal condition
//     keep only the reachable branch;
//   * dead-statement removal after return, break and continue.
//
// It never changes the meaning of a program: every rewrite is justified by the
// language semantics, and side effects are never reordered or dropped.
#pragma once

#include "ir.h"

struct OptimizationStats {
    int foldedConstants = 0;
    int simplifiedConditions = 0;
    int removedStatements = 0;
};

class Optimizer {
public:
    explicit Optimizer(IrProgram& program) : program(program) {}

    OptimizationStats run();

private:
    IrProgram& program;
    OptimizationStats stats;

    IrExprPtr optimizeExpr(const IrExprPtr& expr);
    IrStmtPtr optimizeStmt(const IrStmtPtr& stmt);
    IrStmtPtr optimizeBlock(const std::shared_ptr<IrBlock>& block);

    IrExprPtr foldBinary(const std::shared_ptr<IrBinary>& node);
    IrExprPtr foldUnary(const std::shared_ptr<IrUnary>& node);
};
