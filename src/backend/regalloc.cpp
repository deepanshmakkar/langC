#include "langc/backend/regalloc.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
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

struct Range {
    std::int32_t start = 0;
    std::int32_t end = 0;
};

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

void addVReg(std::set<std::uint32_t>& set, const Operand& operand) {
    if (operand.kind == Operand::Kind::VReg) {
        set.insert(operand.reg);
    } else if (operand.kind == Operand::Kind::Memory) {
        set.insert(operand.base);
    }
}

void rangeUse(std::vector<std::vector<Range>>& ranges, const std::uint32_t reg,
              const std::int32_t start, const std::int32_t end) {
    if (reg < ranges.size() && start < end) {
        ranges.at(reg).push_back(Range{start, end});
    }
}

} // namespace

LivenessResult computeLiveness(const Function& function) {
    const std::size_t count = function.blocks.size();
    std::map<std::uint32_t, std::size_t> block_index;
    for (std::size_t index = 0; index < count; ++index) {
        block_index.emplace(function.blocks.at(index).id, index);
    }
    std::vector<std::set<std::uint32_t>> defs(count);
    std::vector<std::set<std::uint32_t>> uses(count);
    std::vector<bool> has_call(count, false);
    std::vector<std::int32_t> call_positions;
    std::vector<std::vector<Range>> ranges(function.vregs.size());
    std::int32_t cursor = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const Block& block = function.blocks.at(index);
        for (const Instruction& inst : block.instructions) {
            const std::int32_t position = cursor++;
            for (const std::uint32_t reg : inst.defs) {
                defs.at(index).insert(reg);
                rangeUse(ranges, reg, position, position + 1);
            }
            for (const Operand& operand : inst.operands) {
                const bool is_use = operand.kind == Operand::Kind::VReg ||
                                    operand.kind == Operand::Kind::Memory;
                const std::uint32_t reg =
                    operand.kind == Operand::Kind::Memory ? operand.base : operand.reg;
                if (is_use) {
                    addVReg(uses.at(index), operand);
                    rangeUse(ranges, reg, position, position + 1);
                }
            }
            if (inst.opcode == Opcode::Call) {
                has_call.at(index) = true;
                call_positions.push_back(position);
            }
        }
        if (block.terminator.kind == Terminator::Kind::Return ||
            block.terminator.kind == Terminator::Kind::Branch) {
            addVReg(uses.at(index), block.terminator.value);
            if (block.terminator.value.kind == Operand::Kind::VReg && cursor > 0) {
                rangeUse(ranges, block.terminator.value.reg, cursor - 1, cursor);
            }
        }
    }

    std::vector<std::set<std::uint32_t>> live_in(count);
    std::vector<std::set<std::uint32_t>> live_out(count);
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t index = count; index-- > 0;) {
            std::set<std::uint32_t> out;
            for (const std::uint32_t successor : function.blocks.at(index).successors) {
                const auto found = block_index.find(successor);
                if (found != block_index.end()) {
                    for (const std::uint32_t reg : live_in.at(found->second)) {
                        out.insert(reg);
                    }
                }
            }
            for (const std::uint32_t reg : defs.at(index)) {
                out.erase(reg);
            }
            std::set<std::uint32_t> in = uses.at(index);
            in.insert(out.begin(), out.end());
            for (const std::uint32_t reg : defs.at(index)) {
                in.erase(reg);
            }
            if (in != live_in.at(index) || out != live_out.at(index)) {
                live_in.at(index) = std::move(in);
                live_out.at(index) = std::move(out);
                changed = true;
            }
        }
    }

    LivenessResult result;
    result.live_in = live_in;
    result.live_out = live_out;
    std::int32_t instruction_count = 0;
    for (const Block& block : function.blocks) {
        instruction_count += static_cast<std::int32_t>(block.instructions.size());
    }
    result.live_after.assign(static_cast<std::size_t>(std::max<std::int32_t>(instruction_count, 0)),
                             {});
    std::int32_t instruction_position = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const Block& block = function.blocks.at(index);
        std::set<std::uint32_t> live = live_out.at(index);
        if (block.terminator.kind == Terminator::Kind::Return ||
            block.terminator.kind == Terminator::Kind::Branch) {
            addVReg(live, block.terminator.value);
        }
        for (std::size_t instruction = block.instructions.size(); instruction-- > 0;) {
            const std::int32_t position = instruction_position +
                                          static_cast<std::int32_t>(instruction);
            result.live_after.at(static_cast<std::size_t>(position)) = live;
            for (const std::uint32_t value : live) {
                rangeUse(ranges, value, position, position + 1);
            }
            for (const std::uint32_t def : block.instructions.at(instruction).defs) {
                live.erase(def);
            }
            for (const Operand& operand : block.instructions.at(instruction).operands) {
                addVReg(live, operand);
            }
        }
        instruction_position += static_cast<std::int32_t>(block.instructions.size());
    }
    for (const VReg& reg : function.vregs) {
        auto& pieces = ranges.at(reg.id);
        if (pieces.empty()) {
            continue;
        }
        std::sort(pieces.begin(), pieces.end(), [](const Range& left, const Range& right) {
            return left.start < right.start;
        });
        LiveInterval interval;
        interval.vreg = reg.id;
        interval.start = pieces.front().start;
        interval.end = pieces.back().end;
        for (const std::int32_t position : call_positions) {
            if (interval.start <= position && position < interval.end) {
                interval.crosses_call = true;
            }
        }
        result.intervals.push_back(interval);
    }
    return result;
}

