#include "langc/backend/machine_ir.h"
#include "langc/backend/regalloc.h"
#include "langc/backend/schedule.h"

#include <cassert>
#include <cstdint>
#include <string>

using namespace langc::backend;
namespace machine = langc::machine;

namespace {

machine::Function sample() {
    machine::Function function;
    function.name = "pressure";
    function.result_type = "i32";
    for (std::uint32_t id = 0; id < 12; ++id) {
        function.vregs.push_back({id, machine::RegClass::Gpr, machine::Width::B32});
    }
    machine::Block block(0);
    const auto v = [](std::uint32_t id) {
        return machine::Operand{machine::Operand::Kind::VReg, id, 0, 0, 0, 0, machine::Width::B32};
    };
    const auto imm = [](std::int64_t value) {
        return machine::Operand{machine::Operand::Kind::Immediate, 0, value};
    };
    for (std::uint32_t id = 0; id < 6; ++id) {
        machine::Instruction inst{machine::Opcode::Mov, {id}, {imm(id + 1)}};
        inst.width = machine::Width::B32;
        block.instructions.push_back(inst);
    }
    std::uint32_t result = 6;
    const auto add = [&](std::uint32_t left, std::uint32_t right) {
        const std::uint32_t destination = result + 1;
        machine::Instruction inst{machine::Opcode::Add, {destination}, {v(left), v(right)}};
        inst.width = machine::Width::B32;
        block.instructions.push_back(inst);
        result = destination;
    };
    add(4, 5);
    add(result, 2);
    add(result, 3);
    add(result, 0);
    add(result, 1);
    block.terminator = {machine::Terminator::Kind::Return, 0, 0, 0, v(result)};
    block.successors.clear();
    function.blocks.push_back(block);
    return function;
}

} // namespace

int main() {
    auto function = sample();
    machine::verify(function);
    machine::Program program;
    program.functions.push_back(function);
    schedule(program, {true});
    function = program.functions.front();
    const auto liveness = computeLiveness(function);
    assert(!liveness.intervals.empty());
    bool distinct = false;
    for (const auto& interval : liveness.intervals) {
        if (interval.start != interval.end) {
            distinct = true;
        }
    }
    assert(distinct);
    const auto layout = allocateLinearScan(function, liveness);
    function.layout = layout;
    verifyAllocation(function, liveness);
    assert(layout.frame_size > 0 && layout.frame_size % 16 == 0);
    std::uint32_t allocated = 0;
    std::uint32_t spilled = 0;
    for (const auto unit : layout.unit) {
        allocated += unit >= 0 ? 1U : 0U;
        spilled += unit < 0 ? 1U : 0U;
    }
    assert(allocated > 0 && spilled > 0);
    const std::string report = allocationReport(function, liveness);
    assert(report.find("unit=") != std::string::npos);
    assert(report.find("slot=") != std::string::npos);
    const std::string dag = scheduleDagText(function);
    assert(dag.find("latency=") != std::string::npos);
    assert(dag.find("height=") == std::string::npos);
    return 0;
}
