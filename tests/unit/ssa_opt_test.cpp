#include "langc/ssa/opt.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>

namespace {

using langc::sema::HirExpr;
using langc::sema::TypeKind;
using langc::ssa::kNoValue;
using langc::ssa::SsaBlock;
using langc::ssa::SsaFunction;
using langc::ssa::SsaInst;
using langc::ssa::SsaPhi;
using langc::ssa::SsaProgram;
using langc::ssa::SsaTerminator;
namespace opt = langc::ssa::opt;

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
SsaInst constInt(const std::uint32_t dest, const std::int32_t value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstInt;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.integer = value;
    return inst;
}

SsaInst constBool(const std::uint32_t dest, const bool value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstBool;
    inst.dest = dest;
    inst.type = TypeKind::Bool;
    inst.boolean = value;
    return inst;
}

SsaInst binary(const std::uint32_t dest, const HirExpr::BinaryOp op, const std::uint32_t lhs,
               const std::uint32_t rhs, const TypeKind type = TypeKind::I32) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Binary;
    inst.dest = dest;
    inst.type = type;
    inst.binary_op = op;
    inst.lhs = lhs;
    inst.rhs = rhs;
    return inst;
}

SsaInst unary(const std::uint32_t dest, const std::uint32_t lhs) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Unary;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.unary_op = HirExpr::UnaryOp::Negate;
    inst.lhs = lhs;
    return inst;
}

SsaInst cast(const std::uint32_t dest, const std::uint32_t lhs, const TypeKind source,
             const TypeKind target) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Cast;
    inst.dest = dest;
    inst.type = target;
    inst.lhs = lhs;
    inst.cast_source = source;
    inst.cast_target = target;
    return inst;
}

SsaInst call(const std::uint32_t dest, const std::string& callee,
             const std::vector<std::uint32_t>& arguments = {}) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Call;
    inst.dest = dest;
    inst.type = dest == kNoValue ? TypeKind::Unit : TypeKind::I32;
    inst.callee = callee;
    inst.arguments = arguments;
    return inst;
}

SsaFunction function(const std::string& name, const std::vector<std::uint32_t>& parameters,
                     const TypeKind result, const std::size_t blocks = 1) {
    SsaFunction fn;
    fn.name = name;
    fn.result = result;
    fn.parameters = parameters;
    fn.entry = 0;
    for (std::size_t index = 0; index < blocks; ++index) {
        SsaBlock block;
        block.id = static_cast<std::uint32_t>(index);
        fn.blocks.push_back(block);
    }
    return fn;
}

void ret(SsaFunction& fn, const std::uint32_t block, const bool has_value,
         const std::uint32_t value = kNoValue) {
    SsaTerminator& terminator = fn.blocks[block].terminator;
    terminator.kind = SsaTerminator::Kind::Return;
    terminator.has_value = has_value;
    terminator.value = value;
}

void jump(SsaFunction& fn, const std::uint32_t block, const std::uint32_t target) {
    SsaTerminator& terminator = fn.blocks[block].terminator;
    terminator.kind = SsaTerminator::Kind::Jump;
    terminator.target = target;
}

void branch(SsaFunction& fn, const std::uint32_t block, const std::uint32_t condition,
            const std::uint32_t yes, const std::uint32_t no) {
    SsaTerminator& terminator = fn.blocks[block].terminator;
    terminator.kind = SsaTerminator::Kind::Branch;
    terminator.condition = condition;
    terminator.true_target = yes;
    terminator.false_target = no;
}

void finish(SsaFunction& fn, const std::size_t value_count,
            std::initializer_list<std::pair<std::uint32_t, TypeKind>> overrides = {}) {
    fn.values.assign(value_count, TypeKind::I32);
    for (const std::uint32_t parameter : fn.parameters) {
        fn.values[parameter] = TypeKind::I32;
    }
    for (const auto& [value, type] : overrides) {
        fn.values[value] = type;
    }
    for (SsaBlock& block : fn.blocks) {
        block.predecessors.clear();
    }
    for (const SsaBlock& block : fn.blocks) {
        const auto add = [&](const std::uint32_t target) {
            if (target < fn.blocks.size()) {
                fn.blocks[target].predecessors.push_back(block.id);
            }
        };
        switch (block.terminator.kind) {
        case SsaTerminator::Kind::Jump:
            add(block.terminator.target);
            break;
        case SsaTerminator::Kind::Branch:
            add(block.terminator.true_target);
            add(block.terminator.false_target);
            break;
        default:
            break;
        }
    }
}

const SsaInst* findInst(const SsaFunction& fn, const std::uint32_t dest) {
    for (const SsaBlock& block : fn.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.dest == dest) {
                return &inst;
            }
        }
    }
    return nullptr;
}

std::size_t countInstructions(const SsaFunction& fn) {
    std::size_t count = 0;
    for (const SsaBlock& block : fn.blocks) {
        count += block.phis.size() + block.instructions.size();
    }
    return count;
}

SsaFunction declaration(const std::string& name, const std::vector<TypeKind>& parameters,
                        const TypeKind result) {
    SsaFunction fn = function(name, {}, result);
    fn.values.clear();
    for (const TypeKind type : parameters) {
        fn.values.push_back(type);
        fn.parameters.push_back(static_cast<std::uint32_t>(fn.values.size() - 1));
    }
    if (result == TypeKind::Unit) {
        ret(fn, 0, false);
        return fn;
    }
    const std::uint32_t value = static_cast<std::uint32_t>(fn.values.size());
    fn.values.push_back(result);
    fn.blocks[0].instructions.push_back(result == TypeKind::Bool ? constBool(value, false)
                                                                 : constInt(value, 0));
    ret(fn, 0, true, value);
    return fn;
}

SsaProgram programOf(SsaFunction fn, std::vector<SsaFunction> declarations = {}) {
    SsaProgram program;
    program.functions.push_back(std::move(fn));
    for (SsaFunction& callee : declarations) {
        program.functions.push_back(std::move(callee));
    }
    return program;
}

void verifyOk(const SsaProgram& program) {
    langc::ssa::verify(program);
}

// ---------------------------------------------------------------- tests

// Positional value-id builders: the parameter order is the IR construction order.
// NOLINTEND(bugprone-easily-swappable-parameters)

void testContractsDeclared() {
    for (const opt::PassContract& contract : opt::contracts()) {
        assert(!contract.name.empty());
        assert(!contract.version.empty());
        assert(!contract.preconditions.empty());
        assert(!contract.postconditions.empty());
        assert(!contract.preserved.empty());
        assert(!contract.invalidates.empty());
        assert(!contract.changes.empty());
        assert(!contract.argument.empty());
        assert(!contract.tests.empty());
    }
    assert(opt::contracts().size() == 14);
    // Every declared unit test must exist here; a stale name is a contract violation.
    static const std::set<std::string> existing = {"testConstantFoldKeepsTraps",
                                                   "testContractsDeclared",
                                                   "testDceKeepsCallsAndReturns",
                                                   "testDeadPhiKeepsIncoming",
                                                   "testDeadTrapsAllFamiliesSurvive",
                                                   "testDeadTrapsSurvive",
                                                   "testDeterministic",
                                                   "testDumpAndStats",
                                                   "testGvnDominatorScoped",
                                                   "testGvnMergesDominatedRuns",
                                                   "testInstructionCombineIdentities",
                                                   "testMergeKeepsLoopEntry",
                                                   "testO0IsNoOp",
                                                   "testParamPhiIsNotFolded",
                                                   "testPrinterFormat",
                                                   "testRandomizedIrInvariants",
                                                   "testSccpFoldsBranchAndBlocks",
                                                   "testSccpFoldsEqualArmPhi",
                                                   "testSccpUsesExecutableEdges",
                                                   "testVerifierRejectsBrokenIr",
                                                   "testLoopAnalysisPreheader",
                                                   "testLicmHoistsInvariantCast",
                                                   "testIvSimplifiesBoundedComparison",
                                                   "testStrengthReductionAccumulates",
                                                   "testAdceRemovesDeadDiamond",
                                                   "testInliningClonesCall"};
    for (const opt::PassContract& contract : opt::contracts()) {
        std::size_t start = 0;
        while (start < contract.tests.size()) {
            const std::size_t comma = contract.tests.find(',', start);
            const std::string name = contract.tests.substr(start, comma - start);
            assert(existing.count(name) == 1);
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
            while (start < contract.tests.size() && contract.tests[start] == ' ') {
                ++start;
            }
        }
    }
    // Name and version pairs identify a stage uniquely; reports and failure dumps rely on it.
    std::set<std::string> identities;
    for (const opt::PassContract& contract : opt::contracts()) {
        identities.insert(contract.name + " " + contract.version);
    }
    assert(identities.size() == opt::contracts().size());
}

