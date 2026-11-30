#include "langc/backend/schedule.h"

#include <algorithm>
#include <cstdint>
#include <limits>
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

std::vector<std::uint32_t> usedVRegs(const Instruction& inst) {
    std::vector<std::uint32_t> result;
    for (const Operand& operand : inst.operands) {
        if (operand.kind == Operand::Kind::VReg || operand.kind == Operand::Kind::Memory) {
            result.push_back(operand.kind == Operand::Kind::Memory ? operand.base : operand.reg);
        }
    }
    return result;
}

std::uint32_t latencyOf(const Instruction& inst) {
    const auto latency = descriptor(inst.opcode).latency;
    return latency == 0xFFFFU ? 10U : latency;
}

bool isBarrier(const Instruction& inst) {
    const Descriptor& desc = descriptor(inst.opcode);
    return inst.opcode == Opcode::Param || inst.opcode == Opcode::Call || desc.may_trap ||
           desc.reads_memory || desc.writes_memory || desc.reads_flags || desc.writes_flags ||
           desc.fixed_uses != 0 || desc.fixed_defs != 0 || desc.early_clobber;
}

void scheduleBlock(Block& block) {
    const std::size_t count = block.instructions.size();
    const std::size_t none = std::numeric_limits<std::size_t>::max();
    std::vector<std::vector<std::size_t>> successors(count);
    std::vector<std::size_t> indegree(count, 0);
    std::vector<std::size_t> last_writer;
    std::size_t last_barrier = none;
    const auto add_edge = [&](std::size_t from, std::size_t to) {
        if (from == none || from == to) {
            return;
        }
        auto& edges = successors.at(from);
        if (std::find(edges.begin(), edges.end(), to) == edges.end()) {
            edges.push_back(to);
            ++indegree.at(to);
        }
    };
    const auto vreg_count = [&]() {
        std::uint32_t maximum = 0;
        for (const auto& inst : block.instructions) {
            for (std::uint32_t reg : inst.defs) {
                maximum = std::max(maximum, reg);
            }
            for (std::uint32_t reg : usedVRegs(inst)) {
                maximum = std::max(maximum, reg);
            }
        }
        return static_cast<std::size_t>(maximum) + 1;
    }();
    last_writer.assign(vreg_count, none);
    std::vector<std::uint32_t> height(count, 0);
    for (std::size_t index = 0; index < count; ++index) {
        const Instruction& inst = block.instructions.at(index);
        for (std::uint32_t reg : inst.defs) {
            if (reg < vreg_count) {
                add_edge(last_writer.at(reg), index);
            }
        }
        for (std::uint32_t reg : usedVRegs(inst)) {
            if (reg < vreg_count) {
                add_edge(last_writer.at(reg), index);
            }
        }
        if (isBarrier(inst)) {
            add_edge(last_barrier, index);
            last_barrier = index;
        }
        for (std::uint32_t reg : inst.defs) {
            if (reg < vreg_count) {
                last_writer.at(reg) = index;
            }
        }
        height.at(index) = latencyOf(inst);
    }
    for (std::size_t index = count; index-- > 0;) {
        for (std::size_t next : successors.at(index)) {
            height.at(index) = std::max(height.at(index), latencyOf(block.instructions.at(index)) +
                                                             height.at(next));
        }
    }
    std::vector<std::size_t> ready;
    for (std::size_t index = 0; index < count; ++index) {
        if (indegree.at(index) == 0) {
            ready.push_back(index);
        }
    }
    std::vector<Instruction> scheduled;
    scheduled.reserve(count);
    while (!ready.empty()) {
        const auto best = std::min_element(ready.begin(), ready.end(), [&](std::size_t left,
                                                                           std::size_t right) {
            if (height.at(left) != height.at(right)) {
                return height.at(left) > height.at(right);
            }
            return left < right;
        });
        const std::size_t index = *best;
        ready.erase(best);
        scheduled.push_back(std::move(block.instructions.at(index)));
        for (std::size_t next : successors.at(index)) {
            if (--indegree.at(next) == 0) {
                ready.push_back(next);
            }
        }
    }
    if (scheduled.size() != count) {
        fail("scheduler found a dependency cycle");
    }
    block.instructions = std::move(scheduled);
}

} // namespace

void schedule(Program& program, const ScheduleOptions& options) {
    if (!options.enabled) {
        return;
    }
    for (Function& function : program.functions) {
        for (Block& block : function.blocks) {
            scheduleBlock(block);
        }
    }
}

std::string scheduleDagText(const Function& function) {
    std::string text = "scheduler-dag\n";
    for (const Block& block : function.blocks) {
        text += "block " + std::to_string(block.id) + "\n";
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const Instruction& inst = block.instructions.at(index);
            text += descriptor(inst.opcode).name;
            text += " latency=" + std::to_string(latencyOf(inst));
            if (inst.defs.empty()) {
                text += " defs=-";
            } else {
                text += " defs=v" + std::to_string(inst.defs.front());
            }
            text += "\n";
        }
    }
    return text;
}

} // namespace langc::backend
