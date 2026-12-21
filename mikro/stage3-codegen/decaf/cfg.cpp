#include "cfg.h"

#include <ostream>
#include <sstream>

namespace {

class Builder {
public:
    Builder(const IrClass& cls, const IrMethod& method) : method(method) {
        cfg.className = cls.name;
        cfg.methodName = method.name;
        // Block 0 is the entry, block 1 the exit; both always exist so that
        // returns and falling off the end have a single merge point.
        entryBlock = newBlock();
        exitBlock = newBlock();
        cfg.entry = entryBlock;
        cfg.exit = exitBlock;
        cfg.blocks[exitBlock].exit = true;
        cfg.blocks[entryBlock].entry = true;
        current = entryBlock;
    }

    CfgMethod run() {
        if (method.body) buildStmt(method.body);
        if (!terminated) connect(current, exitBlock);
        return cfg;
    }

private:
    const IrMethod& method;
    CfgMethod cfg;
    int entryBlock = 0;
    int exitBlock = 0;
    int current = 0;
    bool terminated = false;

    struct LoopTarget {
        int breakTarget;
        int continueTarget;
    };
    std::vector<LoopTarget> loops;

    int newBlock() {
        CfgBlock block;
        block.id = static_cast<int>(cfg.blocks.size());
        cfg.blocks.push_back(std::move(block));
        return static_cast<int>(cfg.blocks.size()) - 1;
    }

    void connect(int from, int to) {
        if (from < 0 || to < 0) return;
        auto& successors = cfg.blocks[from].successors;
        for (int existing : successors) {
            if (existing == to) return;
        }
        successors.push_back(to);
    }

    void addStatement(const IrStmtPtr& stmt) {
        if (terminated) return;
        cfg.blocks[current].statements.push_back(stmt);
    }

    void startDeadBlock() {
        current = newBlock();
        terminated = true;
    }

    void switchTo(int block) {
        current = block;
        terminated = false;
    }