void testConstantFoldKeepsTraps() {
    SsaFunction fn = function("fold", {0}, TypeKind::I32);
    fn.blocks[0].instructions.push_back(constInt(1, 2));
    fn.blocks[0].instructions.push_back(constInt(2, 3));
    fn.blocks[0].instructions.push_back(constInt(3, 2147483647));
    fn.blocks[0].instructions.push_back(constInt(4, 1));
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(binary(6, HirExpr::BinaryOp::Add, 1, 2));
    fn.blocks[0].instructions.push_back(binary(7, HirExpr::BinaryOp::Add, 3, 4));    // overflow
    fn.blocks[0].instructions.push_back(binary(8, HirExpr::BinaryOp::Divide, 1, 5)); // div 0
    fn.blocks[0].instructions.push_back(binary(9, HirExpr::BinaryOp::Multiply, 1, 2));
    fn.blocks[0].instructions.push_back(constInt(10, -2147483647 - 1));
    fn.blocks[0].instructions.push_back(unary(11, 10)); // INT_MIN negation traps
    fn.blocks[0].instructions.push_back(binary(12, HirExpr::BinaryOp::Less, 1, 2, TypeKind::Bool));
    fn.blocks[0].instructions.push_back(constInt(14, 0));
    fn.blocks[0].instructions.push_back(cast(13, 14, TypeKind::I32, TypeKind::Bool));
    // Keep the trap-capable results live so DCE does not remove the lines under test.
    fn.blocks[0].instructions.push_back(call(kNoValue, "consume", {6, 7, 8, 9, 11, 12, 13}));
    ret(fn, 0, true, 6);
    finish(fn, 15, {{12, TypeKind::Bool}, {13, TypeKind::Bool}});
    SsaProgram program =
        programOf(fn, {declaration("consume",
                                   {TypeKind::I32, TypeKind::I32, TypeKind::I32, TypeKind::I32,
                                    TypeKind::I32, TypeKind::Bool, TypeKind::Bool},
                                   TypeKind::Unit)});
    const opt::Report report = opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    const SsaFunction& optimized = program.functions[0];
    assert(findInst(optimized, 6) != nullptr &&
           findInst(optimized, 6)->kind == SsaInst::Kind::ConstInt);
    assert(findInst(optimized, 6) != nullptr && findInst(optimized, 6)->integer == 5);
    assert(findInst(optimized, 7) != nullptr &&
           findInst(optimized, 7)->kind == SsaInst::Kind::Binary); // overflow kept
    assert(findInst(optimized, 8) != nullptr &&
           findInst(optimized, 8)->kind == SsaInst::Kind::Binary); // division kept
    assert(findInst(optimized, 9) != nullptr &&
           findInst(optimized, 9)->kind == SsaInst::Kind::ConstInt);
    assert(findInst(optimized, 9) != nullptr && findInst(optimized, 9)->integer == 6);
    assert(findInst(optimized, 11) != nullptr &&
           findInst(optimized, 11)->kind == SsaInst::Kind::Unary); // INT_MIN kept
    assert(findInst(optimized, 12) != nullptr &&
           findInst(optimized, 12)->kind == SsaInst::Kind::ConstBool);
    assert(findInst(optimized, 12) != nullptr && findInst(optimized, 12)->boolean);
    assert(findInst(optimized, 13) != nullptr &&
           findInst(optimized, 13)->kind == SsaInst::Kind::ConstBool);
    assert(findInst(optimized, 13) != nullptr && !findInst(optimized, 13)->boolean);
    assert(!report.passes.empty());
    assert(report.instructions_after <= report.instructions_before);
}

void testSccpFoldsBranchAndBlocks() {
    SsaFunction fn = function("sccp_branch", {0}, TypeKind::I32, 3);
    fn.blocks[0].instructions.push_back(constInt(1, 1));
    fn.blocks[0].instructions.push_back(constBool(2, true));
    branch(fn, 0, 2, 1, 2);
    fn.blocks[1].instructions.push_back(constInt(3, 10));
    jump(fn, 1, 2);
    fn.blocks[2].instructions.push_back(constInt(4, 20));
    ret(fn, 2, true, 4);
    finish(fn, 5, {{2, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    // bb2 is unreachable; bb1 and its fallthrough are merged into the entry block.
    assert(program.functions[0].blocks.size() == 1);
    assert(program.functions[0].blocks[0].terminator.kind == SsaTerminator::Kind::Return);
    assert(program.functions[0].blocks[0].terminator.value == 4);
    verifyOk(program);
}

void testDceKeepsCallsAndReturns() {
    SsaFunction fn = function("dce", {0}, TypeKind::I32);
    fn.blocks[0].instructions.push_back(constInt(1, 7));
    fn.blocks[0].instructions.push_back(constInt(2, 8));         // dead
    fn.blocks[0].instructions.push_back(call(3, "side_effect")); // result unused, kept
    fn.blocks[0].instructions.push_back(binary(4, HirExpr::BinaryOp::Equal, 0, 1,
                                               TypeKind::Bool)); // dead
    ret(fn, 0, true, 1);
    finish(fn, 5, {{4, TypeKind::Bool}});
    SsaProgram program = programOf(fn, {declaration("side_effect", {}, TypeKind::I32)});
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    const SsaFunction& optimized = program.functions[0];
    assert(findInst(optimized, 1) != nullptr);
    assert(findInst(optimized, 2) == nullptr);
    assert(findInst(optimized, 3) != nullptr);
    assert(findInst(optimized, 4) == nullptr);
    assert(countInstructions(optimized) == 2);
}

void testGvnDominatorScoped() {
    // Two sibling arms compute the same expression; neither dominates the other.
    SsaFunction fn = function("gvn", {0, 1}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(3, 1));
    branch(fn, 0, 1, 1, 2);
    fn.blocks[1].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 0, 3));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(binary(5, HirExpr::BinaryOp::Add, 0, 3));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 6;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 4}, {2, 5}};
    fn.blocks[3].phis.push_back(phi);
    ret(fn, 3, true, 6);
    finish(fn, 7, {{1, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    std::size_t additions = 0;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind == SsaInst::Kind::Binary && inst.binary_op == HirExpr::BinaryOp::Add) {
                ++additions;
            }
        }
    }
    assert(additions == 2);
    verifyOk(program);
}

