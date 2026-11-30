#include "langc/backend/regalloc.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace langc::backend {

namespace {

using namespace machine;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::uint32_t widthBytes(const Width width) {
    switch (width) {
    case Width::B8:
        return 1;
    case Width::B16:
        return 2;
    case Width::B32:
        return 4;
    case Width::B64:
        return 8;
    case Width::None:
        break;
    }
    return 8;
}

struct Group {
    std::vector<std::uint32_t> members;
    RegClass reg_class = RegClass::Gpr;
    bool crosses_call = false;
    std::uint32_t bundle = 0;
    std::uint32_t cost = 1;
};

class UnionFind {
  public:
    explicit UnionFind(std::size_t size) : parent_(size) {
        for (std::size_t index = 0; index < size; ++index) {
            parent_.at(index) = static_cast<std::uint32_t>(index);
        }
    }
    std::uint32_t find(const std::uint32_t value) {
        std::uint32_t root = value;
        while (parent_.at(root) != root) {
            root = parent_.at(root);
        }
        std::uint32_t current = value;
        while (parent_.at(current) != root) {
            const std::uint32_t next = parent_.at(current);
            parent_.at(current) = root;
            current = next;
        }
        return root;
    }
    bool unite(const std::uint32_t left, const std::uint32_t right) {
        const std::uint32_t a = find(left);
        const std::uint32_t b = find(right);
        if (a == b) {
            return false;
        }
        parent_.at(std::max(a, b)) = std::min(a, b);
        return true;
    }

  private:
    std::vector<std::uint32_t> parent_;
};

std::vector<std::vector<bool>> buildInterference(const Function& function,
                                                 const LivenessResult& liveness) {
    const std::size_t count = function.vregs.size();
    std::vector<std::vector<bool>> graph(count, std::vector<bool>(count, false));
    const auto connect = [&](const std::uint32_t left, const std::uint32_t right) {
        if (left == right || left >= count || right >= count ||
            function.vregs.at(left).reg_class != function.vregs.at(right).reg_class) {
            return;
        }
        graph.at(left).at(right) = true;
        graph.at(right).at(left) = true;
    };
    std::size_t position = 0;
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (position >= liveness.live_after.size()) {
                fail("liveness does not cover all instructions");
            }
            const std::vector<std::uint32_t> defs = inst.defs;
            for (const std::uint32_t def : defs) {
                for (const std::uint32_t other : liveness.live_after.at(position)) {
                    connect(def, other);
                }
                for (const std::uint32_t other : defs) {
                    connect(def, other);
                }
            }
            ++position;
        }
    }
    return graph;
}

std::vector<bool> crossCallValues(const Function& function, const LivenessResult& liveness) {
    std::vector<bool> result(function.vregs.size(), false);
    std::size_t position = 0;
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.opcode == Opcode::Call && position < liveness.live_after.size()) {
                for (const std::uint32_t value : liveness.live_after.at(position)) {
                    if (value < result.size()) {
                        result.at(value) = true;
                    }
                }
            }
            ++position;
        }
    }
    return result;
}

std::int32_t finishFrame(const Function& function, const AllocationOptions& options,
                         std::vector<std::int32_t>& slots, Layout& layout) {
    std::int32_t base = -8 * static_cast<std::int32_t>(function.vregs.size());
    for (std::size_t index = 0; index < function.frame.size(); ++index) {
        const auto size = static_cast<std::int64_t>(function.frame.at(index).size);
        base -= static_cast<std::int32_t>(std::max<std::int64_t>(16, (size + 15) - (size + 15) % 16));
        layout.object.at(index) = base;
    }
    const std::int32_t spill_base = std::max<std::int32_t>(48, -base);
    std::int32_t cursor = spill_base;
    for (std::uint32_t id = 0; id < function.vregs.size(); ++id) {
        if (slots.at(id) >= 0) {
            const std::int32_t bytes =
                static_cast<std::int32_t>(widthBytes(function.vregs.at(id).width));
            slots.at(id) = cursor;
            cursor += bytes;
        }
    }
    cursor = std::max(cursor, spill_base + 8);
    for (std::size_t unit = 0; unit < layout.saved.size(); ++unit) {
        layout.saved.at(unit) = cursor;
        cursor += 8;
    }
    cursor += 48;
    std::uint32_t outgoing = 0;
    for (const auto& block : function.blocks) {
        for (const auto& inst : block.instructions) {
            if (!inst.call) {
                continue;
            }
            for (const auto& argument : inst.call->arguments) {
                if (argument.on_stack) {
                    outgoing = std::max(outgoing,
                                        static_cast<std::uint32_t>(argument.stack_offset + 8));
                }
            }
        }
    }
    layout.outgoing = static_cast<std::int32_t>((outgoing + 15U) & ~15U);
    cursor += layout.outgoing;
    cursor = (cursor + 15) - (cursor + 15) % 16;
    layout.frame_size = cursor;
    (void)options;
    return cursor;
}

} // namespace