Layout allocateLinearScan(const Function& function, const LivenessResult& liveness,
                          const AllocationOptions& options, AllocationMetrics* metrics) {
    Layout layout;
    layout.unit.assign(function.vregs.size(), -1);
    layout.slot.assign(function.vregs.size(), -1);
    layout.object.assign(function.frame.size(), 0);
    layout.saved.assign(options.gpr_units, 0);
    const std::uint32_t total_units = options.gpr_units + options.xmm_units;
    std::vector<std::int16_t> active(function.vregs.size(), -1);
    std::vector<bool> occupied(total_units, false);
    std::vector<std::size_t> order(liveness.intervals.size());
    for (std::size_t index = 0; index < order.size(); ++index) {
        order.at(index) = index;
    }
    std::sort(order.begin(), order.end(), [&](const std::size_t left, const std::size_t right) {
        return liveness.intervals.at(left).start < liveness.intervals.at(right).start;
    });
    std::int32_t spill_cursor = 0;
    for (const std::size_t index : order) {
        const LiveInterval& interval = liveness.intervals.at(index);
        for (std::size_t other = 0; other < active.size(); ++other) {
            if (active.at(other) < 0 || other >= liveness.intervals.size()) {
                continue;
            }
            const auto found = std::find_if(
                liveness.intervals.begin(), liveness.intervals.end(),
                [&](const LiveInterval& candidate) { return candidate.vreg == other; });
            if (found != liveness.intervals.end() && found->end <= interval.start) {
                occupied.at(static_cast<std::size_t>(active.at(other))) = false;
                active.at(other) = -1;
            }
        }
        const VReg& vreg = function.vregs.at(interval.vreg);
        const bool xmm = vreg.reg_class == RegClass::Xmm;
        // GPR units are callee-saved; XMM2-XMM15 are caller-saved, so a live FP value across a
        // call must use its spill home instead.
        if (!(xmm && interval.crosses_call)) {
            const std::uint32_t base = xmm ? options.gpr_units : 0;
            const std::uint32_t count = xmm ? options.xmm_units : options.gpr_units;
            for (std::uint32_t unit = 0; unit < count; ++unit) {
                if (!occupied.at(base + unit)) {
                    occupied.at(base + unit) = true;
                    active.at(interval.vreg) = static_cast<std::int16_t>(base + unit);
                    layout.unit.at(interval.vreg) = static_cast<std::int16_t>(base + unit);
                    break;
                }
            }
        }
        if (layout.unit.at(interval.vreg) < 0) {
            const std::uint32_t bytes = widthBytes(vreg.width);
            layout.slot.at(interval.vreg) = spill_cursor;
            spill_cursor += static_cast<std::int32_t>(std::max<std::uint32_t>(bytes, 1U));
        }
    }

    std::int32_t base = -8 * static_cast<std::int32_t>(function.vregs.size());
    for (std::size_t index = 0; index < function.frame.size(); ++index) {
        const auto size = static_cast<std::int64_t>(function.frame.at(index).size);
        base -= static_cast<std::int32_t>(std::max<std::int64_t>(16, (size + 15) - (size + 15) % 16));
        layout.object.at(index) = base;
    }
    const std::int32_t spill_base = std::max<std::int32_t>(48, -base);
    for (std::uint32_t id = 0; id < function.vregs.size(); ++id) {
        if (layout.slot.at(id) >= 0) {
            layout.slot.at(id) = spill_base + layout.slot.at(id);
        }
    }
    std::int32_t cursor = std::max<std::int32_t>(8, spill_base + spill_cursor);
    for (std::size_t unit = 0; unit < layout.saved.size(); ++unit) {
        layout.saved.at(unit) = cursor;
        cursor += 8;
    }
    // Keep allocator scratch homes below the pushed rbp/callee-saved register area.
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
    layout.spills = static_cast<std::uint32_t>(std::count_if(
        layout.slot.begin(), layout.slot.end(), [](const std::int32_t slot) { return slot >= 0; }));
    layout.moves = 0;
    layout.iterations = 1;
    if (metrics != nullptr) {
        *metrics = {layout.spills, layout.moves, layout.iterations};
    }
    return layout;
}