void testGvnMergesDominatedRuns() {
    // bb1 is dominated by bb0, so its identical comparison is redundant. Comparisons are
    // used deliberately: checked arithmetic must stay alive as a possible trap.
    SsaFunction fn = function("gvn_dom", {0, 1}, TypeKind::Bool, 3);
    fn.blocks[0].instructions.push_back(constInt(2, 3));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Equal, 0, 2, TypeKind::Bool));
    branch(fn, 0, 1, 1, 2);
    fn.blocks[1].instructions.push_back(binary(4, HirExpr::BinaryOp::Equal, 0, 2, TypeKind::Bool));
    ret(fn, 1, true, 4);
    fn.blocks[2].instructions.push_back(constBool(5, true));
    ret(fn, 2, true, 5);
    finish(fn, 6,
           {{1, TypeKind::Bool}, {3, TypeKind::Bool}, {4, TypeKind::Bool}, {5, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    const SsaFunction& optimized = program.functions[0];
    // The second, dominated copy is replaced by the first and then eliminated.
    assert(findInst(optimized, 4) == nullptr);
    assert(findInst(optimized, 3) != nullptr);
    verifyOk(program);
}

void testDeadTrapsSurvive() {
    // The result is unused, but a division by zero is observable and must stay.
    SsaFunction fn = function("dead_trap", {0, 1}, TypeKind::I32, 1);
    fn.blocks[0].instructions.push_back(constInt(2, 0));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Divide, 0, 2));
    ret(fn, 0, true, 1);
    finish(fn, 4, {{1, TypeKind::I32}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    assert(findInst(program.functions[0], 3) != nullptr);
    verifyOk(program);
}

void testParamPhiIsNotFolded() {
    // phi[parameter, constant] must stay Overdefined and must terminate.
    SsaFunction fn = function("pick", {0, 1}, TypeKind::I32, 4);
    branch(fn, 0, 1, 1, 2);
    fn.blocks[1].instructions.push_back(constInt(3, 4));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(constInt(5, 0));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 0}, {2, 5}};
    fn.blocks[3].phis.push_back(phi);
    ret(fn, 3, true, 4);
    finish(fn, 6, {{1, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
}

void testDeadTrapsAllFamiliesSurvive() {
    // Every mayTrap family: dead negation, add/subtract/multiply overflow, remainder, call.
    const auto opcode_alive = [](const SsaProgram& program, const SsaInst::Kind kind,
                                 const HirExpr::BinaryOp op) {
        for (const SsaBlock& block : program.functions[0].blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind == kind && (kind != SsaInst::Kind::Binary || inst.binary_op == op)) {
                    return true;
                }
            }
        }
        return false;
    };
    {
        SsaFunction fn = function("dead_neg", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, -2147483647 - 1));
        fn.blocks[0].instructions.push_back(unary(2, 1));
        ret(fn, 0, true, 0);
        finish(fn, 3);
        SsaProgram program = programOf(fn);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(opcode_alive(program, SsaInst::Kind::Unary, HirExpr::BinaryOp::Add));
    }
    {
        SsaFunction fn = function("dead_overflow", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 2147483647));
        fn.blocks[0].instructions.push_back(constInt(2, 1));
        fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2));
        fn.blocks[0].instructions.push_back(binary(4, HirExpr::BinaryOp::Subtract, 1, 0));
        fn.blocks[0].instructions.push_back(binary(5, HirExpr::BinaryOp::Multiply, 1, 1));
        fn.blocks[0].instructions.push_back(binary(6, HirExpr::BinaryOp::Remainder, 1, 0));
        ret(fn, 0, true, 0);
        finish(fn, 7, {{0, TypeKind::I32}});
        SsaProgram program = programOf(fn);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(opcode_alive(program, SsaInst::Kind::Binary, HirExpr::BinaryOp::Add));
        assert(opcode_alive(program, SsaInst::Kind::Binary, HirExpr::BinaryOp::Subtract));
        assert(opcode_alive(program, SsaInst::Kind::Binary, HirExpr::BinaryOp::Multiply));
        assert(opcode_alive(program, SsaInst::Kind::Binary, HirExpr::BinaryOp::Remainder));
    }
    {
        SsaFunction fn = function("dead_call", {}, TypeKind::I32, 1);
        fn.blocks[0].instructions.push_back(call(1, "helper", {}));
        ret(fn, 0, true, 1);
        finish(fn, 2);
        SsaProgram program = programOf(fn, {declaration("helper", {}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(opcode_alive(program, SsaInst::Kind::Call, HirExpr::BinaryOp::Add));
    }
}

void testMergeKeepsLoopEntry() {
    // Verifier-valid loop: the entry is the header and its only predecessor is the backedge.
    // cfg-merge must not merge the entry away, and the header phi stays defined.
    SsaFunction fn = function("loop", {0, 1}, TypeKind::I32, 3);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 2}};
    fn.blocks[0].phis.push_back(phi);
    branch(fn, 0, 1, 1, 2);
    jump(fn, 1, 0);
    ret(fn, 2, true, 2);
    finish(fn, 3, {{1, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    assert(optimized.entry < optimized.blocks.size());
    assert(optimized.blocks[optimized.entry].id == optimized.entry);
}

void testDeadPhiKeepsIncoming() {
    SsaFunction fn = function("dead_phi", {0, 1}, TypeKind::I32, 4);
    branch(fn, 0, 1, 1, 2);
    fn.blocks[1].instructions.push_back(constInt(2, 1));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(constInt(3, 2));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 2}, {2, 3}};
    fn.blocks[3].phis.push_back(phi);
    ret(fn, 3, true, 0);
    finish(fn, 5, {{1, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
}

// Deterministic generator of valid SSA: a chain of diamonds, each arm producing a value
// that merges through a phi. Randomized constants, operators and diamond count.
SsaProgram randomProgram(std::mt19937& rng) {
    std::uniform_int_distribution<int> diamonds(1, 3);
    std::uniform_int_distribution<int> choice(0, 2);
    std::uniform_int_distribution<int> constant(-1000, 1000);
    const int levels = diamonds(rng);
    const std::size_t blocks = 1 + 3 * static_cast<std::size_t>(levels);
    SsaFunction fn = function("random", {0, 1}, TypeKind::I32, blocks);
    std::uint32_t next = 2;
    for (int level = 0; level < levels; ++level) {
        const std::uint32_t entry = static_cast<std::uint32_t>(3 * level);
        const std::uint32_t arm_a = entry + 1;
        const std::uint32_t arm_b = entry + 2;
        const std::uint32_t merge = entry + 3;
        branch(fn, entry, 1, arm_a, arm_b);
        std::uint32_t first = kNoValue;
        std::uint32_t second = kNoValue;
        for (int arm = 0; arm < 2; ++arm) {
            const std::uint32_t block = arm == 0 ? arm_a : arm_b;
            const int kind = choice(rng);
            std::uint32_t produced = next++;
            if (kind == 0) {
                fn.blocks[block].instructions.push_back(constInt(produced, constant(rng)));
            } else if (kind == 1) {
                const std::uint32_t operand = next++;
                fn.blocks[block].instructions.push_back(constInt(operand, constant(rng)));
                fn.blocks[block].instructions.push_back(
                    binary(produced, HirExpr::BinaryOp::Add, operand, 0));
            } else {
                fn.blocks[block].instructions.push_back(
                    binary(produced, HirExpr::BinaryOp::Multiply, 0, 0));
            }
            if (arm == 0) {
                first = produced;
            } else {
                second = produced;
            }
            jump(fn, block, merge);
        }
        const std::uint32_t phi_dest = next++;
        SsaPhi phi;
        phi.dest = phi_dest;
        phi.type = TypeKind::I32;
        phi.incoming = {{arm_a, first}, {arm_b, second}};
        fn.blocks[merge].phis.push_back(phi);
        if (level == levels - 1) {
            ret(fn, merge, true, phi_dest);
        } else {
            jump(fn, merge, merge + 1);
        }
    }
    finish(fn, next, {{1, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(std::move(fn));
    return program;
}

void testRandomizedIrInvariants() {
    std::mt19937 rng(20261122);
    for (int iteration = 0; iteration < 200; ++iteration) {
        SsaProgram program = randomProgram(rng);
        verifyOk(program);
        try {
            opt::optimize(program, {opt::Level::O1, true, false, &std::cerr});
        } catch (const std::exception& error) {
            std::fprintf(stderr, "iteration %d: %s\n", iteration, error.what());
            std::abort();
        }
        verifyOk(program);
    }
}

void testVerifierRejectsBrokenIr() {
    const auto seeded = [] {
        static std::mt19937 rng(7);
        return randomProgram(rng);
    };
    const auto expect_reject = [](const SsaProgram& program, const std::string& expected) {
        try {
            verifyOk(program);
        } catch (const std::exception& error) {
            if (std::string(error.what()).find(expected) == std::string::npos) {
                std::fprintf(stderr, "expected '%s', got '%s'\n", expected.c_str(), error.what());
                std::abort();
            }
            return;
        }
        std::fprintf(stderr, "verifier accepted broken IR: %s\n", expected.c_str());
        std::abort();
    };
    {
        // The unmutated program must verify, so every rejection below is caused by the mutation.
        verifyOk(seeded());
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[3].predecessors = {0};
        expect_reject(program, "stale predecessor list");
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[3].predecessors = {};
        expect_reject(program, "stale predecessor list");
    }
    {
        SsaProgram program = seeded();
        SsaPhi& phi = program.functions[0].blocks[3].phis.front();
        phi.incoming[1].first = phi.incoming[0].first;
        expect_reject(program, "phi has duplicate predecessor");
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[1].instructions.front().dest = 0;
        expect_reject(program, "value defined twice");
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[1].id = 99;
        expect_reject(program, "block id out of range");
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[1].id = 0;
        expect_reject(program, "duplicate block id");
    }
    {
        SsaProgram program = seeded();
        SsaFunction& fn = program.functions[0];
        std::swap(fn.blocks[0].id, fn.blocks[1].id);
        expect_reject(program, "block id must match its position");
    }
    {
        // A value-producing instruction without a destination would be deleted by DCE while
        // its operands stay live, so the verifier must reject it.
        SsaProgram program = seeded();
        SsaInst& inst = program.functions[0].blocks[1].instructions.back();
        inst.dest = kNoValue;
        expect_reject(program, "value-producing instruction requires a result");
    }
    {
        // A unit-typed call must not define a value; void calls keep dest == kNoValue.
        SsaProgram program = seeded();
        // A well-formed unit-typed destination: the slot exists, has type unit and is unused,
        // so only the new rule can reject this call. The instruction is appended, so no other
        // value loses its definition.
        const std::uint32_t unit_dest =
            static_cast<std::uint32_t>(program.functions[0].values.size());
        program.functions[0].values.push_back(TypeKind::Unit);
        SsaInst unit_call;
        unit_call.kind = SsaInst::Kind::Call;
        unit_call.callee = "side";
        unit_call.type = TypeKind::Unit;
        unit_call.dest = unit_dest;
        program.functions[0].blocks[1].instructions.push_back(unit_call);
        program.functions.push_back(declaration("side", {}, TypeKind::Unit));
        expect_reject(program, "unit-typed call cannot produce a value");
    }
    {
        // A void call has no result and must stay legal, including at O1.
        SsaProgram program = seeded();
        SsaInst call_inst;
        call_inst.kind = SsaInst::Kind::Call;
        call_inst.callee = "side";
        call_inst.type = TypeKind::Unit;
        call_inst.dest = kNoValue;
        program.functions[0].blocks[1].instructions.push_back(call_inst);
        program.functions.push_back(declaration("side", {}, TypeKind::Unit));
        verifyOk(program);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        verifyOk(program);
    }
    {
        SsaProgram program = seeded();
        program.functions[0].blocks[1].instructions.back() =
            binary(999, HirExpr::BinaryOp::Add, 998, 0);
        expect_reject(program, "destination out of range");
    }
    {
        SsaProgram program = seeded();
        SsaInst& inst = program.functions[0].blocks[1].instructions.front();
        inst.kind = SsaInst::Kind::Binary;
        inst.binary_op = HirExpr::BinaryOp::Add;
        inst.lhs = 998;
        inst.rhs = 0;
        expect_reject(program, "value id out of range");
    }
}

void testSccpFoldsEqualArmPhi() {
    // Only SCCP can fold this: the diamond arms produce the same constant, so the merge phi is
    // provably 7, and the comparison against 7 folds the loop-exit branch. constantFold alone
    // cannot see through the phi, so removing the sccp stage breaks the assertions.
    SsaFunction fn = function("sccp_equal_arms", {0, 1}, TypeKind::I32, 6);
    branch(fn, 0, 1, 1, 2);
    fn.blocks[1].instructions.push_back(constInt(2, 7));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(constInt(3, 7));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 2}, {2, 3}};
    fn.blocks[3].phis.push_back(phi);
    fn.blocks[3].instructions.push_back(constInt(5, 7));
    fn.blocks[3].instructions.push_back(binary(6, HirExpr::BinaryOp::Equal, 4, 5, TypeKind::Bool));
    branch(fn, 3, 6, 4, 5);
    fn.blocks[4].instructions.push_back(constInt(7, 1));
    ret(fn, 4, true, 7);
    fn.blocks[5].instructions.push_back(constInt(8, 2));
    ret(fn, 5, true, 8);
    finish(fn, 9, {{1, TypeKind::Bool}, {6, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    // The parameter branch stays and the merge phi survives (cfg-merge needs a single
    // predecessor), but SCCP must have proven the phi constant 7: the comparison and the
    // constant-false arm are gone. Removing the sccp stage leaves the compare in place.
    const bool compare_left =
        std::any_of(optimized.blocks.begin(), optimized.blocks.end(), [](const SsaBlock& block) {
            return std::any_of(
                block.instructions.begin(), block.instructions.end(),
                [](const SsaInst& inst) { return inst.kind == SsaInst::Kind::Binary; });
        });
    assert(!compare_left);
    const bool dead_arm_value =
        std::any_of(optimized.blocks.begin(), optimized.blocks.end(), [](const SsaBlock& block) {
            return std::any_of(block.instructions.begin(), block.instructions.end(),
                               [](const SsaInst& inst) {
                                   return inst.kind == SsaInst::Kind::ConstInt && inst.integer == 2;
                               });
        });
    assert(!dead_arm_value);
}

void testSccpUsesExecutableEdges() {
    // Executable-edge tracking proves the comparison constant: the Less guard only marks the
    // taken arm executable, so the merge phi is the single constant 1 and the final branch folds.
    SsaFunction fn = function("sccp_edges", {0}, TypeKind::I32, 6);
    fn.blocks[0].instructions.push_back(constInt(1, 3));
    fn.blocks[0].instructions.push_back(constInt(2, 4));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Less, 1, 2, TypeKind::Bool));
    branch(fn, 0, 3, 1, 2);
    fn.blocks[1].instructions.push_back(constInt(4, 1));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(constInt(5, 2));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 6;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 4}, {2, 5}};
    fn.blocks[3].phis.push_back(phi);
    fn.blocks[3].instructions.push_back(constInt(7, 1));
    fn.blocks[3].instructions.push_back(binary(8, HirExpr::BinaryOp::Equal, 6, 7, TypeKind::Bool));
    branch(fn, 3, 8, 4, 5);
    fn.blocks[4].instructions.push_back(constInt(9, 10));
    ret(fn, 4, true, 9);
    fn.blocks[5].instructions.push_back(constInt(10, 20));
    ret(fn, 5, true, 10);
    finish(fn, 11, {{3, TypeKind::Bool}, {8, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    for (const SsaBlock& block : optimized.blocks) {
        assert(block.terminator.kind != SsaTerminator::Kind::Branch);
    }
    bool returns_ten = false;
    for (const SsaBlock& block : optimized.blocks) {
        for (const SsaInst& inst : block.instructions) {
            returns_ten =
                returns_ten || (inst.kind == SsaInst::Kind::ConstInt && inst.integer == 10);
        }
    }
    assert(returns_ten);
}

void testInstructionCombineIdentities() {
    // Each identity replaces the operation with an operand or a constant.
    const auto count_binary = [](const SsaFunction& fn) {
        return std::count_if(
            fn.blocks[0].instructions.begin(), fn.blocks[0].instructions.end(),
            [](const SsaInst& inst) { return inst.kind == SsaInst::Kind::Binary; });
    };
    {
        SsaFunction fn = function("add_zero", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 0));
        fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Add, 1, 0));
        fn.blocks[0].instructions.push_back(call(3, "consume", {2}));
        ret(fn, 0, true, 3);
        finish(fn, 4);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("mul_zero", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 0));
        fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Multiply, 1, 0));
        fn.blocks[0].instructions.push_back(call(3, "consume", {2}));
        ret(fn, 0, true, 3);
        finish(fn, 4);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("mul_one", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 1));
        fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Multiply, 0, 1));
        fn.blocks[0].instructions.push_back(call(3, "consume", {2}));
        ret(fn, 0, true, 3);
        finish(fn, 4);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("add_zero_right", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 0));
        fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Add, 0, 1));
        fn.blocks[0].instructions.push_back(call(3, "consume", {2}));
        ret(fn, 0, true, 3);
        finish(fn, 4);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        verifyOk(program);
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("sub_zero_right", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 0));
        fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Subtract, 0, 1));
        fn.blocks[0].instructions.push_back(call(3, "consume", {2}));
        ret(fn, 0, true, 3);
        finish(fn, 4);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        verifyOk(program);
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("eq_constants", {}, TypeKind::Bool);
        fn.blocks[0].instructions.push_back(constBool(0, true));
        fn.blocks[0].instructions.push_back(constBool(1, true));
        fn.blocks[0].instructions.push_back(
            binary(2, HirExpr::BinaryOp::Equal, 0, 1, TypeKind::Bool));
        ret(fn, 0, true, 2);
        finish(fn, 3, {{0, TypeKind::Bool}, {1, TypeKind::Bool}, {2, TypeKind::Bool}});
        SsaProgram program = programOf(fn);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        verifyOk(program);
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        SsaFunction fn = function("ne_constants", {}, TypeKind::Bool);
        fn.blocks[0].instructions.push_back(constBool(0, false));
        fn.blocks[0].instructions.push_back(constBool(1, true));
        fn.blocks[0].instructions.push_back(
            binary(2, HirExpr::BinaryOp::NotEqual, 0, 1, TypeKind::Bool));
        ret(fn, 0, true, 2);
        finish(fn, 3, {{0, TypeKind::Bool}, {1, TypeKind::Bool}, {2, TypeKind::Bool}});
        SsaProgram program = programOf(fn);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        verifyOk(program);
        assert(count_binary(program.functions[0]) == 0);
    }
    {
        // A trap-capable operand is not hidden by x*0: the divide stays as a may-trap root.
        SsaFunction fn = function("mul_zero_trap", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 1));
        fn.blocks[0].instructions.push_back(constInt(2, 0));
        fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Divide, 1, 2));
        fn.blocks[0].instructions.push_back(binary(4, HirExpr::BinaryOp::Multiply, 3, 2));
        fn.blocks[0].instructions.push_back(call(5, "consume", {4}));
        ret(fn, 0, true, 5);
        finish(fn, 6);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        const bool divide_alive =
            std::any_of(program.functions[0].blocks[0].instructions.begin(),
                        program.functions[0].blocks[0].instructions.end(), [](const SsaInst& inst) {
                            return inst.kind == SsaInst::Kind::Binary &&
                                   inst.binary_op == HirExpr::BinaryOp::Divide;
                        });
        assert(divide_alive);
    }
}