Layout allocateGraphColoring(const Function& function, const LivenessResult& liveness,
                             const AllocationOptions& options, AllocationMetrics* metrics) {
    const std::size_t count = function.vregs.size();
    std::vector<std::vector<bool>> interference = buildInterference(function, liveness);
    const std::vector<bool> crosses_call = crossCallValues(function, liveness);
    std::set<std::uint32_t> spilled;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> moves;
    std::uint32_t original_moves = 0;
    for (const auto& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if ((inst.opcode != Opcode::Copy && inst.opcode != Opcode::Mov &&
                 inst.opcode != Opcode::Fmov) ||
                inst.defs.empty() || inst.operands.empty() ||
                inst.operands.front().kind != Operand::Kind::VReg) {
                continue;
            }
            ++original_moves;
            moves.emplace_back(inst.defs.front(), inst.operands.front().reg);
        }
    }

    Layout layout;
    layout.unit.assign(count, -1);
    layout.slot.assign(count, -1);
    layout.object.assign(function.frame.size(), 0);
    layout.saved.assign(options.gpr_units, 0);
    layout.allocator = "graph-coloring";
    std::uint32_t iterations = 0;
    std::uint32_t coalesced = 0;
    for (; iterations < std::max<std::uint32_t>(4, static_cast<std::uint32_t>(count + 1));
         ++iterations) {
        UnionFind union_find(count);
        std::map<std::uint32_t, std::uint32_t> degree;
        for (std::uint32_t id = 0; id < count; ++id) {
            if (!spilled.contains(id)) {
                degree[id] = static_cast<std::uint32_t>(std::count(interference.at(id).begin(),
                                                                   interference.at(id).end(), true));
            }
        }
        for (const auto& [def, use] : moves) {
            if (spilled.contains(def) || spilled.contains(use) || def >= count || use >= count ||
                interference.at(def).at(use)) {
                continue;
            }
            const VReg& a = function.vregs.at(def);
            const VReg& b = function.vregs.at(use);
            if (a.reg_class != b.reg_class || a.bundle != b.bundle) {
                continue;
            }
            const std::uint32_t left = union_find.find(def);
            const std::uint32_t right = union_find.find(use);
            const std::uint32_t colors = function.vregs.at(def).reg_class == RegClass::Gpr
                                             ? options.gpr_units
                                             : options.xmm_units;
            if (left != right && degree.at(left) + degree.at(right) < colors &&
                union_find.unite(def, use)) {
                degree[std::min(left, right)] = degree.at(left) + degree.at(right);
                degree.erase(std::max(left, right));
                ++coalesced;
            }
        }
        std::map<std::uint32_t, Group> groups;
        for (std::uint32_t id = 0; id < count; ++id) {
            if (spilled.contains(id)) {
                continue;
            }
            Group& group = groups[union_find.find(id)];
            if (group.members.empty()) {
                group.reg_class = function.vregs.at(id).reg_class;
                group.bundle = function.vregs.at(id).bundle;
            }
            group.members.push_back(id);
            group.cost += 1;
            if (id < crosses_call.size()) {
                group.crosses_call = group.crosses_call || crosses_call.at(id);
            }
            for (const LiveInterval& interval : liveness.intervals) {
                if (interval.vreg == id) {
                    group.cost += static_cast<std::uint32_t>(
                        std::max<std::int32_t>(1, interval.end - interval.start) / 4);
                }
            }
        }

        std::map<std::uint32_t, std::set<std::uint32_t>> adjacent;
        const auto add_edge = [&](const std::uint32_t left, const std::uint32_t right) {
            if (left == right) {
                return;
            }
            adjacent[left].insert(right);
            adjacent[right].insert(left);
        };
        for (const auto& [root, group] : groups) {
            adjacent.emplace(root, std::set<std::uint32_t>{});
            (void)group;
        }
        for (const auto& [left_root, left_group] : groups) {
            for (const auto& [right_root, right_group] : groups) {
                if (left_root >= right_root || left_group.reg_class != right_group.reg_class) {
                    continue;
                }
                bool conflict = false;
                for (const std::uint32_t left : left_group.members) {
                    for (const std::uint32_t right : right_group.members) {
                        if (interference.at(left).at(right)) {
                            conflict = true;
                        }
                    }
                }
                if (conflict) {
                    add_edge(left_root, right_root);
                }
            }
        }

        std::vector<std::uint32_t> stack;
        std::set<std::uint32_t> removed;
        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto& [root, group] : groups) {
                if (removed.contains(root) || adjacent.at(root).size() >=
                                                  (group.reg_class == RegClass::Gpr
                                                       ? options.gpr_units
                                                       : options.xmm_units)) {
                    continue;
                }
                for (const std::uint32_t peer : adjacent.at(root)) {
                    adjacent.at(peer).erase(root);
                }
                adjacent.at(root).clear();
                removed.insert(root);
                stack.push_back(root);
                changed = true;
            }
            if (!changed) {
                for (const auto& [root, group] : groups) {
                    if (removed.contains(root)) {
                        continue;
                    }
                    const bool move_related =
                        std::any_of(moves.begin(), moves.end(), [&](const auto& move) {
                            const std::uint32_t a = union_find.find(move.first);
                            const std::uint32_t b = union_find.find(move.second);
                            return a == root || b == root;
                        });
                    if (!move_related) {
                        continue;
                    }
                    for (const std::uint32_t peer : adjacent.at(root)) {
                        adjacent.at(peer).erase(root);
                    }
                    adjacent.at(root).clear();
                    removed.insert(root);
                    stack.push_back(root);
                    changed = true;
                    break;
                }
            }
            if (!changed) {
                std::uint32_t victim = UINT32_MAX;
                std::uint32_t cost = 0;
                for (const auto& [root, group] : groups) {
                    if (!removed.contains(root) &&
                        (victim == UINT32_MAX || group.cost > cost ||
                         (group.cost == cost && adjacent.at(root).size() >
                                                    adjacent.at(victim).size()))) {
                        victim = root;
                        cost = group.cost;
                    }
                }
                if (victim == UINT32_MAX) {
                    break;
                }
                spilled.insert(groups.at(victim).members.begin(), groups.at(victim).members.end());
                for (const std::uint32_t peer : adjacent.at(victim)) {
                    adjacent.at(peer).erase(victim);
                }
                adjacent.at(victim).clear();
                removed.insert(victim);
                changed = true;
            }
        }

        std::vector<bool> occupied(options.gpr_units + options.xmm_units, false);
        std::fill(layout.unit.begin(), layout.unit.end(), -1);
        std::fill(layout.slot.begin(), layout.slot.end(), -1);
        bool failed = false;
        while (!stack.empty()) {
            const std::uint32_t root = stack.back();
            stack.pop_back();
            const Group& group = groups.at(root);
            const bool xmm = group.reg_class == RegClass::Xmm;
            if (xmm && group.crosses_call) {
                for (const std::uint32_t id : group.members) {
                    spilled.insert(id);
                }
                failed = true;
                continue;
            }
            const std::uint32_t base = xmm ? options.gpr_units : 0;
            const std::uint32_t colors = xmm ? options.xmm_units : options.gpr_units;
            std::uint32_t chosen = UINT32_MAX;
            for (std::uint32_t color = 0; color < colors; ++color) {
                if (!occupied.at(base + color)) {
                    chosen = base + color;
                    break;
                }
            }
            if (chosen == UINT32_MAX) {
                for (const std::uint32_t id : group.members) {
                    spilled.insert(id);
                }
                failed = true;
                continue;
            }
            occupied.at(chosen) = true;
            for (const std::uint32_t id : group.members) {
                layout.unit.at(id) = static_cast<std::int16_t>(chosen);
            }
        }
        if (!failed) {
            break;
        }
    }

    if (iterations > std::max<std::uint32_t>(4, static_cast<std::uint32_t>(count + 1))) {
        fail("graph coloring did not converge");
    }
    std::fill(layout.slot.begin(), layout.slot.end(), -1);
    for (const std::uint32_t id : spilled) {
        if (id < count) {
            layout.unit.at(id) = -1;
            layout.slot.at(id) = 0;
        }
    }
    finishFrame(function, options, layout.slot, layout);
    layout.spills = static_cast<std::uint32_t>(spilled.size());
    layout.moves = original_moves > coalesced ? original_moves - coalesced : 0;
    layout.iterations = iterations + 1;
    if (metrics != nullptr) {
        *metrics = {layout.spills, layout.moves, layout.iterations};
    }
    return layout;
}

} // namespace langc::backend