void verifyAllocation(const Function& function, const LivenessResult& liveness,
                      AllocatorKind kind) {
    if (!function.layout) {
        fail("allocation layout is missing");
    }
    const Layout& layout = *function.layout;
    if ((kind == AllocatorKind::GraphColoring && layout.allocator != "graph-coloring") ||
        (kind == AllocatorKind::LinearScan && layout.allocator != "linear-scan")) {
        fail("allocator kind does not match layout");
    }
    if (layout.frame_size % 16 != 0) {
        fail("allocated frame is not 16-byte aligned");
    }
    const std::size_t units = layout.unit.size();
    if (layout.slot.size() != units || layout.saved.empty() || layout.object.size() != function.frame.size()) {
        fail("allocation layout has inconsistent arrays");
    }
    for (const LiveInterval& interval : liveness.intervals) {
        if (interval.vreg >= units) {
            fail("allocation interval vreg out of range");
        }
        const std::int16_t unit = layout.unit.at(interval.vreg);
        const std::int32_t slot = layout.slot.at(interval.vreg);
        if (unit >= 0 && slot >= 0) {
            fail("allocated value has both a register and a spill slot");
        }
        if (slot >= layout.frame_size) {
            fail("spill slot is outside the frame");
        }
        if (unit >= 0 && interval.crosses_call &&
            function.vregs.at(interval.vreg).reg_class == RegClass::Xmm) {
            fail("caller-saved XMM unit crosses a call");
        }
    }
    std::size_t position = 0;
    for (const Block& block : function.blocks) {
        for (std::size_t instruction = 0; instruction < block.instructions.size(); ++instruction) {
            const std::size_t at = position + instruction;
            if (at >= liveness.live_after.size()) {
                fail("liveness does not cover all instructions");
            }
            const std::vector<std::uint32_t> defs = block.instructions.at(instruction).defs;
            for (const std::uint32_t def : defs) {
                if (def >= units) {
                    fail("allocated definition vreg out of range");
                }
                if (layout.unit.at(def) < 0) {
                    continue;
                }
                for (const std::uint32_t other : liveness.live_after.at(at)) {
                    if (other >= units || other == def) {
                        continue;
                    }
                    if (layout.unit.at(def) == layout.unit.at(other)) {
                        fail("allocated values interfere: v" + std::to_string(def) + " and v" +
                             std::to_string(other) + " share unit " +
                             std::to_string(layout.unit.at(def)) + " at " +
                             std::to_string(at));
                    }
                }
                for (const std::uint32_t other : defs) {
                    if (other != def && other < units &&
                        layout.unit.at(def) == layout.unit.at(other)) {
                        fail("allocated simultaneous definitions interfere");
                    }
                }
            }
        }
        position += block.instructions.size();
    }
    for (const std::int32_t saved : layout.saved) {
        if (saved <= 0 || saved >= layout.frame_size) {
            fail("callee-saved register home is outside the frame");
        }
    }
}

std::string allocationReport(const Function& function, const LivenessResult& liveness) {
    std::ostringstream out;
    out << "allocation\n";
    for (const auto& interval : liveness.intervals) {
        out << "v" << interval.vreg << ' ' << interval.start << '-' << interval.end;
        if (function.layout) {
            out << " unit=" << function.layout->unit.at(interval.vreg)
                << " slot=" << function.layout->slot.at(interval.vreg);
        }
        if (interval.crosses_call) {
            out << " call";
        }
        out << '\n';
    }
    if (function.layout) {
        out << "spills=" << function.layout->spills << " moves=" << function.layout->moves
            << " iterations=" << function.layout->iterations << " allocator="
            << function.layout->allocator << '\n';
    }
    return out.str();
}

} // namespace langc::backend