void testO0IsNoOp() {
    SsaFunction fn = function("noop", {0}, TypeKind::I32);
    fn.blocks[0].instructions.push_back(constInt(1, 1));
    fn.blocks[0].instructions.push_back(constInt(2, 2));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2));
    ret(fn, 0, true, 3);
    finish(fn, 4);
    SsaProgram program = programOf(fn);
    const std::string before = opt::print(program);
    const opt::Report report = opt::optimize(program, {opt::Level::O0, true, false, nullptr});
    assert(opt::print(program) == before);
    assert(report.passes.empty());
    assert(report.instructions_before == report.instructions_after);
}

void testDumpAndStats() {
    SsaFunction fn = function("dump", {0}, TypeKind::I32);
    fn.blocks[0].instructions.push_back(constInt(1, 1));
    fn.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Add, 1, 1));
    ret(fn, 0, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    std::ostringstream dump;
    const opt::Report report = opt::optimize(program, {opt::Level::O1, true, true, &dump});
    assert(report.passes.size() == 8);
    for (const opt::PassStats& stats : report.passes) {
        assert(!stats.name.empty());
        assert(stats.milliseconds >= 0.0);
        assert(stats.instructions_after <= stats.instructions_before);
    }
    // Every stage identity is unique so reports and failure dumps name one exact stage.
    std::set<std::string> identities;
    for (const opt::PassStats& stats : report.passes) {
        identities.insert(stats.name + " " + stats.version);
    }
    assert(identities.size() == report.passes.size());
    const std::string text = dump.str();
    assert(text.find(";; after sccp (m10.sccp.2)") != std::string::npos);
    assert(text.find("fn dump") != std::string::npos);
}