    void buildStmt(const IrStmtPtr& stmt) {
        if (!stmt) return;

        if (auto block = dynamic_cast<IrBlock*>(stmt.get())) {
            for (const auto& inner : block->stmts) buildStmt(inner);
            return;
        }

        if (auto ifStmt = dynamic_cast<IrIfStmt*>(stmt.get())) {
            addStatement(stmt);
            const int thenBlock = newBlock();
            const int elseBlock = ifStmt->elseB ? newBlock() : -1;
            const int afterBlock = newBlock();
            connect(current, thenBlock);
            if (elseBlock >= 0) connect(current, elseBlock);
            else connect(current, afterBlock);

            switchTo(thenBlock);
            buildStmt(ifStmt->thenB);
            if (!terminated) connect(current, afterBlock);

            if (elseBlock >= 0) {
                switchTo(elseBlock);
                buildStmt(ifStmt->elseB);
                if (!terminated) connect(current, afterBlock);
            }
            switchTo(afterBlock);
            return;
        }

        if (auto whileStmt = dynamic_cast<IrWhileStmt*>(stmt.get())) {
            // The condition is its own block because it is re-evaluated.
            const int condBlock = newBlock();
            connect(current, condBlock);
            switchTo(condBlock);
            addStatement(stmt);
            const int bodyBlock = newBlock();
            const int afterBlock = newBlock();
            connect(condBlock, bodyBlock);
            connect(condBlock, afterBlock);

            loops.push_back({afterBlock, condBlock});
            switchTo(bodyBlock);
            buildStmt(whileStmt->body);
            if (!terminated) connect(current, condBlock);
            loops.pop_back();

            switchTo(afterBlock);
            return;
        }

        if (auto forStmt = dynamic_cast<IrForStmt*>(stmt.get())) {
            buildStmt(forStmt->init);
            const int condBlock = newBlock();
            connect(current, condBlock);
            switchTo(condBlock);
            if (forStmt->cond) addStatement(stmt);

            const int bodyBlock = newBlock();
            const int updateBlock = newBlock();
            const int afterBlock = newBlock();
            connect(condBlock, bodyBlock);
            if (forStmt->cond) connect(condBlock, afterBlock);

            loops.push_back({afterBlock, updateBlock});
            switchTo(bodyBlock);
            buildStmt(forStmt->body);
            if (!terminated) connect(current, updateBlock);

            switchTo(updateBlock);
            buildStmt(forStmt->update);
            if (!terminated) connect(current, condBlock);
            loops.pop_back();

            switchTo(afterBlock);
            return;
        }

        if (dynamic_cast<IrReturnStmt*>(stmt.get())) {
            addStatement(stmt);
            connect(current, exitBlock);
            startDeadBlock();
            return;
        }

        if (dynamic_cast<IrBreakStmt*>(stmt.get())) {
            addStatement(stmt);
            if (!loops.empty()) connect(current, loops.back().breakTarget);
            startDeadBlock();
            return;
        }

        if (dynamic_cast<IrContinueStmt*>(stmt.get())) {
            addStatement(stmt);
            if (!loops.empty()) connect(current, loops.back().continueTarget);
            startDeadBlock();
            return;
        }

        addStatement(stmt);
    }
};

std::string describe(const IrStmtPtr& stmt) {
    std::ostringstream out;
    out << "line " << stmt->line << ": ";
    if (auto decl = dynamic_cast<IrVarDeclStmt*>(stmt.get())) {
        out << "VarDecl " << (decl->symbol ? decl->symbol->name : "?");
        if (decl->symbol) out << " : " << typeToString(decl->symbol->type)
                              << " slot=" << decl->symbol->slot;
    } else if (dynamic_cast<IrExprStmt*>(stmt.get())) {
        out << "ExprStmt";
    } else if (dynamic_cast<IrIfStmt*>(stmt.get())) {
        out << "If (condition)";
    } else if (dynamic_cast<IrWhileStmt*>(stmt.get())) {
        out << "While (condition)";
    } else if (dynamic_cast<IrForStmt*>(stmt.get())) {
        out << "For (condition)";
    } else if (dynamic_cast<IrReturnStmt*>(stmt.get())) {
        out << "Return";
    } else {
        out << "Statement";
    }
    return out.str();
}

}  // namespace

CfgMethod CfgBuilder::build(const IrClass& cls, const IrMethod& method) {
    Builder builder(cls, method);
    return builder.run();
}

void dumpCfg(const IrProgram& program, std::ostream& out) {
    out << "=== CFG ===\n";
    for (const auto& clsPtr : program.classes) {
        if (clsPtr->name == "Object") continue;
        for (const auto& methodPtr : clsPtr->methods) {
            if (!methodPtr->body) continue;
            CfgMethod cfg = CfgBuilder::build(*clsPtr, *methodPtr);

            // Mark blocks that no path from the entry can reach (they appear
            // after a return, break or continue).
            std::vector<bool> reachable(cfg.blocks.size(), false);
            std::vector<int> work{cfg.entry};
            reachable[cfg.entry] = true;
            while (!work.empty()) {
                int id = work.back();
                work.pop_back();
                for (int successor : cfg.blocks[id].successors) {
                    if (!reachable[successor]) {
                        reachable[successor] = true;
                        work.push_back(successor);
                    }
                }
            }

            out << "Method " << cfg.className << "." << cfg.methodName
                << " (" << cfg.blocks.size() << " basic blocks)\n";
            for (const auto& block : cfg.blocks) {
                out << "  block " << block.id;
                if (block.entry) out << " [entry]";
                if (block.exit) out << " [exit]";
                if (!reachable[block.id]) out << " [unreachable]";
                out << "\n";
                for (const auto& stmt : block.statements) {
                    out << "    " << describe(stmt) << "\n";
                }
                out << "    successors:";
                if (block.successors.empty()) {
                    out << " -";
                } else {
                    for (int successor : block.successors) out << " " << successor;
                }
                out << "\n";
            }
            out << "\n";
        }
    }
}
