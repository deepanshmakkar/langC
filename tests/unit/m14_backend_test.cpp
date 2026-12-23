#include <langc/backend/layout.h>
#include <langc/backend/machine_ir.h>
#include <langc/backend/regalloc.h>
#include <langc/backend/x86_64.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace langc::backend;
using namespace langc::machine;

Operand immediate(std::int64_t value) {
    return {Operand::Kind::Immediate, 0, value};
}

Operand vreg(std::uint32_t id) {
    return {Operand::Kind::VReg, id};
}

Function pressure() {
    Function function;
    function.name = "pressure";
    function.result_type = "i32";
    function.vregs = {{0, RegClass::Gpr, Width::B32, 0},
                      {1, RegClass::Gpr, Width::B32, 0},
                      {2, RegClass::Gpr, Width::B32, 0}};
    Block block(0);
    const std::vector<std::int64_t> values = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    for (std::uint32_t id = 0; id < 12; ++id) {
        Instruction inst{id % 2 == 0 ? Opcode::Mov : Opcode::Add,
                         {id % 3},
                         id % 2 == 0 ? std::vector<Operand>{immediate(values.at(id))}
                                     : std::vector<Operand>{vreg((id + 2) % 3), vreg(id % 3)}};
        inst.width = Width::B32;
        block.instructions.push_back(inst);
    }
    block.terminator = {Terminator::Kind::Return, 0, 0, 0, vreg(2)};
    function.blocks = {block};
    return function;
}

Function callReturn() {
    Function function;
    function.name = "call_return";
    function.result_type = "i32";
    function.vregs = {{0, RegClass::Gpr, Width::B32, 0}};
    Block block(0);
    Instruction value{Opcode::Mov, {0}, {immediate(7)}};
    value.width = Width::B32;
    block.instructions.push_back(value);
    Instruction call{
        Opcode::Call, {}, {{Operand::Kind::Symbol, 0, 0, 0, 0, 0, Width::None, "external"}}};
    call.call = CallDesc{"external", {}, RegClass::Gpr, false, false, false, false};
    call.call_clobbers = 0xffff;
    block.instructions.push_back(call);
    block.terminator = {Terminator::Kind::Return, 0, 0, 0, vreg(0)};
    function.blocks = {block};
    return function;
}

Function copyChain() {
    Function function;
    function.name = "copies";
    function.result_type = "i32";
    function.vregs = {{0, RegClass::Gpr, Width::B32, 0},
                      {1, RegClass::Gpr, Width::B32, 0},
                      {2, RegClass::Gpr, Width::B32, 0}};
    Block block(0);
    Instruction first{Opcode::Mov, {0}, {immediate(7)}};
    first.width = Width::B32;
    Instruction copy{Opcode::Copy, {1}, {vreg(0)}};
    copy.width = Width::B32;
    Instruction output{Opcode::Mov, {2}, {vreg(1)}};
    output.width = Width::B32;
    block.instructions = {first, copy, output};
    block.terminator = {Terminator::Kind::Return, 0, 0, 0, vreg(2)};
    function.blocks = {block};
    return function;
}

Function branches() {
    Function function;
    function.name = "branches";
    function.result_type = "i32";
    function.vregs = {{0, RegClass::Gpr, Width::B32, 0},
                      {1, RegClass::Gpr, Width::B32, 0},
                      {2, RegClass::Gpr, Width::B32, 0},
                      {3, RegClass::Gpr, Width::B32, 0}};
    Block entry(0);
    Instruction condition{Opcode::Mov, {0}, {immediate(1)}};
    condition.width = Width::B32;
    entry.instructions.push_back(condition);
    entry.terminator = {Terminator::Kind::Branch, 1, 1, 2, vreg(0), Cond::Ne};
    entry.successors = {1, 2};
    Block left(1);
    Instruction left_value{Opcode::Mov, {1}, {immediate(20)}};
    left_value.width = Width::B32;
    left.instructions.push_back(left_value);
    left.terminator = {Terminator::Kind::Return, 0, 0, 0, vreg(1)};
    left.predecessors = {0};
    Block right(2);
    Instruction right_value{Opcode::Mov, {2}, {immediate(22)}};
    right_value.width = Width::B32;
    right.instructions.push_back(right_value);
    right.terminator = {Terminator::Kind::Return, 0, 0, 0, vreg(2)};
    right.predecessors = {0};
    function.blocks = {entry, left, right};
    return function;
}

Function diamond() {
    Function function;
    function.entry = 0;
    function.layout = Layout{};
    function.blocks.resize(4);
    function.blocks[0] = Block(0);
    function.blocks[0].successors = {1, 2};
    function.blocks[1] = Block(1);
    function.blocks[1].successors = {3};
    function.blocks[1].predecessors = {0};
    function.blocks[2] = Block(2);
    function.blocks[2].successors = {3};
    function.blocks[2].predecessors = {0};
    function.blocks[3] = Block(3);
    function.blocks[3].predecessors = {1, 2};
    return function;
}