void testDeterministic() {
    const auto build = [] {
        SsaFunction fn = function("deterministic", {0}, TypeKind::I32);
        fn.blocks[0].instructions.push_back(constInt(1, 2));
        fn.blocks[0].instructions.push_back(constInt(2, 3));
        fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Multiply, 1, 2));
        fn.blocks[0].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 3, 1));
        ret(fn, 0, true, 4);
        finish(fn, 5);
        SsaProgram program = programOf(fn);
        opt::optimize(program, {opt::Level::O1, true, false, nullptr});
        return opt::print(program);
    };
    assert(build() == build());
}

void testPrinterFormat() {
    SsaFunction fn = function("printer", {0}, TypeKind::I32, 2);
    fn.blocks[0].instructions.push_back(constInt(1, 9));
    branch(fn, 0, 0, 1, 1);
    fn.blocks[1].instructions.push_back(call(2, "helper", {1}));
    ret(fn, 1, true, 2);
    finish(fn, 3);
    // Printer fixture only: this IR is not verified, and the verifier rejects a branch whose
    // arms share a target.
    const std::string text = opt::print(programOf(fn));
    assert(text.find("fn printer(%v0: i32) -> i32 {") != std::string::npos);
    assert(text.find("const.i32 9") != std::string::npos);
    assert(text.find("branch %v0, bb1, bb1") != std::string::npos);
    assert(text.find("call helper(%v1)") != std::string::npos);
    assert(text.find("return %v2") != std::string::npos);
}

} // namespace

bool isComparisonOp(const HirExpr::BinaryOp op) {
    return op == HirExpr::BinaryOp::Less || op == HirExpr::BinaryOp::LessEqual ||
           op == HirExpr::BinaryOp::Greater || op == HirExpr::BinaryOp::GreaterEqual ||
           op == HirExpr::BinaryOp::Equal || op == HirExpr::BinaryOp::NotEqual;
}

std::size_t successorCount(const SsaFunction& fn, const std::uint32_t block) {
    const SsaTerminator& terminator = fn.blocks[block].terminator;
    switch (terminator.kind) {
    case SsaTerminator::Kind::Jump:
        return 1;
    case SsaTerminator::Kind::Branch:
        return 2;
    default:
        return 0;
    }
}

