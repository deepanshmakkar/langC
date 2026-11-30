#include "langc/backend/layout.h"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace langc::backend {

namespace {

using namespace machine;

std::uint32_t nextBlock(const Layout& layout, std::uint32_t id) {
    const auto& order = layout.block_order;
    const auto found = std::find(order.begin(), order.end(), id);
    if (found == order.end() || std::next(found) == order.end()) {
        return UINT32_MAX;
    }
    return *std::next(found);
}

} // namespace

void layoutBlocks(Function& function) {
    if (!function.layout) {
        return;
    }
    Layout& layout = *function.layout;
    std::unordered_map<std::uint32_t, const Block*> by_id;
    for (const Block& block : function.blocks) {
        by_id.emplace(block.id, &block);
    }
    std::vector<std::uint32_t> order;
    std::unordered_set<std::uint32_t> visited;
    std::vector<std::pair<std::uint32_t, std::size_t>> stack;
    const auto push = [&](const std::uint32_t id) {
        if (by_id.contains(id) && visited.insert(id).second) {
            stack.emplace_back(id, 0);
        }
    };
    push(function.entry);
    std::vector<std::uint32_t> postorder;
    while (!stack.empty()) {
        auto& [id, next] = stack.back();
        const Block* block = by_id.at(id);
        std::vector<std::uint32_t> successors = block->successors;
        std::sort(successors.rbegin(), successors.rend());
        if (next < successors.size()) {
            const std::uint32_t successor = successors.at(next++);
            push(successor);
            continue;
        }
        postorder.push_back(id);
        stack.pop_back();
    }
    order.assign(postorder.rbegin(), postorder.rend());
    std::vector<std::uint32_t> remaining;
    for (const Block& block : function.blocks) {
        if (!visited.contains(block.id)) {
            remaining.push_back(block.id);
        }
    }
    std::sort(remaining.begin(), remaining.end());
    order.insert(order.end(), remaining.begin(), remaining.end());
    layout.block_order = order;
}

std::string branchSimplificationText(const Function& function) {
    std::ostringstream out;
    const Layout* layout = function.layout ? &*function.layout : nullptr;
    std::vector<std::uint32_t> order;
    if (layout && !layout->block_order.empty()) {
        order = layout->block_order;
    } else {
        for (const Block& block : function.blocks) {
            order.push_back(block.id);
        }
    }
    for (std::size_t index = 0; index < order.size(); ++index) {
        const std::uint32_t id = order.at(index);
        const auto found = std::find_if(function.blocks.begin(), function.blocks.end(),
                                        [&](const Block& block) { return block.id == id; });
        if (found == function.blocks.end()) {
            continue;
        }
        const auto& term = found->terminator;
        const std::uint32_t next =
            index + 1 < order.size() ? order.at(index + 1) : UINT32_MAX;
        out << "block " << id << ' ';
        if (term.kind == Terminator::Kind::Jump) {
            out << (term.target == next ? "fallthrough" : "jump");
        } else if (term.kind == Terminator::Kind::Branch) {
            if (term.false_target == next) {
                out << "fallthrough-false";
            } else if (term.true_target == next) {
                out << "fallthrough-true invert=" << condName(invertCond(term.condition));
            } else {
                out << "branch";
            }
        } else {
            out << "exit";
        }
        out << '\n';
    }
    return out.str();
}

std::uint32_t nextBlockInLayout(const Function& function, std::uint32_t id) {
    if (!function.layout) {
        return UINT32_MAX;
    }
    return nextBlock(*function.layout, id);
}

} // namespace langc::backend
