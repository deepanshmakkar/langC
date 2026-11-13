#include "langc/ssa/ssa.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <stdexcept>

int main() {
    using langc::sema::TypeKind;
    using langc::ssa::SsaBlock;
    using langc::ssa::SsaFunction;
    using langc::ssa::SsaInst;
    using langc::ssa::SsaProgram;
    using langc::ssa::SsaTerminator;

    SsaProgram program;
    program.functions.emplace_back();
    SsaFunction& function = program.functions.back();
    function.name = "invalid";
    function.result = TypeKind::I32;
    function.values = {TypeKind::I32, TypeKind::I32};
    function.blocks.emplace_back();
    SsaBlock& block = function.blocks.back();
    block.id = 0;
    block.instructions.emplace_back();
    SsaInst& instruction = block.instructions.back();
    instruction.kind = SsaInst::Kind::Binary;
    instruction.dest = 1;
    instruction.type = TypeKind::I32;
    instruction.binary_op = langc::sema::HirExpr::BinaryOp::Add;
    instruction.lhs = 0; // value 0 is never defined
    instruction.rhs = 0;
    block.terminator.kind = SsaTerminator::Kind::Return;
    block.terminator.has_value = true;
    block.terminator.value = 1;

    bool rejected = false;
    try {
        langc::ssa::verify(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // The entry block id must be in range.
    SsaProgram entry_program;
    entry_program.functions.emplace_back();
    SsaFunction& entry_function = entry_program.functions.back();
    entry_function.name = "entry_out_of_range";
    entry_function.result = TypeKind::I32;
    entry_function.values = {TypeKind::I32};
    entry_function.blocks.emplace_back();
    entry_function.blocks[0].id = 0;
    entry_function.blocks[0].terminator.kind = SsaTerminator::Kind::Return;
    entry_function.blocks[0].terminator.has_value = true;
    entry_function.blocks[0].terminator.value = 0;
    entry_function.entry = 1;
    rejected = false;
    try {
        langc::ssa::verify(entry_program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // A phi input must be defined and dominate its predecessor.
    SsaProgram phi_program;
    phi_program.functions.emplace_back();
    SsaFunction& phi_function = phi_program.functions.back();
    phi_function.name = "phi_undefined";
    phi_function.result = TypeKind::I32;
    phi_function.values = {TypeKind::I32, TypeKind::I32};
    phi_function.blocks.resize(2);
    phi_function.blocks[0].id = 0;
    phi_function.blocks[0].terminator.kind = SsaTerminator::Kind::Jump;
    phi_function.blocks[0].terminator.target = 1;
    phi_function.blocks[1].id = 1;
    phi_function.blocks[1].predecessors = {0};
    phi_function.blocks[1].phis.push_back(langc::ssa::SsaPhi{0, TypeKind::I32, {{0, 1}}});
    phi_function.blocks[1].terminator.kind = SsaTerminator::Kind::Return;
    phi_function.blocks[1].terminator.has_value = true;
    phi_function.blocks[1].terminator.value = 0;
    rejected = false;
    try {
        langc::ssa::verify(phi_program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // A phi value id must be in range.
    SsaProgram phi_range_program;
    phi_range_program.functions.emplace_back();
    SsaFunction& phi_range_function = phi_range_program.functions.back();
    phi_range_function.name = "phi_out_of_range";
    phi_range_function.result = TypeKind::I32;
    phi_range_function.values = {TypeKind::I32};
    phi_range_function.blocks.resize(2);
    phi_range_function.blocks[0].id = 0;
    phi_range_function.blocks[0].terminator.kind = SsaTerminator::Kind::Jump;
    phi_range_function.blocks[0].terminator.target = 1;
    phi_range_function.blocks[1].id = 1;
    phi_range_function.blocks[1].predecessors = {0};
    phi_range_function.blocks[1].phis.push_back(langc::ssa::SsaPhi{0, TypeKind::I32, {{0, 99}}});
    phi_range_function.blocks[1].terminator.kind = SsaTerminator::Kind::Return;
    phi_range_function.blocks[1].terminator.has_value = true;
    phi_range_function.blocks[1].terminator.value = 0;
    rejected = false;
    try {
        langc::ssa::verify(phi_range_program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // An instruction may not use a value defined later in the same block.
    SsaProgram order_program;
    order_program.functions.emplace_back();
    SsaFunction& order_function = order_program.functions.back();
    order_function.name = "use_before_def";
    order_function.result = TypeKind::I32;
    order_function.values = {TypeKind::I32};
    order_function.blocks.emplace_back();
    order_function.blocks[0].id = 0;
    order_function.blocks[0].instructions.emplace_back();
    SsaInst& order_inst = order_function.blocks[0].instructions.back();
    order_inst.kind = SsaInst::Kind::Unary;
    order_inst.dest = 0;
    order_inst.type = TypeKind::I32;
    order_inst.lhs = 0;
    order_function.blocks[0].terminator.kind = SsaTerminator::Kind::Return;
    order_function.blocks[0].terminator.has_value = true;
    order_function.blocks[0].terminator.value = 0;
    rejected = false;
    try {
        langc::ssa::verify(order_program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // Undefined uses in an unreachable block are still rejected.
    SsaProgram unreachable_program;
    unreachable_program.functions.emplace_back();
    SsaFunction& unreachable_function = unreachable_program.functions.back();
    unreachable_function.name = "unreachable_undefined";
    unreachable_function.result = TypeKind::Unit;
    unreachable_function.values = {TypeKind::I32, TypeKind::I32};
    unreachable_function.blocks.resize(2);
    unreachable_function.blocks[0].id = 0;
    unreachable_function.blocks[0].terminator.kind = SsaTerminator::Kind::Return;
    unreachable_function.blocks[1].id = 1;
    unreachable_function.blocks[1].instructions.emplace_back();
    SsaInst& unreachable_inst = unreachable_function.blocks[1].instructions.back();
    unreachable_inst.kind = SsaInst::Kind::Binary;
    unreachable_inst.dest = 1;
    unreachable_inst.type = TypeKind::I32;
    unreachable_inst.lhs = 0;
    unreachable_inst.rhs = 0;
    unreachable_function.blocks[1].terminator.kind = SsaTerminator::Kind::Unreachable;
    rejected = false;
    try {
        langc::ssa::verify(unreachable_program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
    return 0;
}