void testLoopAnalysisPreheader() {
    // b0 branches into the header and into the latch, so the edge b0 -> header is critical and
    // loop canonicalization must give the header a dedicated preheader.
    SsaFunction fn = function("preheader_loop", {0, 1, 2}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(10, 1));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Less, 0, 10, TypeKind::Bool));
    // The header is only entered from b0, but b0 also branches to the exit, so the
    // b0 -> header edge is critical and needs a preheader. The latch is reachable only
    // through the header, which keeps the phi value dominated on every path.
    branch(fn, 0, 3, 2, 3);
    fn.blocks[1].instructions.push_back(constInt(8, 1));
    fn.blocks[1].instructions.push_back(binary(6, HirExpr::BinaryOp::Add, 4, 8, TypeKind::I32));
    branch(fn, 1, 2, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {1, 6}};
    fn.blocks[2].phis.push_back(phi);
    fn.blocks[2].instructions.push_back(binary(7, HirExpr::BinaryOp::Less, 4, 1, TypeKind::Bool));
    branch(fn, 2, 7, 1, 3);
    fn.blocks[3].instructions.push_back(constInt(9, 0));
    ret(fn, 3, true, 9);
    finish(fn, 11, {{2, TypeKind::Bool}, {3, TypeKind::Bool}, {7, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    std::uint32_t header = kNoValue;
    for (const SsaBlock& block : optimized.blocks) {
        if (!block.phis.empty()) {
            header = block.id;
        }
    }
    assert(header != kNoValue);
    bool dedicated = false;
    for (const std::uint32_t predecessor : optimized.blocks[header].predecessors) {
        if (successorCount(optimized, predecessor) == 1) {
            dedicated = true;
        }
    }
    assert(dedicated);
}

void testLicmHoistsInvariantCast() {
    SsaFunction fn = function("licm_loop", {0}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(3, 0));
    fn.blocks[0].instructions.push_back(constInt(4, 1));
    fn.blocks[0].instructions.push_back(constInt(6, 3));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 3}, {2, 4}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(5, HirExpr::BinaryOp::Less, 2, 6, TypeKind::Bool));
    branch(fn, 1, 5, 2, 3);
    fn.blocks[2].instructions.push_back(cast(7, 0, TypeKind::I32, TypeKind::Bool));
    branch(fn, 2, 7, 1, 3);
    fn.blocks[3].instructions.push_back(constInt(8, 0));
    ret(fn, 3, true, 8);
    finish(fn, 9, {{5, TypeKind::Bool}, {7, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    std::uint32_t header = kNoValue;
    for (const SsaBlock& block : optimized.blocks) {
        if (!block.phis.empty()) {
            header = block.id;
        }
    }
    assert(header != kNoValue);
    // The cast must sit in the loop preheader: a block that jumps straight to the header.
    bool cast_in_preheader = false;
    for (const SsaBlock& block : optimized.blocks) {
        if (block.terminator.kind != SsaTerminator::Kind::Jump ||
            block.terminator.target != header) {
            continue;
        }
        for (const SsaInst& inst : block.instructions) {
            cast_in_preheader = cast_in_preheader || inst.kind == SsaInst::Kind::Cast;
        }
    }
    assert(cast_in_preheader);
}

void testIvSimplifiesBoundedComparison() {
    SsaFunction fn = function("iv_fold", {0}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(6, 1));
    fn.blocks[0].instructions.push_back(constInt(8, 3));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {2, 4}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(7, HirExpr::BinaryOp::Less, 2, 8, TypeKind::Bool));
    branch(fn, 1, 7, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 2, 6, TypeKind::I32));
    fn.blocks[2].instructions.push_back(constInt(10, 100));
    fn.blocks[2].instructions.push_back(binary(9, HirExpr::BinaryOp::Less, 2, 10, TypeKind::Bool));
    branch(fn, 2, 9, 1, 3);
    fn.blocks[3].instructions.push_back(constInt(11, 0));
    ret(fn, 3, true, 11);
    finish(fn, 12, {{7, TypeKind::Bool}, {9, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    std::uint32_t guard = kNoValue;
    for (const SsaBlock& block : optimized.blocks) {
        if (block.terminator.kind == SsaTerminator::Kind::Branch) {
            guard = block.terminator.condition;
        }
    }
    std::size_t comparisons = 0;
    for (const SsaBlock& block : optimized.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind == SsaInst::Kind::Binary && isComparisonOp(inst.binary_op) &&
                inst.dest != guard) {
                ++comparisons;
            }
        }
    }
    assert(comparisons == 0);
}

void testStrengthReductionAccumulates() {
    SsaFunction fn = function("iv_mul", {0}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(6, 1));
    fn.blocks[0].instructions.push_back(constInt(8, 3));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {2, 4}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(7, HirExpr::BinaryOp::Less, 2, 8, TypeKind::Bool));
    branch(fn, 1, 7, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 2, 6, TypeKind::I32));
    fn.blocks[2].instructions.push_back(constInt(9, 3));
    fn.blocks[2].instructions.push_back(
        binary(10, HirExpr::BinaryOp::Multiply, 2, 9, TypeKind::I32));
    fn.blocks[2].instructions.push_back(constInt(12, 100));
    fn.blocks[2].instructions.push_back(
        binary(11, HirExpr::BinaryOp::Less, 10, 12, TypeKind::Bool));
    branch(fn, 2, 11, 1, 3);
    fn.blocks[3].instructions.push_back(constInt(13, 0));
    ret(fn, 3, true, 13);
    finish(fn, 14, {{7, TypeKind::Bool}, {11, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    for (const SsaBlock& block : optimized.blocks) {
        for (const SsaInst& inst : block.instructions) {
            assert(!(inst.kind == SsaInst::Kind::Binary &&
                     inst.binary_op == HirExpr::BinaryOp::Multiply));
        }
    }
}

void testStrengthReduceSkipsSelfLoopHeader() {
    // The header of a self-loop runs once more than the proven range, so the accumulator add
    // would trap on the guard-failing iteration; the multiply must stay.
    SsaFunction fn = function("sr_self_loop", {0}, TypeKind::I32, 3);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(6, 1));
    fn.blocks[0].instructions.push_back(constInt(7, 1000000000));
    fn.blocks[0].instructions.push_back(constInt(8, 2));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 1;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {1, 2}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(2, HirExpr::BinaryOp::Add, 1, 6, TypeKind::I32));
    fn.blocks[1].instructions.push_back(
        binary(3, HirExpr::BinaryOp::Multiply, 1, 7, TypeKind::I32));
    fn.blocks[1].instructions.push_back(binary(4, HirExpr::BinaryOp::Less, 1, 8, TypeKind::Bool));
    branch(fn, 1, 4, 1, 2);
    ret(fn, 2, true, 3);
    finish(fn, 9, {{4, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool multiply_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            multiply_left = multiply_left || (inst.kind == SsaInst::Kind::Binary &&
                                              inst.binary_op == HirExpr::BinaryOp::Multiply);
        }
    }
    assert(multiply_left);
}

void testInlineSkipsDuplicateNames() {
    // Two functions with the same name: verification resolves the first, so inlining by name
    // could splice the wrong body. The optimizer must decline.
    SsaFunction first = function("f", {0}, TypeKind::I32, 1);
    first.blocks[0].instructions.push_back(constInt(2, 1));
    first.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 0, 2, TypeKind::I32));
    ret(first, 0, true, 3);
    finish(first, 4);
    SsaFunction second = function("f", {0}, TypeKind::I32, 1);
    second.blocks[0].instructions.push_back(constInt(2, 2));
    second.blocks[0].instructions.push_back(
        binary(3, HirExpr::BinaryOp::Multiply, 0, 2, TypeKind::I32));
    ret(second, 0, true, 3);
    finish(second, 4);
    SsaFunction caller = function("dup_caller", {0}, TypeKind::I32, 1);
    caller.blocks[0].instructions.push_back(constInt(2, 3));
    caller.blocks[0].instructions.push_back(call(1, "f", {2}));
    ret(caller, 0, true, 1);
    finish(caller, 3);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(first);
    program.functions.push_back(second);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool call_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            call_left = call_left || (inst.kind == SsaInst::Kind::Call && inst.callee == "f");
        }
    }
    assert(call_left);
}

