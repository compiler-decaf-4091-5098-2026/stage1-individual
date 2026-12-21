// cfg.h -- control-flow graph construction for Decaf methods (stage 3).
//
// The CFG is a debugging/analysis structure derived from the structured IR:
// every method is split into basic blocks whose terminators are conditionals,
// jumps and returns.  The code generator does not need it (it walks the
// structured IR directly and emits labels), but the graph is printed by
// '-t cfg' and documents the intended control flow for the design report.
#pragma once

#include "ir.h"

#include <ostream>
#include <string>
#include <vector>

struct CfgBlock {
    int id = 0;
    std::vector<IrStmtPtr> statements;  // straight-line statements of the block
    std::vector<int> successors;
    bool entry = false;
    bool exit = false;
};

struct CfgMethod {
    std::string className;
    std::string methodName;
    std::vector<CfgBlock> blocks;
    int entry = 0;
    int exit = -1;
};

class CfgBuilder {
public:
    static CfgMethod build(const IrClass& cls, const IrMethod& method);
};

void dumpCfg(const IrProgram& program, std::ostream& out);