Function loop() {
    Function function;
    function.entry = 0;
    function.layout = Layout{};
    function.blocks.resize(3);
    function.blocks[0] = Block(0);
    function.blocks[0].successors = {1};
    function.blocks[1] = Block(1);
    function.blocks[1].successors = {2};
    function.blocks[1].predecessors = {0, 2};
    function.blocks[2] = Block(2);
    function.blocks[2].successors = {1};
    function.blocks[2].predecessors = {1};
    return function;
}

Function irreducible() {
    Function function;
    function.entry = 0;
    function.layout = Layout{};
    function.blocks.resize(3);
    function.blocks[0] = Block(0);
    function.blocks[0].successors = {1, 2};
    function.blocks[1] = Block(1);
    function.blocks[1].successors = {2};
    function.blocks[1].predecessors = {0, 2};
    function.blocks[2] = Block(2);
    function.blocks[2].successors = {1};
    function.blocks[2].predecessors = {0, 1};
    return function;
}

void allocate(Function& function, const AllocatorKind kind) {
    const LivenessResult liveness = computeLiveness(function);
    Layout layout = kind == AllocatorKind::GraphColoring ? allocateGraphColoring(function, liveness)
                                                         : allocateLinearScan(function, liveness);
    function.layout = layout;
    verifyAllocation(function, liveness, kind);
}

} // namespace

int main() {
    auto loaded = pressure();
    allocate(loaded, AllocatorKind::LinearScan);
    auto colored = pressure();
    allocate(colored, AllocatorKind::GraphColoring);
    assert(loaded.layout.has_value() && colored.layout.has_value());
    assert(loaded.layout->spills == static_cast<std::uint32_t>(std::count_if(
                                        loaded.layout->slot.begin(), loaded.layout->slot.end(),
                                        [](const std::int32_t slot) { return slot >= 0; })));
    assert(colored.layout->spills == static_cast<std::uint32_t>(std::count_if(
                                         colored.layout->slot.begin(), colored.layout->slot.end(),
                                         [](const std::int32_t slot) { return slot >= 0; })));

    auto ret_value = callReturn();
    const LivenessResult call_liveness = computeLiveness(ret_value);
    assert(call_liveness.live_after.at(1).count(0) == 1);
    for (const AllocatorKind kind : {AllocatorKind::LinearScan, AllocatorKind::GraphColoring}) {
        auto function = callReturn();
        allocate(function, kind);
        assert(function.layout.has_value());
        assert(function.layout->unit.at(0) >= 0 ||
               (function.layout->slot.at(0) >= 0 && function.layout->unit.at(0) < 0));
    }

    auto copies = copyChain();
    allocate(copies, AllocatorKind::GraphColoring);
    assert(copies.layout.has_value());
    assert(copies.layout->unit.at(0) == copies.layout->unit.at(1));
    assert(copies.layout->spills == 0);

    auto cfg = branches();
    allocate(cfg, AllocatorKind::LinearScan);
    layoutBlocks(cfg);
    assert(cfg.layout.has_value());
    const auto first = cfg.layout->block_order;
    layoutBlocks(cfg);
    const auto second = cfg.layout->block_order;
    assert(first == second);
    assert(first.front() == 0);
    const std::string summary = branchSimplificationText(cfg);
    assert(summary.find("fallthrough-true") != std::string::npos);
    assert(summary.find("invert=e") != std::string::npos);
    langc::machine::Program program;
    program.functions.push_back(cfg);
    verify(program);
    const std::string assembly = emitAssembly(program, false);
    assert(assembly.find("je .Lbranches_b2") != std::string::npos);
    assert(assembly.find("jmp .Lbranches_b1") == std::string::npos);

    auto rpo_diamond = diamond();
    layoutBlocks(rpo_diamond);
    assert(rpo_diamond.layout.has_value());
    assert((rpo_diamond.layout->block_order == std::vector<std::uint32_t>{0, 1, 2, 3}));
    auto rpo_loop = loop();
    layoutBlocks(rpo_loop);
    assert(rpo_loop.layout.has_value());
    const auto loop_order = rpo_loop.layout->block_order;
    assert(loop_order.front() == 0);
    assert(std::find(loop_order.begin(), loop_order.end(), 1) <
           std::find(loop_order.begin(), loop_order.end(), 2));
    auto rpo_irreducible = irreducible();
    layoutBlocks(rpo_irreducible);
    assert(rpo_irreducible.layout.has_value());
    const auto irreducible_order = rpo_irreducible.layout->block_order;
    assert(irreducible_order.front() == 0);
    assert(irreducible_order.size() == 3);
    layoutBlocks(rpo_irreducible);
    assert(irreducible_order == rpo_irreducible.layout->block_order);
    return 0;
}