void testInlineSkipsEntryPhi() {
    // A phi in the callee entry would need a value for the split edge; the call must stay.
    SsaFunction callee = function("spin_phi", {0}, TypeKind::Unit, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 0}};
    callee.blocks[0].phis.push_back(phi);
    callee.blocks[0].instructions.push_back(constInt(3, 7));
    jump(callee, 0, 0);
    finish(callee, 4);
    SsaFunction caller = function("calls_spin_phi", {0}, TypeKind::Unit, 1);
    caller.blocks[0].instructions.push_back(constInt(3, 1));
    caller.blocks[0].instructions.push_back(call(kNoValue, "spin_phi", {3}));
    caller.blocks[0].instructions.push_back(call(kNoValue, "spin_phi", {3}));
    ret(caller, 0, false);
    finish(caller, 4);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool call_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            call_left =
                call_left || (inst.kind == SsaInst::Kind::Call && inst.callee == "spin_phi");
        }
    }
    assert(call_left);
}

void testLoopWithMultipleOutsideSkipped() {
    // Two blocks enter the header from outside: no preheader can be inserted, and the loop
    // must keep both outside predecessors.
    SsaFunction fn = function("multi_outside", {0}, TypeKind::I32, 6);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(6, 1));
    fn.blocks[0].instructions.push_back(constInt(7, 0));
    fn.blocks[0].instructions.push_back(constInt(8, 10));
    branch(fn, 0, 0, 1, 2);
    jump(fn, 1, 3);
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 5}, {2, 6}, {4, 9}};
    fn.blocks[3].phis.push_back(phi);
    fn.blocks[3].instructions.push_back(binary(10, HirExpr::BinaryOp::Less, 4, 8, TypeKind::Bool));
    branch(fn, 3, 10, 4, 5);
    fn.blocks[4].instructions.push_back(binary(9, HirExpr::BinaryOp::Add, 4, 6, TypeKind::I32));
    jump(fn, 4, 3);
    ret(fn, 5, true, 4);
    finish(fn, 11, {{0, TypeKind::Bool}, {10, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    std::size_t outside = 0;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const auto& incoming : block.phis.empty()
                                        ? std::vector<std::pair<std::uint32_t, std::uint32_t>>{}
                                        : block.phis[0].incoming) {
            if (incoming.first == 1 || incoming.first == 2) {
                ++outside;
            }
        }
    }
    assert(outside == 2);
}

void testAdceRemovesDeadDiamond() {
    SsaFunction fn = function("dead_diamond", {0}, TypeKind::I32, 4);
    fn.blocks[0].terminator.kind = SsaTerminator::Kind::Branch;
    fn.blocks[0].terminator.condition = 0;
    fn.blocks[0].terminator.true_target = 1;
    fn.blocks[0].terminator.false_target = 2;
    fn.blocks[1].instructions.push_back(cast(3, 0, TypeKind::Bool, TypeKind::I32));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(cast(4, 0, TypeKind::Bool, TypeKind::I32));
    jump(fn, 2, 3);
    fn.blocks[3].instructions.push_back(constInt(5, 7));
    ret(fn, 3, true, 5);
    finish(fn, 6, {{0, TypeKind::Bool}, {3, TypeKind::I32}, {4, TypeKind::I32}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& optimized = program.functions[0];
    for (const SsaBlock& block : optimized.blocks) {
        assert(block.terminator.kind != SsaTerminator::Kind::Branch);
        for (const SsaInst& inst : block.instructions) {
            assert(inst.kind != SsaInst::Kind::Cast);
        }
    }
}

void testIvKeepsHeaderComparison() {
    // The header executes once more with iv == upper + step, so a header comparison is outside
    // the proven range and must survive.
    SsaFunction fn = function("iv_header_compare", {0}, TypeKind::Bool, 4);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constInt(6, 1));
    fn.blocks[0].instructions.push_back(constInt(8, 10));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {2, 4}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(3, HirExpr::BinaryOp::Less, 2, 8, TypeKind::Bool));
    fn.blocks[1].instructions.push_back(
        binary(9, HirExpr::BinaryOp::LessEqual, 2, 8, TypeKind::Bool));
    branch(fn, 1, 3, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 2, 6, TypeKind::I32));
    jump(fn, 2, 1);
    ret(fn, 3, true, 9);
    finish(fn, 10, {{3, TypeKind::Bool}, {9, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(fn);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool header_compare_survived = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            header_compare_survived =
                header_compare_survived || (inst.dest == 9 && inst.kind == SsaInst::Kind::Binary);
        }
    }
    assert(header_compare_survived);
}

void testIvKeepsEqNeInteriorConstant() {
    // Eq/Ne are not monotone: an interior constant is decided by neither endpoint, so both
    // comparisons stay live and must survive.
    SsaFunction fn = function("iv_eq_ne", {0}, TypeKind::Bool, 5);
    fn.blocks[0].instructions.push_back(constInt(5, 0));
    fn.blocks[0].instructions.push_back(constBool(6, false));
    fn.blocks[0].instructions.push_back(constInt(7, 5));
    fn.blocks[0].instructions.push_back(constInt(8, 10));
    fn.blocks[0].instructions.push_back(constInt(11, 1));
    jump(fn, 0, 1);
    SsaPhi phi;
    phi.dest = 2;
    phi.type = TypeKind::I32;
    phi.incoming = {{0, 5}, {2, 4}};
    fn.blocks[1].phis.push_back(phi);
    fn.blocks[1].instructions.push_back(binary(3, HirExpr::BinaryOp::Less, 2, 8, TypeKind::Bool));
    branch(fn, 1, 3, 2, 4);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 2, 11, TypeKind::I32));
    fn.blocks[2].instructions.push_back(binary(9, HirExpr::BinaryOp::Equal, 2, 7, TypeKind::Bool));
    fn.blocks[2].instructions.push_back(
        binary(10, HirExpr::BinaryOp::NotEqual, 2, 7, TypeKind::Bool));
    branch(fn, 2, 10, 1, 3);
    ret(fn, 3, true, 9);
    ret(fn, 4, true, 6);
    finish(fn, 12,
           {{3, TypeKind::Bool}, {6, TypeKind::Bool}, {9, TypeKind::Bool}, {10, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(fn);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool equal_survived = false;
    bool not_equal_survived = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            equal_survived =
                equal_survived || (inst.dest == 9 && inst.kind == SsaInst::Kind::Binary);
            not_equal_survived =
                not_equal_survived || (inst.dest == 10 && inst.kind == SsaInst::Kind::Binary);
        }
    }
    assert(equal_survived);
    assert(not_equal_survived);
}

void testInlineUnreachableCallee() {
    // A callee without Return defines no value for the call destination: the call must stay.
    SsaFunction callee = function("spin", {0}, TypeKind::I32, 1);
    callee.blocks[0].instructions.push_back(binary(1, HirExpr::BinaryOp::Add, 0, 0, TypeKind::I32));
    jump(callee, 0, 0);
    finish(callee, 2);
    SsaFunction caller = function("calls_spin", {0}, TypeKind::I32, 1);
    caller.blocks[0].instructions.push_back(constInt(4, 1));
    caller.blocks[0].instructions.push_back(call(1, "spin", {4}));
    caller.blocks[0].instructions.push_back(call(2, "spin", {4}));
    caller.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2, TypeKind::I32));
    ret(caller, 0, true, 3);
    finish(caller, 5);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool call_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            call_left = call_left || (inst.kind == SsaInst::Kind::Call && inst.callee == "spin");
        }
    }
    assert(call_left);
}

void testSingleSiteNonTailNotInlined() {
    // One call site outside tail position: duplicating the body would grow the caller, so the
    // call stays.
    SsaFunction callee = function("wrap", {0}, TypeKind::I32, 1);
    callee.blocks[0].instructions.push_back(constInt(2, 1));
    callee.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 0, 2, TypeKind::I32));
    ret(callee, 0, true, 3);
    finish(callee, 4);
    SsaFunction caller = function("single_site", {0}, TypeKind::I32, 1);
    caller.blocks[0].instructions.push_back(constInt(6, 1));
    caller.blocks[0].instructions.push_back(call(1, "wrap", {6}));
    caller.blocks[0].instructions.push_back(constInt(2, 1));
    caller.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2, TypeKind::I32));
    ret(caller, 0, true, 3);
    finish(caller, 7);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    verifyOk(program);
    const std::size_t values_before = program.functions[0].values.size();
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool call_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            call_left = call_left || (inst.kind == SsaInst::Kind::Call && inst.callee == "wrap");
        }
    }
    assert(call_left);
    // A refused inline must not leave freshly appended callee values behind.
    assert(program.functions[0].values.size() == values_before);
}

