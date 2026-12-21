#pragma once

#include "Ir.h"

#include <deque>
#include <optional>
#include <utility>

// Лаб. 4. Граф хранит обе стороны рёбер для прямых и обратных задач.
struct FlowGraph {
    std::vector<std::vector<int>> next;
    std::vector<std::vector<int>> previous;
    std::vector<bool> reachable;

    explicit FlowGraph(const Function& function)
        : next(function.blocks.size()), previous(function.blocks.size()),
          reachable(function.blocks.size(), false) {
        for (std::size_t block = 0; block < function.blocks.size(); ++block) {
            next[block] = successors(function.blocks[block]);
            for (const int successor : next[block]) {
                previous[successor].push_back(static_cast<int>(block));
            }
        }
        std::deque<int> pending{0};
        reachable[0] = true;
        while (!pending.empty()) {
            const int block = pending.front();
            pending.pop_front();
            for (const int successor : next[block]) {
                if (!reachable[successor]) {
                    reachable[successor] = true;
                    pending.push_back(successor);
                }
            }
        }
    }
};

enum class Direction { Forward, Backward };

template <typename Facts>
struct FlowResult {
    std::vector<Facts> in;
    std::vector<Facts> out;
};

// merge объединяет сведения разных путей, transfer учитывает инструкции блока.
// Для прямой задачи nullopt означает ещё не посещённый путь, а пустой набор
// означает, что на известном пути пока ничего нельзя гарантировать.
template <typename Facts, typename Merge, typename Transfer>
FlowResult<Facts> solveFlow(const FlowGraph& graph, Direction direction, Merge merge, Transfer transfer) {
    const bool forward = direction == Direction::Forward;
    const auto& inputEdges = forward ? graph.previous : graph.next;
    const auto& outputEdges = forward ? graph.next : graph.previous;
    const std::size_t count = graph.next.size();
    std::vector<Facts> incoming(count);
    std::vector<std::optional<Facts>> outgoing(count);
    std::vector<bool> queued = graph.reachable;
    std::deque<int> pending;

    for (std::size_t block = 0; block < count; ++block) {
        if (graph.reachable[block]) {
            if (forward) {
                pending.push_back(static_cast<int>(block));
            } else {
                outgoing[block] = Facts{};
                pending.push_front(static_cast<int>(block));
            }
        }
    }

    while (!pending.empty()) {
        const int block = pending.front();
        pending.pop_front();
        queued[block] = false;

        std::optional<Facts> merged;
        if ((forward && block == 0) || (!forward && inputEdges[block].empty())) {
            merged = Facts{};
        }
        for (const int neighbor : inputEdges[block]) {
            if (!outgoing[neighbor]) continue;
            if (merged) {
                merge(*merged, *outgoing[neighbor]);
            } else {
                merged = *outgoing[neighbor];
            }
        }
        if (!merged) continue;

        incoming[block] = *merged;
        Facts updated = transfer(block, std::move(*merged));
        if (!outgoing[block] || *outgoing[block] != updated) {
            outgoing[block] = std::move(updated);
            for (const int neighbor : outputEdges[block]) {
                if (graph.reachable[neighbor] && !queued[neighbor]) {
                    pending.push_back(neighbor);
                    queued[neighbor] = true;
                }
            }
        }
    }

    std::vector<Facts> afterTransfer(count);
    for (std::size_t block = 0; block < count; ++block) {
        if (outgoing[block]) afterTransfer[block] = std::move(*outgoing[block]);
    }
    if (forward) return {std::move(incoming), std::move(afterTransfer)};
    return {std::move(afterTransfer), std::move(incoming)};
}
