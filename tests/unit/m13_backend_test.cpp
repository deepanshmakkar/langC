#include "langc/backend/machine_ir.h"
#include "langc/backend/regalloc.h"
#include "langc/backend/schedule.h"
#include "langc/backend/x86_64.h"
#include "langc/ssa/typed_ir.h"

#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>

using namespace langc;
using namespace langc::backend;
namespace typed = langc::typed_ssa;

namespace {

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::uint32_t value(typed::Function& function, const typed::TypePtr& type) {
    const auto id = static_cast<std::uint32_t>(function.values.size());
    function.values.push_back(type);
    return id;
}

typed::Instruction constant(const std::uint32_t result, const typed::TypePtr& type,
                            std::uint64_t immediate) {
    typed::Instruction inst;
    inst.opcode = typed::Opcode::Iconst;
    inst.results = {result};
    inst.type = type;
    inst.immediate = immediate;
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
typed::Instruction add(const std::uint32_t result, const std::uint32_t left,
                       const std::uint32_t right, const typed::TypePtr& type) {
    typed::Instruction inst;
    inst.opcode = typed::Opcode::IaddWrap;
    inst.results = {result};
    inst.operands = {left, right};
    inst.type = type;
    return inst;
}

typed::Program loopProgram() {
    typed::Function function;
    function.name = "loop_sum";
    function.result = typed::scalar(typed::Type::Kind::I32);
    function.signature = typed::function_type({*function.result}, *function.result);
    function.blocks.resize(4);
    for (std::uint32_t id = 0; id < function.blocks.size(); ++id) {
        function.blocks.at(id).id = id;
    }
    auto& n = function.parameters.emplace_back();
    n.value = value(function, function.result);
    n.source_index = 0;

    const auto i0 = value(function, function.result);
    const auto sum0 = value(function, function.result);
    function.blocks.at(0).instructions.push_back(constant(i0, function.result, 0));
    function.blocks.at(0).instructions.push_back(constant(sum0, function.result, 0));
    function.blocks.at(0).terminator.kind = typed::TerminatorKind::Br;
    function.blocks.at(0).terminator.target = 1;

    const auto i_phi = value(function, function.result);
    const auto sum_phi = value(function, function.result);
    const auto one = value(function, function.result);
    const auto i_next = value(function, function.result);
    const auto sum_next = value(function, function.result);
    typed::Phi i;
    i.dest = i_phi;
    i.type = function.result;
    i.incoming = {{0, i0}, {2, i_next}};
    typed::Phi sum;
    sum.dest = sum_phi;
    sum.type = function.result;
    sum.incoming = {{0, sum0}, {2, sum_next}};
    function.blocks.at(1).phis = {std::move(i), std::move(sum)};
    function.blocks.at(1).instructions.push_back(constant(one, function.result, 1));
    const auto condition = value(function, typed::scalar(typed::Type::Kind::Bool));
    typed::Instruction compare;
    compare.opcode = typed::Opcode::Icmp;
    compare.results = {condition};
    compare.operands = {i_phi, n.value};
    compare.type = typed::scalar(typed::Type::Kind::Bool);
    compare.predicate = typed::Predicate::Slt;
    function.blocks.at(1).instructions.push_back(std::move(compare));
    function.blocks.at(1).terminator.kind = typed::TerminatorKind::CondBr;
    function.blocks.at(1).terminator.condition = condition;
    function.blocks.at(1).terminator.true_target = 2;
    function.blocks.at(1).terminator.false_target = 3;

    function.blocks.at(2).instructions.push_back(add(i_next, i_phi, one, function.result));
    function.blocks.at(2).instructions.push_back(add(sum_next, sum_phi, i_phi, function.result));
    function.blocks.at(2).terminator.kind = typed::TerminatorKind::Br;
    function.blocks.at(2).terminator.target = 1;

    function.blocks.at(3).terminator.kind = typed::TerminatorKind::Ret;
    function.blocks.at(3).terminator.value = sum_phi;

    typed::Program program;
    program.functions.push_back(std::move(function));
    typed::verify(program);
    return program;
}

void scheduleVariant(const typed::Program& typed, const bool enabled, std::string& assembly_out,
                     bool& frame_out) {
    auto program = select(typed);
    machine::verify(program);
    schedule(program, {enabled});
    for (auto& function : program.functions) {
        const auto liveness = computeLiveness(function);
        function.layout = allocateLinearScan(function, liveness);
        verifyAllocation(function, liveness);
        assert(function.layout.has_value());
        frame_out = frame_out || function.layout->frame_size > 0;
    }
    assembly_out = emitAssembly(program, false);
    if (assembly_out.find(".Lloop_sum_b1:") == std::string::npos ||
        assembly_out.find(".Lloop_sum_b2:") == std::string::npos ||
        assembly_out.find("jmp .Lloop_sum_b1") == std::string::npos) {
        fail("loop back edge was not emitted");
    }
}

} // namespace

// NOLINTNEXTLINE(bugprone-exception-escape)
int main() {
    const auto typed = loopProgram();
    std::string scheduled;
    std::string unscheduled;
    bool scheduled_frame = false;
    bool unscheduled_frame = false;
    scheduleVariant(typed, true, scheduled, scheduled_frame);
    scheduleVariant(typed, false, unscheduled, unscheduled_frame);
    if (!scheduled_frame || !unscheduled_frame) {
        fail("loop allocation produced no frame");
    }
    return 0;
}