void testInlineRetargetsSuccessorPhi() {
    // The call sits in a branch arm whose join carries a phi: splitting the arm for inlining
    // must move the phi's incoming edge to the continuation block.
    SsaFunction callee = function("pair", {0}, TypeKind::I32, 1);
    callee.blocks[0].instructions.push_back(constInt(2, 1));
    callee.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 0, 2, TypeKind::I32));
    ret(callee, 0, true, 3);
    finish(callee, 4);
    SsaFunction caller = function("inline_join", {0}, TypeKind::I32, 4);
    caller.blocks[0].instructions.push_back(constInt(4, 1));
    branch(caller, 0, 0, 1, 2);
    caller.blocks[1].instructions.push_back(call(5, "pair", {4}));
    jump(caller, 1, 3);
    caller.blocks[2].instructions.push_back(call(6, "pair", {4}));
    jump(caller, 2, 3);
    SsaPhi phi;
    phi.dest = 7;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 5}, {2, 6}};
    caller.blocks[3].phis.push_back(phi);
    ret(caller, 3, true, 7);
    finish(caller, 8, {{0, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    bool call_left = false;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            call_left = call_left || (inst.kind == SsaInst::Kind::Call && inst.callee == "pair");
        }
    }
    // Both call sites are inlined; the join phi must still be consistent.
    assert(!call_left);
}

void testInlineRetargetsSuccessorPhiBranch() {
    // Same as testInlineRetargetsSuccessorPhi, but the call blocks end with a branch, so the
    // Branch arm of the split-target collection is the code under test.
    SsaFunction callee = function("pair", {0}, TypeKind::I32, 1);
    callee.blocks[0].instructions.push_back(constInt(2, 1));
    callee.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 0, 2, TypeKind::I32));
    ret(callee, 0, true, 3);
    finish(callee, 4);
    SsaFunction caller = function("inline_branch_join", {0}, TypeKind::I32, 5);
    caller.blocks[0].instructions.push_back(constInt(4, 1));
    branch(caller, 0, 0, 1, 2);
    caller.blocks[1].instructions.push_back(call(5, "pair", {4}));
    branch(caller, 1, 0, 3, 4);
    caller.blocks[2].instructions.push_back(call(7, "pair", {4}));
    branch(caller, 2, 0, 3, 4);
    SsaPhi phi;
    phi.dest = 8;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 5}, {2, 7}};
    caller.blocks[3].phis.push_back(phi);
    ret(caller, 3, true, 8);
    caller.blocks[4].instructions.push_back(constInt(9, 3));
    ret(caller, 4, true, 9);
    finish(caller, 10, {{0, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            assert(!(inst.kind == SsaInst::Kind::Call && inst.callee == "pair"));
        }
    }
}

void testAdceSkipsJoinWithPhi() {
    // Both arms are pure and unused outside, but the join merges an outer value: collapsing the
    // branch would invalidate the join phi, so ADCE must leave it alone.
    SsaFunction fn = function("adce_join_phi", {0}, TypeKind::I32, 4);
    fn.blocks[0].instructions.push_back(constInt(1, 7));
    branch(fn, 0, 0, 1, 2);
    fn.blocks[1].instructions.push_back(cast(2, 1, TypeKind::I32, TypeKind::Bool));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(cast(3, 1, TypeKind::I32, TypeKind::Bool));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 4;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 1}, {2, 1}};
    fn.blocks[3].phis.push_back(phi);
    ret(fn, 3, true, 4);
    finish(fn, 5, {{0, TypeKind::Bool}, {2, TypeKind::Bool}, {3, TypeKind::Bool}});
    SsaProgram program;
    program.functions.push_back(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
}

void testInliningTailWrapper() {
    SsaFunction wrapper = function("wrap", {0}, TypeKind::I32, 1);
    wrapper.blocks[0].instructions.push_back(unary(2, 0));
    ret(wrapper, 0, true, 2);
    finish(wrapper, 3);
    SsaFunction caller = function("uses_wrap", {0}, TypeKind::I32, 1);
    caller.blocks[0].instructions.push_back(call(1, "wrap", {0}));
    ret(caller, 0, true, 1);
    finish(caller, 2);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(wrapper);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    // A single-call wrapper is spliced in place: no extra blocks and no call survive.
    assert(program.functions[0].blocks.size() == 1);
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            assert(inst.kind != SsaInst::Kind::Call);
        }
    }
}

void testInliningClonesCall() {
    SsaFunction callee = function("answer", {0}, TypeKind::I32, 3);
    callee.blocks[0].instructions.push_back(constInt(2, 1));
    callee.blocks[0].instructions.push_back(
        binary(3, HirExpr::BinaryOp::Less, 0, 2, TypeKind::Bool));
    branch(callee, 0, 3, 1, 2);
    callee.blocks[1].instructions.push_back(constInt(4, 10));
    ret(callee, 1, true, 4);
    callee.blocks[2].instructions.push_back(constInt(5, 20));
    ret(callee, 2, true, 5);
    finish(callee, 6, {{3, TypeKind::Bool}});
    SsaFunction caller = function("uses_answer", {}, TypeKind::I32);
    caller.blocks[0].instructions.push_back(constInt(0, -5));
    caller.blocks[0].instructions.push_back(call(1, "answer", {0}));
    // A second call site: the growth budget only duplicates a body when it is
    // reached more than once (single sites must be tail wrappers).
    caller.blocks[0].instructions.push_back(call(2, "answer", {0}));
    caller.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2, TypeKind::I32));
    ret(caller, 0, true, 3);
    finish(caller, 4);
    SsaProgram program;
    program.functions.push_back(caller);
    program.functions.push_back(callee);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            assert(!(inst.kind == SsaInst::Kind::Call && inst.callee == "answer"));
        }
    }
    std::size_t tens = 0;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind == SsaInst::Kind::ConstInt && inst.integer == 10) {
                ++tens;
            }
        }
    }
    // Both cloned copies survive, so the body was duplicated at both call sites.
    assert(tens >= 2);
}

int main() {
    testContractsDeclared();
    testConstantFoldKeepsTraps();
    testSccpFoldsBranchAndBlocks();
    testDceKeepsCallsAndReturns();
    testGvnDominatorScoped();
    testGvnMergesDominatedRuns();
    testDeadTrapsSurvive();
    testParamPhiIsNotFolded();
    testDeadPhiKeepsIncoming();
    testDeadTrapsAllFamiliesSurvive();
    testMergeKeepsLoopEntry();
    testRandomizedIrInvariants();
    testVerifierRejectsBrokenIr();
    testSccpFoldsEqualArmPhi();
    testSccpUsesExecutableEdges();
    testInstructionCombineIdentities();
    testO0IsNoOp();
    testDumpAndStats();
    testDeterministic();
    testPrinterFormat();
    testLoopAnalysisPreheader();
    testLicmHoistsInvariantCast();
    testIvSimplifiesBoundedComparison();
    testStrengthReductionAccumulates();
    testStrengthReduceSkipsSelfLoopHeader();
    testInlineSkipsDuplicateNames();
    testInlineSkipsEntryPhi();
    testLoopWithMultipleOutsideSkipped();
    testAdceRemovesDeadDiamond();
    testInliningClonesCall();
    testInliningTailWrapper();
    testIvKeepsHeaderComparison();
    testIvKeepsEqNeInteriorConstant();
    testInlineUnreachableCallee();
    testSingleSiteNonTailNotInlined();
    testInlineRetargetsSuccessorPhi();
    testInlineRetargetsSuccessorPhiBranch();
    testAdceSkipsJoinWithPhi();
    return 0;
}
