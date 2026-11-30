#include "langc/ssa/opt.h"
#include "langc/ssa/typed_ir.h"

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
using langc::ssa::SsaAggregate;
using langc::ssa::SsaBlock;
using langc::ssa::SsaEffect;
using langc::ssa::SsaField;
using langc::ssa::SsaFunction;
using langc::ssa::SsaInst;
using langc::ssa::SsaPhi;
using langc::ssa::SsaProgram;
using langc::ssa::SsaSlot;
using langc::ssa::SsaTerminator;
using langc::ssa::SsaValueClass;
namespace opt = langc::ssa::opt;

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
SsaInst constInt(const std::uint32_t dest, const std::int32_t value);
SsaInst constInt(const std::uint32_t dest, const TypeKind type, const std::int64_t value);
SsaInst constInt(const std::uint32_t dest, const std::int32_t value) {
    return constInt(dest, TypeKind::I32, static_cast<std::int64_t>(value));
}

SsaInst constInt(const std::uint32_t dest, const TypeKind type, const std::int64_t value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstInt;
    inst.dest = dest;
    inst.type = type;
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
    fn.value_class.assign(value_count, langc::ssa::SsaValueClass::Scalar);
    for (const std::uint32_t parameter : fn.parameters) {
        fn.values[parameter] = TypeKind::I32;
    }
    for (const auto& [value, type] : overrides) {
        fn.values[value] = type;
    }
    for (SsaBlock& block : fn.blocks) {
        block.predecessors.clear();
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind == SsaInst::Kind::Alloca && inst.dest < fn.value_class.size()) {
                fn.value_class[inst.dest] = SsaValueClass::Address;
            }
        }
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
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        program.call_effects.push_back(
            {static_cast<std::uint32_t>(index),
             langc::ssa::SsaEffect::ReadMemory | langc::ssa::SsaEffect::WriteMemory |
                 langc::ssa::SsaEffect::MayTrap | langc::ssa::SsaEffect::UnknownExternal});
    }
    for (SsaFunction& declared : program.functions) {
        if (declared.value_class.size() != declared.values.size()) {
            declared.value_class.assign(declared.values.size(), langc::ssa::SsaValueClass::Scalar);
        }
        for (SsaBlock& block : declared.blocks) {
            for (SsaInst& inst : block.instructions) {
                // Fixtures that are deliberately broken (unknown callee, bad operand ids) keep
                // their declaration; the verifier must produce the diagnostic under test.
                try {
                    inst.effects = langc::ssa::effectsFor(program, inst);
                } catch (const std::exception&) { // NOLINT(bugprone-empty-catch)
                    // Intentionally ignored: see the comment above.
                }
            }
        }
    }
    return program;
}

void normalise(SsaProgram& program) {
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        const bool declared = std::any_of(
            program.call_effects.begin(), program.call_effects.end(),
            [&](const langc::ssa::SsaFunctionEffects& entry) { return entry.function == index; });
        if (!declared) {
            program.call_effects.push_back(
                {static_cast<std::uint32_t>(index),
                 langc::ssa::SsaEffect::ReadMemory | langc::ssa::SsaEffect::WriteMemory |
                     langc::ssa::SsaEffect::MayTrap | langc::ssa::SsaEffect::UnknownExternal});
        }
    }
    for (SsaFunction& declared : program.functions) {
        if (declared.value_class.size() != declared.values.size()) {
            declared.value_class.assign(declared.values.size(), langc::ssa::SsaValueClass::Scalar);
        }
        for (SsaBlock& block : declared.blocks) {
            for (SsaInst& inst : block.instructions) {
                inst.effects = langc::ssa::effectsFor(program, inst);
            }
        }
    }
}

void verifyOk(SsaProgram& program) {
    normalise(program);
    langc::ssa::verify(program);
}

void verifyOk(SsaProgram&& source) {
    verifyOk(source);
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
    assert(opt::contracts().size() == 21);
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
                                                   "testInliningClonesCall",
                                                   "testMemoryIrRoundTrip",
                                                   "testVerifierMemoryRules",
                                                   "testAliasModel",
                                                   "testSlotPromoteSingleStore",
                                                   "testStoreForwardSameBlock",
                                                   "testLoadCseSameBlock",
                                                   "testLoadCseRespectsCall",
                                                   "testDeadStoreEliminationSameBlock",
                                                   "testDeadStoreRespectsCall",
                                                   "testSroaSplitsAggregateSlot",
                                                   "testLoadLicmHoistsInvariantLoad",
                                                   "testLoadLicmRespectsCall",
                                                   "testLoadLicmRespectsStore",
                                                   "testInlineRefusesSlotCallee"};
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
    return program;
}

void testRandomizedIrInvariants() {
    std::mt19937 rng(20261122);
    for (int iteration = 0; iteration < 200; ++iteration) {
        SsaProgram program = randomProgram(rng);
        verifyOk(program);
        try {
            normalise(program);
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
            SsaProgram copy = program;
            verifyOk(copy);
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
        normalise(program);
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
    normalise(program);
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
    normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
        normalise(program);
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
    assert(report.passes.size() == 9);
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
        normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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
    normalise(program);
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

// ---------------------------------------------------------------- M10b: memory substrate

std::uint32_t addSlot(SsaFunction& fn, const std::uint32_t byte_size, const TypeKind element) {
    SsaSlot slot;
    slot.id = static_cast<std::uint32_t>(fn.slots.size());
    slot.byte_size = byte_size;
    slot.alignment = byte_size;
    slot.element = element;
    fn.slots.push_back(slot);
    return slot.id;
}

std::uint32_t addAggregate(SsaFunction& fn, const std::vector<TypeKind>& field_types) {
    std::uint32_t offset = 0;
    std::uint32_t alignment = 1;
    std::vector<SsaField> fields;
    for (const TypeKind type : field_types) {
        const std::uint32_t width = type == TypeKind::I32 ? 4 : 1;
        // Canonical layout aligns every field to its own width (V10), so a Bool first field
        // leaves a hole before an i32 and a trailing Bool does not pad the struct itself.
        offset = (offset + width - 1) / width * width;
        SsaField field;
        field.offset = offset;
        field.byte_size = width;
        field.type = type;
        fields.push_back(field);
        offset += width;
        alignment = std::max(alignment, width);
    }
    offset = (offset + alignment - 1) / alignment * alignment;
    SsaAggregate aggregate;
    aggregate.id = static_cast<std::uint32_t>(fn.aggregates.size());
    aggregate.byte_size = offset;
    aggregate.alignment = alignment;
    aggregate.fields = fields;
    fn.aggregates.push_back(aggregate);
    SsaSlot slot;
    slot.id = static_cast<std::uint32_t>(fn.slots.size());
    slot.byte_size = offset;
    slot.alignment = alignment;
    slot.aggregate = aggregate.id;
    fn.slots.push_back(slot);
    return slot.id;
}

SsaInst allocaInst(const std::uint32_t dest, const TypeKind type, const std::uint32_t slot) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Alloca;
    inst.dest = dest;
    inst.type = type;
    inst.slot = slot;
    return inst;
}

// Parameter order mirrors the IR fields (slot, address, offset, width); position carries meaning.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst loadInst(const std::uint32_t dest, const TypeKind type, const std::uint32_t slot,
                 const std::uint32_t address, const std::uint32_t offset,
                 const std::uint32_t width) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Load;
    inst.dest = dest;
    inst.type = type;
    inst.slot = slot;
    inst.address = address;
    inst.offset = offset;
    inst.width = width;
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst storeInst(const std::uint32_t slot, const std::uint32_t address, const std::uint32_t value,
                  const std::uint32_t offset, const std::uint32_t width) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Store;
    inst.slot = slot;
    inst.address = address;
    inst.lhs = value;
    inst.offset = offset;
    inst.width = width;
    return inst;
}

std::size_t countKind(const SsaProgram& program, const SsaInst::Kind kind) {
    std::size_t total = 0;
    for (const SsaFunction& fn : program.functions) {
        for (const SsaBlock& block : fn.blocks) {
            for (const SsaInst& inst : block.instructions) {
                total += inst.kind == kind ? 1 : 0;
            }
        }
    }
    return total;
}

// One canonical loop with an invariant load: the loop writes a *different* slot, so `load-licm`
// must hoist this load into the preheader, and the two stores outside the loop keep slot promotion
// from consuming it first. With `load-licm` disabled the load stays in the header (a branch
// terminator), so the post-O2 assertion in the randomized test fails.
SsaFunction loopMemoryFunction() {
    SsaFunction fn = function("random_memory_loop", {0}, TypeKind::I32, 4);
    const std::uint32_t invariant = addSlot(fn, 4, TypeKind::I32);
    const std::uint32_t written = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, invariant));
    fn.blocks[0].instructions.push_back(allocaInst(2, TypeKind::I32, written));
    fn.blocks[0].instructions.push_back(constInt(3, 1));
    fn.blocks[0].instructions.push_back(storeInst(invariant, 1, 3, 0, 4));
    fn.blocks[0].instructions.push_back(constInt(4, 2));
    fn.blocks[0].instructions.push_back(storeInst(invariant, 1, 4, 0, 4));
    jump(fn, 0, 1);
    fn.blocks[1].phis.push_back(SsaPhi{5, TypeKind::I32, {{0, 3}, {2, 7}}});
    fn.blocks[1].instructions.push_back(loadInst(6, TypeKind::I32, invariant, 1, 0, 4));
    branch(fn, 1, 0, 2, 3);
    fn.blocks[2].instructions.push_back(binary(7, HirExpr::BinaryOp::Add, 5, 3));
    fn.blocks[2].instructions.push_back(storeInst(written, 2, 7, 0, 4));
    jump(fn, 2, 1);
    fn.blocks[3].instructions.push_back(constInt(8, 0));
    fn.blocks[3].instructions.push_back(storeInst(invariant, 1, 8, 0, 4));
    ret(fn, 3, true, 6);
    finish(fn, 9, {{0, TypeKind::Bool}});
    return fn;
}

// Deterministic generator of valid memory IR: the diamond chain of `randomProgram` plus one
// scalar i32 slot, one scalar bool slot and one two-field aggregate slot, all allocated in the
// entry block, with field-exact loads and stores in random arms. Every slot is used at least once
// and every access kind appears in every generated program, so the generator cannot silently
// fall back to scalar-only IR.
SsaProgram randomMemoryProgram(std::mt19937& rng) {
    std::uniform_int_distribution<int> diamonds(1, 3);
    std::uniform_int_distribution<int> choice(0, 2);
    std::uniform_int_distribution<int> constant(-1000, 1000);
    std::uniform_int_distribution<int> extra(0, 2);
    std::uniform_int_distribution<int> kind_pick(0, 5);
    std::uniform_int_distribution<int> field_pick(0, 1);
    const int levels = diamonds(rng);
    const std::size_t blocks = 1 + 3 * static_cast<std::size_t>(levels);
    SsaFunction fn = function("random_memory", {0, 1}, TypeKind::I32, blocks);
    const std::uint32_t int_slot = addSlot(fn, 4, TypeKind::I32);
    const std::uint32_t bool_slot = addSlot(fn, 1, TypeKind::Bool);
    const std::uint32_t pair_slot = addAggregate(fn, {TypeKind::I32, TypeKind::I32});
    std::uint32_t next = 2;
    std::vector<std::uint32_t> bool_values;
    const std::uint32_t int_address = next++;
    const std::uint32_t bool_address = next++;
    const std::uint32_t pair_address = next++;
    fn.blocks[0].instructions.push_back(allocaInst(int_address, TypeKind::I32, int_slot));
    fn.blocks[0].instructions.push_back(allocaInst(bool_address, TypeKind::I32, bool_slot));
    fn.blocks[0].instructions.push_back(allocaInst(pair_address, TypeKind::I32, pair_slot));
    const auto emit_access = [&](SsaBlock& block, const int kind) {
        switch (kind) {
        case 0: { // store to the i32 slot
            const std::uint32_t value = next++;
            block.instructions.push_back(constInt(value, constant(rng)));
            block.instructions.push_back(storeInst(int_slot, int_address, value, 0, 4));
            break;
        }
        case 1: // store the bool parameter into the bool slot
            block.instructions.push_back(storeInst(bool_slot, bool_address, 1, 0, 1));
            break;
        case 2: // load from the i32 slot
            block.instructions.push_back(
                loadInst(next++, TypeKind::I32, int_slot, int_address, 0, 4));
            break;
        case 3: { // load from the bool slot
            const std::uint32_t dest = next++;
            block.instructions.push_back(
                loadInst(dest, TypeKind::Bool, bool_slot, bool_address, 0, 1));
            bool_values.push_back(dest);
            break;
        }
        case 4: { // store one exact field of the pair slot
            const std::uint32_t field = static_cast<std::uint32_t>(field_pick(rng));
            const std::uint32_t value = next++;
            block.instructions.push_back(constInt(value, constant(rng)));
            block.instructions.push_back(storeInst(pair_slot, pair_address, value, 4 * field, 4));
            break;
        }
        default: { // load one exact field of the pair slot
            const std::uint32_t field = static_cast<std::uint32_t>(field_pick(rng));
            block.instructions.push_back(
                loadInst(next++, TypeKind::I32, pair_slot, pair_address, 4 * field, 4));
            break;
        }
        }
    };
    int forced = 0;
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
            // Minimum coverage: kinds 0-5 across the first two arms, then random extras.
            while (level == 0 && forced < 6 && forced / 3 == arm) {
                emit_access(fn.blocks[block], forced);
                ++forced;
            }
            const int extras = extra(rng);
            for (int extra_index = 0; extra_index < extras; ++extra_index) {
                emit_access(fn.blocks[block], kind_pick(rng));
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
    // Bool loads are typed values too; finish() defaults every other value to i32.
    for (const std::uint32_t value : bool_values) {
        fn.values[value] = TypeKind::Bool;
    }
    SsaProgram program;
    program.functions.push_back(std::move(fn));
    program.functions.push_back(loopMemoryFunction());
    normalise(program);
    return program;
}

// 200 seeds of memory-bearing IR through the full O2 pipeline with a verifier run after every
// stage (spec 03 §9.1): structural invariants only, no execution and no differential comparison.
// Coverage: SROA/promote/store-forward/load-CSE/DSE are exercised on the randomized diamond chain
// (the drop counters prove the pipeline still rewrites memory, not that each pass fires),
// load-licm on the fixed canonical loop (asserted to hoist). Calls are never emitted here,
// so the memory-writer barriers stay fixture-only (testLoadCseRespectsCall,
// testDeadStoreRespectsCall, testLoadLicmRespectsStore, testLoadLicmRespectsCall). Disabling sroa,
// store-forward, load-cse or dse alone does not change this test's verdict; only slot-promote and
// load-licm do.
void testRandomizedMemoryInvariants() {
    std::mt19937 rng(20261127);
    std::size_t slot_drops = 0;
    std::size_t load_drops = 0;
    std::size_t store_drops = 0;
    for (int iteration = 0; iteration < 200; ++iteration) {
        SsaProgram program = randomMemoryProgram(rng);
        const SsaFunction& generated = program.functions[0];
        // A generator that stops emitting slots, loads or stores fails loudly here.
        assert(!generated.slots.empty());
        assert(countKind(program, SsaInst::Kind::Load) > 0);
        assert(countKind(program, SsaInst::Kind::Store) > 0);
        for (const SsaSlot& slot : generated.slots) {
            bool used = false;
            for (const SsaBlock& block : generated.blocks) {
                for (const SsaInst& inst : block.instructions) {
                    used =
                        used ||
                        ((inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Store) &&
                         inst.slot == slot.id);
                }
            }
            if (!used) {
                std::fprintf(stderr, "iteration %d: slot %u has no access\n", iteration, slot.id);
                std::abort();
            }
        }
        verifyOk(program);
        const std::size_t slots_before = generated.slots.size();
        const std::size_t loads_before = countKind(program, SsaInst::Kind::Load);
        const std::size_t stores_before = countKind(program, SsaInst::Kind::Store);
        try {
            normalise(program);
            opt::optimize(program, {opt::Level::O2, true, false, &std::cerr});
        } catch (const std::exception& error) {
            std::fprintf(stderr, "memory iteration %d: %s\n", iteration, error.what());
            std::abort();
        }
        verifyOk(program);
        slot_drops += program.functions[0].slots.size() < slots_before ? 1U : 0U;
        load_drops += countKind(program, SsaInst::Kind::Load) < loads_before ? 1U : 0U;
        store_drops += countKind(program, SsaInst::Kind::Store) < stores_before ? 1U : 0U;
        // compactValues renumbers slots, so a stale alloca slot id would be a miscompile.
        for (const SsaBlock& block : program.functions[0].blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind == SsaInst::Kind::Alloca) {
                    assert(inst.slot < program.functions[0].slots.size());
                }
            }
        }
        // The loop's invariant load must sit in the block that jumps into the loop header.
        const SsaFunction& loop = program.functions[1];
        std::size_t loop_loads = 0;
        for (const SsaBlock& block : loop.blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind != SsaInst::Kind::Load) {
                    continue;
                }
                ++loop_loads;
                bool hoisted = false;
                if (block.terminator.kind == SsaTerminator::Kind::Jump) {
                    hoisted = !loop.blocks[block.terminator.target].phis.empty();
                }
                if (!hoisted) {
                    std::fprintf(stderr, "memory iteration %d: loop load not hoisted\n", iteration);
                    std::abort();
                }
            }
        }
        if (loop_loads == 0) {
            std::fprintf(stderr, "memory iteration %d: loop lost its load\n", iteration);
            std::abort();
        }
    }
    // A pipeline that silently stopped rewriting memory would leave every count unchanged.
    if (slot_drops == 0 || load_drops == 0 || store_drops == 0) {
        std::fprintf(stderr, "memory seeds: slots %zu loads %zu stores %zu transformed\n",
                     slot_drops, load_drops, store_drops);
        std::abort();
    }
}

void testMemoryIrRoundTrip() {
    SsaFunction fn = function("memory", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    const std::uint32_t address = 0;
    const std::uint32_t value = 1;
    fn.blocks[0].instructions.push_back(allocaInst(address, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(value, 7));
    fn.blocks[0].instructions.push_back(storeInst(slot, address, value, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, address, 0, 4));
    ret(fn, 0, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    verifyOk(program);
    const std::string text = opt::print(program);
    assert(text.find("alloca slot0 i32") != std::string::npos);
    assert(text.find("load i32 slot0") != std::string::npos);
    assert(text.find("store slot0") != std::string::npos);
    // O1 promotes the slot: one store dominates the load, so no memory instruction survives.
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Alloca) == 0);
    assert(countKind(program, SsaInst::Kind::Load) == 0);
    assert(countKind(program, SsaInst::Kind::Store) == 0);
}

void testVerifierMemoryRules() {
    const auto base = [] {
        SsaFunction fn = function("rules", {}, TypeKind::I32, 2);
        const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
        fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
        fn.blocks[0].instructions.push_back(constInt(1, 3));
        fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
        fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 0, 4));
        ret(fn, 0, true, 2);
        jump(fn, 1, 0);
        finish(fn, 3);
        return fn;
    };
    const auto rejects = [&](const std::string& expected, const auto& mutate) {
        SsaFunction fn = base();
        mutate(fn);
        SsaProgram program = programOf(fn);
        bool rejected = false;
        try {
            verifyOk(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find(expected) != std::string::npos;
        }
        if (!rejected) {
            std::fprintf(stderr, "missing diagnostic: %s\n", expected.c_str());
        }
        assert(rejected);
    };
    rejects("alloca outside the entry block", [](SsaFunction& fn) {
        SsaInst moved = fn.blocks[0].instructions[0];
        fn.blocks[0].instructions.erase(fn.blocks[0].instructions.begin());
        fn.blocks[1].instructions.insert(fn.blocks[1].instructions.begin(), moved);
    });
    rejects("duplicate alloca for slot", [](SsaFunction& fn) {
        fn.blocks[0].instructions.push_back(allocaInst(3, TypeKind::I32, 0));
    });
    rejects("SSA slot has no alloca", [](SsaFunction& fn) {
        (void)addSlot(fn, 4, TypeKind::I32); // declared slot that nobody allocates
    });
    rejects("duplicate aggregate id", [](SsaFunction& fn) {
        SsaAggregate first;
        first.id = 0;
        first.byte_size = 8;
        first.alignment = 4;
        first.fields = {{0, 4, TypeKind::I32}, {4, 4, TypeKind::I32}};
        fn.aggregates.push_back(first);
        SsaAggregate twin;
        twin.id = 0;
        twin.byte_size = 8;
        twin.alignment = 4;
        twin.fields = {{0, 4, TypeKind::I32}, {4, 4, TypeKind::I32}};
        fn.aggregates.push_back(twin);
    });
    rejects("aggregate id out of range", [](SsaFunction& fn) {
        SsaAggregate far;
        far.id = 7;
        far.byte_size = 4;
        far.alignment = 4;
        far.fields = {{0, 4, TypeKind::I32}};
        fn.aggregates.push_back(far);
    });
    rejects("slot aggregate layout mismatch", [](SsaFunction& fn) {
        // A scalar-sized slot that claims an aggregate id: the layout cannot be both.
        SsaAggregate pair;
        pair.id = 0;
        pair.byte_size = 8;
        pair.alignment = 4;
        pair.fields = {{0, 4, TypeKind::I32}, {4, 4, TypeKind::I32}};
        fn.aggregates.push_back(pair);
        fn.slots[0].aggregate = 0;
    });
    rejects("scalar slot size mismatch", [](SsaFunction& fn) {
        // An aggregate-sized slot without an aggregate id is not a scalar slot.
        fn.slots[0].byte_size = 8;
    });
    rejects("address values must be alloca results", [](SsaFunction& fn) {
        // V9 closure: a value marked Address with no alloca behind it (unused constant).
        fn.values.push_back(TypeKind::I32);
        fn.value_class.push_back(SsaValueClass::Address);
        SsaInst constant;
        constant.kind = SsaInst::Kind::ConstInt;
        constant.dest = 3;
        constant.type = TypeKind::I32;
        constant.integer = 1;
        fn.blocks[0].instructions.push_back(constant);
    });
    rejects("address values must be alloca results", [](SsaFunction& fn) {
        // V9 closure: an Address-class parameter has no alloca either.
        fn.values.push_back(TypeKind::I32);
        fn.value_class.push_back(SsaValueClass::Address);
        fn.parameters.push_back(3);
    });
    rejects("alloca destination out of range", [](SsaFunction& fn) {
        // A fresh slot reaches the destination check: dest == values.size() has no entry.
        SsaSlot fresh = fn.slots[0];
        fresh.id = 1;
        fn.slots.push_back(fresh);
        fn.blocks[0].instructions.push_back(allocaInst(3, TypeKind::I32, 1));
    });
    rejects("address is not an alloca", [](SsaFunction& fn) {
        fn.blocks[0].instructions.push_back(loadInst(4, TypeKind::I32, 0, 1, 0, 4));
    });
    rejects("alloca result must be an address",
            [](SsaFunction& fn) { fn.value_class[0] = SsaValueClass::Scalar; });
    rejects("width is not a power of two", [](SsaFunction& fn) {
        fn.blocks[0].instructions.back() = loadInst(2, TypeKind::I32, 0, 0, 0, 3);
    });
    rejects("out of bounds", [](SsaFunction& fn) {
        fn.blocks[0].instructions.back() = loadInst(2, TypeKind::I32, 0, 0, 2, 4);
    });
    rejects("scalar access must cover the whole slot", [](SsaFunction& fn) {
        fn.blocks[0].instructions.back() = loadInst(2, TypeKind::I32, 0, 0, 1, 2);
    });
    rejects("load result type mismatch", [](SsaFunction& fn) {
        fn.blocks[0].instructions.back() = loadInst(2, TypeKind::Bool, 0, 0, 0, 4);
    });
    rejects("store value type mismatch", [](SsaFunction& fn) { fn.values[1] = TypeKind::Bool; });
    rejects("address value returned", [](SsaFunction& fn) { ret(fn, 0, true, 0); });
    const auto rejects_call = [&](const std::string& expected, const auto& mutate) {
        SsaFunction fn = base();
        mutate(fn);
        SsaProgram program =
            programOf(fn, {declaration("consume", {TypeKind::I32}, TypeKind::I32)});
        bool rejected = false;
        try {
            verifyOk(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find(expected) != std::string::npos;
            if (!rejected) {
                std::fprintf(stderr, "got instead: %s\n", error.what());
            }
        }
        assert(rejected);
    };
    rejects_call("address value passed to a call", [](SsaFunction& fn) {
        fn.values.push_back(TypeKind::I32);
        fn.value_class.push_back(SsaValueClass::Scalar);
        fn.blocks[0].instructions.push_back(call(3, "consume", {0}));
    });
    {
        // The class table is checked before normalisation, so verify the program directly.
        SsaProgram program = programOf(base());
        program.functions.front().value_class.pop_back();
        bool rejected = false;
        try {
            langc::ssa::verify(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find("SSA value class table size mismatch") !=
                       std::string::npos;
        }
        assert(rejected);
    }
    rejects("scalar slot size mismatch", [](SsaFunction& fn) { fn.slots[0].byte_size = 8; });
    const auto rejects_function = [&](const std::string& expected, SsaFunction&& fn) {
        SsaProgram program = programOf(fn);
        bool rejected = false;
        try {
            verifyOk(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find(expected) != std::string::npos;
            if (!rejected) {
                std::fprintf(stderr, "got instead: %s\n", error.what());
            }
        }
        assert(rejected);
    };
    {
        // A declared field offset that is not the canonical one is rejected outright.
        SsaFunction fn = function("agg_layout", {}, TypeKind::I32);
        SsaAggregate aggregate;
        aggregate.id = 0;
        aggregate.byte_size = 8;
        aggregate.alignment = 4;
        SsaField field;
        field.offset = 1;
        field.byte_size = 4;
        field.type = TypeKind::I32;
        aggregate.fields = {field, field};
        fn.aggregates.push_back(aggregate);
        SsaSlot slot;
        slot.id = 0;
        slot.byte_size = 8;
        slot.alignment = 4;
        slot.aggregate = 0;
        fn.slots.push_back(slot);
        fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
        fn.blocks[0].instructions.push_back(constInt(1, 3));
        fn.blocks[0].instructions.push_back(storeInst(0, 0, 1, 1, 4));
        ret(fn, 0, true, 1);
        finish(fn, 2);
        rejects_function("aggregate layout is not canonical", std::move(fn));
    }
    {
        // Aggregate accesses must name a whole field, not an arbitrary byte range.
        SsaFunction fn = function("agg_access", {}, TypeKind::I32);
        addAggregate(fn, {TypeKind::I32, TypeKind::I32});
        fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
        fn.blocks[0].instructions.push_back(constInt(1, 3));
        fn.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
        fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, 0, 0, 2, 4));
        ret(fn, 0, true, 2);
        finish(fn, 3);
        rejects_function("aggregate access is not an exact field", std::move(fn));
    }
    rejects("address value used as a scalar operand", [](SsaFunction& fn) {
        fn.values.push_back(TypeKind::I32);
        fn.value_class.push_back(SsaValueClass::Scalar);
        fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 0, 1));
    });
    rejects("phi operand is an address", [](SsaFunction& fn) {
        fn.values.push_back(TypeKind::I32);
        fn.value_class.push_back(SsaValueClass::Scalar);
        SsaPhi phi;
        phi.dest = 3;
        phi.type = TypeKind::I32;
        phi.incoming = {{1, 0}};
        fn.blocks[0].phis.push_back(phi);
    });
    // The effect declaration is verified against the derived table. The diagnostic names the
    // kind, the callee for a call, and both masks so a reader knows what to fix.
    {
        SsaFunction fn = base();
        SsaProgram program = programOf(fn);
        normalise(program);
        program.functions[0].blocks[0].instructions.back().effects = SsaEffect::None;
        bool rejected = false;
        try {
            langc::ssa::verify(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()) ==
                       "SSA instruction effect declaration mismatch in rules, Load: declared None "
                       "expected ReadMemory";
            if (!rejected) {
                std::fprintf(stderr, "effect text: %s\n", error.what());
            }
        }
        assert(rejected);
    }
    {
        SsaFunction caller = function("caller", {}, TypeKind::I32);
        caller.blocks[0].instructions.push_back(constInt(0, 1));
        caller.blocks[0].instructions.push_back(call(1, "callee", {0}));
        ret(caller, 0, true, 1);
        finish(caller, 2);
        SsaFunction callee = declaration("callee", {TypeKind::I32}, TypeKind::I32);
        SsaProgram program = programOf(caller, {callee});
        normalise(program);
        program.functions[0].blocks[0].instructions.back().effects = SsaEffect::None;
        bool rejected = false;
        try {
            langc::ssa::verify(program);
        } catch (const std::exception& error) {
            rejected = std::string(error.what()) ==
                       "SSA instruction effect declaration mismatch in caller calling callee, "
                       "Call: declared None expected "
                       "ReadMemory|WriteMemory|MayTrap|UnknownExternal";
            if (!rejected) {
                std::fprintf(stderr, "effect text: %s\n", error.what());
            }
        }
        assert(rejected);
    }
    // Five declaration failures, four distinct diagnostics: no single generic throw covers these.
    {
        const auto caller_fixture = [] {
            SsaFunction caller = function("caller", {}, TypeKind::I32);
            caller.blocks[0].instructions.push_back(constInt(0, 1));
            caller.blocks[0].instructions.push_back(call(1, "callee", {0}));
            ret(caller, 0, true, 1);
            finish(caller, 2);
            return caller;
        };
        const auto rejects_with = [](const SsaProgram& program, const std::string& expected) {
            try {
                langc::ssa::verify(program);
            } catch (const std::exception& error) {
                if (std::string(error.what()) == expected) {
                    return true;
                }
                std::fprintf(stderr, "got instead: %s\n", error.what());
            }
            return false;
        };
        // The unknown-callee arm is only reachable through the factory: the verifier's own
        // effect loop cannot report it once the callee is missing from call_effects.
        SsaFunction caller = caller_fixture();
        SsaProgram bare;
        bare.functions.push_back(caller);
        bool threw = false;
        try {
            (void)langc::ssa::effectsFor(bare, caller.blocks[0].instructions.back());
        } catch (const std::runtime_error& error) {
            threw = std::string(error.what()) == "SSA call to unknown function";
        }
        assert(threw);

        SsaFunction again = caller_fixture();
        SsaProgram duplicated =
            programOf(again, {declaration("callee", {TypeKind::I32}, TypeKind::I32)});
        duplicated.call_effects.push_back({1, SsaEffect::None});
        assert(rejects_with(duplicated, "SSA duplicate effect declaration"));

        SsaFunction third = caller_fixture();
        SsaProgram missing =
            programOf(third, {declaration("callee", {TypeKind::I32}, TypeKind::I32)});
        missing.call_effects.pop_back();
        assert(rejects_with(missing, "SSA call to callee has no effect declaration"));

        // The metadata table is checked program-wide, not only where a call reads it.
        SsaFunction fourth = caller_fixture();
        SsaProgram far = programOf(fourth, {declaration("callee", {TypeKind::I32}, TypeKind::I32)});
        far.call_effects.push_back({9, SsaEffect::None});
        assert(rejects_with(far, "SSA effect declaration function out of range"));

        // "unused" is never called, so only the program-wide scan can see its duplicate entry.
        SsaFunction fifth = caller_fixture();
        SsaProgram uncalled_duplicate =
            programOf(fifth, {declaration("callee", {TypeKind::I32}, TypeKind::I32),
                              declaration("unused", {}, TypeKind::I32)});
        uncalled_duplicate.call_effects.push_back({2, SsaEffect::None});
        assert(rejects_with(uncalled_duplicate, "SSA duplicate effect declaration"));
    }
    // The printer names the slot of every memory instruction.
    {
        const std::string text = opt::print(programOf(base()));
        assert(text.find("alloca slot0") != std::string::npos);
        assert(text.find("load i32 slot0") != std::string::npos);
        assert(text.find("store slot0") != std::string::npos);
    }
}

// std::string has no count-if, and <algorithm> already provides std::count on characters only.
std::size_t count_occurrences(const std::string& text, const std::string& needle) {
    std::size_t total = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size())) {
        ++total;
    }
    return total;
}

void testGvnDoesNotMergeMemory() {
    // Two identical loads separated by a store are not the same value: basic GVN must skip Load
    // and Store (03:313). The first load follows a diamond so cfg-merge cannot run its block
    // together with the store's, and the store's block cannot be merged into it either.
    SsaFunction fn = function("gvn_memory", {0}, TypeKind::I32, 6);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(2, 3));
    fn.blocks[0].instructions.push_back(storeInst(slot, 1, 2, 0, 4));
    branch(fn, 0, 0, 1, 2);
    jump(fn, 1, 3);
    jump(fn, 2, 3);
    fn.blocks[3].instructions.push_back(loadInst(3, TypeKind::I32, slot, 1, 0, 4));
    jump(fn, 3, 4);
    fn.blocks[4].instructions.push_back(constInt(4, 9));
    fn.blocks[4].instructions.push_back(storeInst(slot, 1, 4, 0, 4));
    jump(fn, 4, 5);
    fn.blocks[5].instructions.push_back(loadInst(5, TypeKind::I32, slot, 1, 0, 4));
    // Both loads feed the result, so DCE cannot hide a wrongly merged pair behind one of them.
    fn.blocks[5].instructions.push_back(binary(6, HirExpr::BinaryOp::Add, 3, 5));
    ret(fn, 5, true, 6);
    finish(fn, 7, {{0, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    const std::string after = opt::print(program);
    // Merging would leave a single load and add %v3, %v3.
    if (count_occurrences(after, "load i32 slot0") != 2) {
        std::fprintf(stderr, "AFTER:\n%s\n", after.c_str());
    }
    assert(count_occurrences(after, "load i32 slot0") == 2);
}

void testTypedProjectionAcceptsMemory() {
    // The driver projects the optimized program into the typed model and verifies it, so a
    // Store there must carry the stored value's type; Unit made every store-bearing program
    // fail with "SSA store malformed".
    SsaFunction scalar = function("project_scalar", {}, TypeKind::I32);
    addSlot(scalar, 4, TypeKind::I32);
    scalar.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    scalar.blocks[0].instructions.push_back(constInt(1, 7));
    scalar.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    scalar.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, 0, 0, 0, 4));
    ret(scalar, 0, true, 2);
    finish(scalar, 3);
    SsaProgram program = programOf(scalar);
    normalise(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    langc::typed_ssa::Program typed = langc::typed_ssa::fromSsa(program);
    langc::typed_ssa::verify(typed);

    SsaFunction aggregate = function("project_aggregate", {}, TypeKind::I32);
    addAggregate(aggregate, {TypeKind::I32, TypeKind::I32});
    aggregate.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    aggregate.blocks[0].instructions.push_back(constInt(1, 7));
    aggregate.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    aggregate.blocks[0].instructions.push_back(constInt(2, 8));
    aggregate.blocks[0].instructions.push_back(storeInst(0, 0, 2, 4, 4));
    aggregate.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, 0, 0, 4, 4));
    ret(aggregate, 0, true, 3);
    finish(aggregate, 4);
    SsaProgram fields = programOf(aggregate);
    normalise(fields);
    opt::optimize(fields, {opt::Level::O2, true, false, nullptr});
    langc::typed_ssa::verify(langc::typed_ssa::fromSsa(fields));
}

void testTypedProjectionBoolAndMixed() {
    // Round-4 m2: Bool slots and mixed aggregate fields are typed by element, not by width, and
    // no test covered them, so a mutant that forced I32 survived.
    SsaFunction flag = function("project_bool", {}, TypeKind::Bool);
    addSlot(flag, 1, TypeKind::Bool);
    flag.blocks[0].instructions.push_back(allocaInst(0, TypeKind::Bool, 0));
    SsaInst truth;
    truth.kind = SsaInst::Kind::ConstBool;
    truth.dest = 1;
    truth.type = TypeKind::Bool;
    truth.boolean = true;
    flag.blocks[0].instructions.push_back(truth);
    flag.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 1));
    flag.blocks[0].instructions.push_back(loadInst(2, TypeKind::Bool, 0, 0, 0, 1));
    ret(flag, 0, true, 2);
    finish(flag, 3, {{0, TypeKind::Bool}, {1, TypeKind::Bool}, {2, TypeKind::Bool}});
    SsaProgram bool_program = programOf(flag);
    normalise(bool_program);
    for (const opt::Level level : {opt::Level::O0, opt::Level::O2}) {
        SsaProgram copy = bool_program;
        opt::optimize(copy, {level, true, false, nullptr});
        langc::typed_ssa::verify(langc::typed_ssa::fromSsa(copy));
    }

    SsaFunction mixed = function("project_mixed", {}, TypeKind::Bool);
    addAggregate(mixed, {TypeKind::I32, TypeKind::Bool});
    mixed.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    mixed.blocks[0].instructions.push_back(constInt(1, 7));
    mixed.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    SsaInst falsehood;
    falsehood.kind = SsaInst::Kind::ConstBool;
    falsehood.dest = 2;
    falsehood.type = TypeKind::Bool;
    falsehood.boolean = false;
    mixed.blocks[0].instructions.push_back(falsehood);
    mixed.blocks[0].instructions.push_back(storeInst(0, 0, 2, 4, 1));
    mixed.blocks[0].instructions.push_back(loadInst(3, TypeKind::Bool, 0, 0, 4, 1));
    ret(mixed, 0, true, 3);
    finish(mixed, 4, {{2, TypeKind::Bool}, {3, TypeKind::Bool}});
    SsaProgram mixed_program = programOf(mixed);
    normalise(mixed_program);
    langc::typed_ssa::verify(langc::typed_ssa::fromSsa(mixed_program));
    opt::optimize(mixed_program, {opt::Level::O2, true, false, nullptr});
    langc::typed_ssa::verify(langc::typed_ssa::fromSsa(mixed_program));
}

[[maybe_unused]] void project_and_verify(SsaProgram program) {
    normalise(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    langc::typed_ssa::verify(langc::typed_ssa::fromSsa(program));
}

void testTypedProjectionCanonicalAggregates() {
    // Round-5 F3: canonical shapes with a Bool first field, three fields and one field. The
    // previous helper packed fields without per-field alignment, so these could not be built.
    SsaFunction bool_first = function("project_bool_first", {}, TypeKind::I32);
    addAggregate(bool_first, {TypeKind::Bool, TypeKind::I32});
    bool_first.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    SsaInst flag;
    flag.kind = SsaInst::Kind::ConstBool;
    flag.dest = 1;
    flag.type = TypeKind::Bool;
    flag.boolean = true;
    bool_first.blocks[0].instructions.push_back(flag);
    bool_first.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 1));
    bool_first.blocks[0].instructions.push_back(constInt(2, 9));
    bool_first.blocks[0].instructions.push_back(storeInst(0, 0, 2, 4, 4));
    bool_first.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, 0, 0, 4, 4));
    ret(bool_first, 0, true, 3);
    finish(bool_first, 4, {{1, TypeKind::Bool}});
    project_and_verify(programOf(bool_first));

    SsaFunction three = function("project_three_fields", {}, TypeKind::Bool);
    addAggregate(three, {TypeKind::I32, TypeKind::Bool, TypeKind::I32});
    three.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    three.blocks[0].instructions.push_back(constInt(1, 3));
    three.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    SsaInst middle;
    middle.kind = SsaInst::Kind::ConstBool;
    middle.dest = 2;
    middle.type = TypeKind::Bool;
    middle.boolean = false;
    three.blocks[0].instructions.push_back(middle);
    three.blocks[0].instructions.push_back(storeInst(0, 0, 2, 4, 1));
    three.blocks[0].instructions.push_back(constInt(3, 4));
    three.blocks[0].instructions.push_back(storeInst(0, 0, 3, 8, 4));
    three.blocks[0].instructions.push_back(loadInst(4, TypeKind::Bool, 0, 0, 4, 1));
    ret(three, 0, true, 4);
    finish(three, 5, {{2, TypeKind::Bool}, {4, TypeKind::Bool}});
    project_and_verify(programOf(three));

    SsaFunction one = function("project_one_field", {}, TypeKind::I32);
    addAggregate(one, {TypeKind::I32});
    one.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    one.blocks[0].instructions.push_back(constInt(1, 11));
    one.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    one.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, 0, 0, 0, 4));
    ret(one, 0, true, 2);
    finish(one, 3);
    project_and_verify(programOf(one));

    // A function whose result is Unit still projects: the store's type is the stored value.
    SsaFunction unit = function("project_unit", {}, TypeKind::Unit);
    addSlot(unit, 4, TypeKind::I32);
    unit.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    unit.blocks[0].instructions.push_back(constInt(1, 5));
    unit.blocks[0].instructions.push_back(storeInst(0, 0, 1, 0, 4));
    ret(unit, 0, false, 0);
    finish(unit, 2);
    project_and_verify(programOf(unit));

    // A zero-field aggregate is rejected by V2 rather than projected.
    SsaFunction empty = function("project_empty_aggregate", {}, TypeKind::Unit);
    SsaAggregate none;
    none.id = 0;
    none.byte_size = 0;
    none.alignment = 1;
    empty.aggregates.push_back(none);
    SsaSlot slot;
    slot.id = 0;
    slot.byte_size = 0;
    slot.alignment = 1;
    slot.aggregate = 0;
    empty.slots.push_back(slot);
    ret(empty, 0, false, 0);
    finish(empty, 1);
    bool rejected = false;
    try {
        langc::ssa::verify(programOf(empty));
    } catch (const std::runtime_error& error) {
        rejected = std::string(error.what()) == "SSA aggregate has no fields";
    }
    assert(rejected);
}

void testLoadValueIsNotFolded() {
    // A load has no pure value: SCCP must leave it Overdefined, so the phi that consumes it
    // cannot collapse to the other arm (03:313 - reads need an alias/effect proof).
    SsaFunction fn = function("load_phi", {0}, TypeKind::I32, 4);
    addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, 0));
    fn.blocks[0].instructions.push_back(constInt(2, 7));
    fn.blocks[0].instructions.push_back(storeInst(0, 1, 2, 0, 4));
    fn.blocks[0].instructions.push_back(storeInst(0, 1, 2, 0, 4)); // two stores: no promotion
    branch(fn, 0, 0, 1, 2);
    fn.blocks[1].instructions.push_back(loadInst(3, TypeKind::I32, 0, 1, 0, 4));
    jump(fn, 1, 3);
    fn.blocks[2].instructions.push_back(constInt(4, 99));
    jump(fn, 2, 3);
    SsaPhi phi;
    phi.dest = 5;
    phi.type = TypeKind::I32;
    phi.incoming = {{1, 3}, {2, 4}};
    fn.blocks[3].phis.push_back(phi);
    fn.blocks[3].instructions.push_back(constInt(6, 1));
    fn.blocks[3].instructions.push_back(binary(7, HirExpr::BinaryOp::Add, 5, 6));
    ret(fn, 3, true, 7);
    finish(fn, 8, {{0, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    normalise(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    // A folded add would prove the phi collapsed to the constant arm.
    assert(countKind(program, SsaInst::Kind::Load) == 1);
    assert(countKind(program, SsaInst::Kind::Binary) == 1);
    assert(program.functions[0].blocks[3].phis.size() == 1);
}

void testDceKeepsAlloca() {
    // A dead alloca still owns its slot (and the zero-initialisation store); dropping it
    // would leave Address values without an alloca and the verifier would reject the IR.
    SsaFunction fn = function("dead_slot", {}, TypeKind::I32);
    addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, 0));
    fn.blocks[0].instructions.push_back(constInt(1, 5));
    ret(fn, 0, true, 1);
    finish(fn, 2);
    SsaProgram program = programOf(fn);
    normalise(program);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Alloca) == 1);
}

void testSlotPromoteAcrossBlocks() {
    SsaFunction fn = function("promote_blocks", {}, TypeKind::I32, 2);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 5));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    jump(fn, 0, 1);
    fn.blocks[1].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 0, 4));
    ret(fn, 1, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Load) == 0);
    assert(countKind(program, SsaInst::Kind::Store) == 0);
}

void testSlotPromoteRejectsLoadBeforeStore() {
    // The load runs before the only store, so promotion would return the stored value early.
    SsaFunction fn = function("promote_early_load", {}, TypeKind::I32, 2);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(loadInst(1, TypeKind::I32, slot, 0, 0, 4));
    fn.blocks[0].instructions.push_back(constInt(2, 5));
    jump(fn, 0, 1);
    fn.blocks[1].instructions.push_back(storeInst(slot, 0, 2, 0, 4));
    ret(fn, 1, true, 1);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Load) == 1);
}

void testSlotPromoteDeclinesAggregate() {
    SsaFunction fn = function("promote_aggregate", {}, TypeKind::I32);
    const std::uint32_t slot = addAggregate(fn, {TypeKind::I32, TypeKind::I32});
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 7));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 4, 4));
    ret(fn, 0, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O1, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Load) == 1);
}

void testAliasModel() {
    SsaInst first = loadInst(1, TypeKind::I32, 0, 0, 0, 4);
    SsaInst second = loadInst(2, TypeKind::I32, 0, 1, 2, 4);
    SsaInst third = loadInst(3, TypeKind::I32, 1, 2, 0, 4);
    assert(opt::aliasOf(first, second) == opt::Alias::MayAlias);
    assert(opt::aliasOf(first, third) == opt::Alias::NoAlias);
    // Two accesses of one slot that do not overlap are NoAlias.
    SsaSlot slot;
    slot.id = 0;
    slot.byte_size = 8;
    slot.alignment = 4;
    slot.element = TypeKind::I32;
    SsaInst low = loadInst(1, TypeKind::I32, 0, 0, 0, 4);
    SsaInst high = loadInst(2, TypeKind::I32, 0, 0, 4, 4);
    assert(opt::aliasOf(low, high) == opt::Alias::NoAlias);
    // Same slot, same offset and width is the same bytes.
    assert(opt::aliasOf(first, loadInst(5, TypeKind::I32, 0, 0, 0, 4)) == opt::Alias::MustAlias);
    // Non-memory operands make no promise.
    assert(opt::aliasOf(constInt(4, 0), second) == opt::Alias::MayAlias);
}

void testSlotPromoteSingleStore() {
    SsaFunction fn = function("promote", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 5));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 0, 4));
    ret(fn, 0, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    std::ostringstream dump;
    opt::optimize(program, {opt::Level::O1, true, true, &dump});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Store) == 0);
    assert(countKind(program, SsaInst::Kind::Load) == 0);

    // Two stores: promotion must decline and keep the memory form intact.
    SsaFunction twice = function("promote_twice", {}, TypeKind::I32);
    const std::uint32_t slot2 = addSlot(twice, 4, TypeKind::I32);
    twice.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot2));
    twice.blocks[0].instructions.push_back(constInt(1, 5));
    twice.blocks[0].instructions.push_back(storeInst(slot2, 0, 1, 0, 4));
    twice.blocks[0].instructions.push_back(constInt(3, 6));
    twice.blocks[0].instructions.push_back(storeInst(slot2, 0, 3, 0, 4));
    twice.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot2, 0, 0, 4));
    ret(twice, 0, true, 2);
    finish(twice, 4);
    SsaProgram twice_program = programOf(twice);
    std::ostringstream dump2;
    opt::optimize(twice_program, {opt::Level::O1, true, true, &dump2});
    verifyOk(twice_program);
    assert(countKind(twice_program, SsaInst::Kind::Load) == 1);
}

void testStoreForwardSameBlock() {
    SsaFunction fn = function("forward", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 9));
    fn.blocks[0].instructions.push_back(constInt(3, 0));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 0, 4));
    // The call is a barrier: the load after it must not be forwarded.
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(call(4, "touch", {}));
    fn.blocks[0].instructions.push_back(loadInst(5, TypeKind::I32, slot, 0, 0, 4));
    ret(fn, 0, true, 5);
    finish(fn, 6);
    SsaProgram program = programOf(fn, {declaration("touch", {}, TypeKind::I32)});
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Store) <= 1);
    // The forwarded load is gone; the load after the call survives.
    assert(countKind(program, SsaInst::Kind::Load) == 1);
}

void testLoadCseSameBlock() {
    SsaFunction fn = function("lcse", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(loadInst(1, TypeKind::I32, slot, 0, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(2, TypeKind::I32, slot, 0, 0, 4));
    fn.blocks[0].instructions.push_back(binary(3, HirExpr::BinaryOp::Add, 1, 2));
    ret(fn, 0, true, 3);
    finish(fn, 4);
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Load) == 1);
}

void testDeadStoreEliminationSameBlock() {
    SsaFunction fn = function("dse", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 1));
    fn.blocks[0].instructions.push_back(constInt(2, 2));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 2, 0, 4));
    fn.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, slot, 0, 0, 4));
    ret(fn, 0, true, 3);
    finish(fn, 4);
    SsaProgram program = programOf(fn);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Store) <= 1);
    assert(countKind(program, SsaInst::Kind::Load) == 0);
}

void testDeadStoreRespectsCall() {
    // The call may observe the slot between the two stores, so neither store is dead.
    SsaFunction fn = function("dse_call", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 1));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(call(2, "touch", {}));
    fn.blocks[0].instructions.push_back(constInt(3, 2));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 3, 0, 4));
    ret(fn, 0, true, 2);
    finish(fn, 4);
    SsaProgram program = programOf(fn, {declaration("touch", {}, TypeKind::I32)});
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Store) == 2);
}

void testStoreIsDceRoot() {
    // DCE keeps every store: with no observer in the substrate, removal is still DCE's call, and
    // only a later identical store may kill an earlier one.
    SsaFunction fn = function("store_root", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 42));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(constInt(2, 3));
    ret(fn, 0, true, 2);
    finish(fn, 3);
    SsaProgram program = programOf(fn);
    verifyOk(program);
    normalise(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Store) == 1);
    assert(countKind(program, SsaInst::Kind::Alloca) == 1);
}

void testSroaSplitsAggregateSlot() {
    SsaFunction fn = function("sroa", {}, TypeKind::I32);
    const std::uint32_t slot = addAggregate(fn, {TypeKind::I32, TypeKind::I32});
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(1, 4));
    fn.blocks[0].instructions.push_back(constInt(2, 7));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 1, 0, 4));
    fn.blocks[0].instructions.push_back(storeInst(slot, 0, 2, 4, 4));
    fn.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, slot, 0, 4, 4));
    ret(fn, 0, true, 3);
    finish(fn, 4);
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    for (const SsaFunction& result : program.functions) {
        for (const SsaBlock& block : result.blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Store) {
                    assert(result.slots[inst.slot].aggregate == kNoValue);
                    assert(inst.offset == 0);
                }
            }
        }
    }
}

void testLoadCseRespectsCall() {
    // A call is a memory writer, so the second load must not be merged with the first one. The
    // first load has no preceding store, so store forwarding cannot remove it first.
    SsaFunction fn = function("lcse_call", {}, TypeKind::I32);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(0, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(loadInst(1, TypeKind::I32, slot, 0, 0, 4));
    fn.blocks[0].instructions.push_back(call(2, "touch", {}));
    fn.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, slot, 0, 0, 4));
    fn.blocks[0].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 1, 3));
    ret(fn, 0, true, 4);
    finish(fn, 5);
    SsaProgram program = programOf(fn, {declaration("touch", {}, TypeKind::I32)});
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    assert(countKind(program, SsaInst::Kind::Load) == 2);
}

void testLoadLicmRespectsStore() {
    // The loop writes the slot it reads, so the header load must stay inside the loop. The stores
    // outside the loop keep slot promotion from consuming the load first.
    SsaFunction fn = function("load_licm_store", {0}, TypeKind::I32, 4);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(2, 1));
    fn.blocks[0].instructions.push_back(storeInst(slot, 1, 2, 0, 4));
    jump(fn, 0, 1);
    fn.blocks[1].phis.push_back(SsaPhi{3, TypeKind::I32, {{0, 2}, {2, 4}}});
    fn.blocks[1].instructions.push_back(loadInst(5, TypeKind::I32, slot, 1, 0, 4));
    branch(fn, 1, 0, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 3, 2));
    fn.blocks[2].instructions.push_back(storeInst(slot, 1, 4, 0, 4));
    jump(fn, 2, 1);
    fn.blocks[3].instructions.push_back(constInt(6, 0));
    fn.blocks[3].instructions.push_back(storeInst(slot, 1, 6, 0, 4));
    ret(fn, 3, true, 5);
    finish(fn, 7, {{0, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& result = program.functions[0];
    std::size_t loads = 0;
    for (const SsaBlock& block : result.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind != SsaInst::Kind::Load) {
                continue;
            }
            ++loads;
            // A hoisted load would sit in the block that jumps into the loop header.
            if (block.terminator.kind == SsaTerminator::Kind::Jump) {
                assert(result.blocks[block.terminator.target].phis.empty());
            }
        }
    }
    assert(loads == 1);
}

void testLoadLicmRespectsCall() {
    // A call may write the slot, so the header load must not cross it. The two stores outside the
    // loop keep slot promotion from consuming the load first.
    SsaFunction fn = function("load_licm_call", {0}, TypeKind::I32, 4);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(2, 1));
    fn.blocks[0].instructions.push_back(storeInst(slot, 1, 2, 0, 4));
    jump(fn, 0, 1);
    fn.blocks[1].phis.push_back(SsaPhi{3, TypeKind::I32, {{0, 2}, {2, 4}}});
    fn.blocks[1].instructions.push_back(loadInst(5, TypeKind::I32, slot, 1, 0, 4));
    branch(fn, 1, 0, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 3, 2));
    fn.blocks[2].instructions.push_back(call(6, "touch", {4}));
    jump(fn, 2, 1);
    fn.blocks[3].instructions.push_back(constInt(7, 0));
    fn.blocks[3].instructions.push_back(storeInst(slot, 1, 7, 0, 4));
    ret(fn, 3, true, 5);
    finish(fn, 8, {{0, TypeKind::Bool}});
    SsaProgram program = programOf(fn, {declaration("touch", {TypeKind::I32}, TypeKind::I32)});
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& result = program.functions[0];
    std::size_t loads = 0;
    for (const SsaBlock& block : result.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind != SsaInst::Kind::Load) {
                continue;
            }
            ++loads;
            if (block.terminator.kind == SsaTerminator::Kind::Jump) {
                assert(result.blocks[block.terminator.target].phis.empty());
            }
        }
    }
    assert(loads == 1);
}

void testLoadLicmHoistsInvariantLoad() {
    // The slot is written before the loop and in the exit block, so slot promotion declines and
    // no store remains inside the loop: the loop-body load is hoistable.
    SsaFunction fn = function("load_licm", {0}, TypeKind::I32, 4);
    const std::uint32_t slot = addSlot(fn, 4, TypeKind::I32);
    fn.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, slot));
    fn.blocks[0].instructions.push_back(constInt(2, 1));
    fn.blocks[0].instructions.push_back(storeInst(slot, 1, 2, 0, 4));
    jump(fn, 0, 1);
    fn.blocks[1].phis.push_back(SsaPhi{3, TypeKind::I32, {{0, 2}, {2, 4}}});
    fn.blocks[1].instructions.push_back(loadInst(5, TypeKind::I32, slot, 1, 0, 4));
    branch(fn, 1, 0, 2, 3);
    fn.blocks[2].instructions.push_back(binary(4, HirExpr::BinaryOp::Add, 3, 2));
    jump(fn, 2, 1);
    fn.blocks[3].instructions.push_back(constInt(6, 0));
    fn.blocks[3].instructions.push_back(storeInst(slot, 1, 6, 0, 4));
    ret(fn, 3, true, 5);
    finish(fn, 7, {{0, TypeKind::Bool}});
    SsaProgram program = programOf(fn);
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    const SsaFunction& result = program.functions[0];
    for (const SsaBlock& block : result.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.kind != SsaInst::Kind::Load) {
                continue;
            }
            // A hoisted load lives in a block that jumps straight to the loop header.
            bool into_header = false;
            if (block.terminator.kind == SsaTerminator::Kind::Jump) {
                const SsaBlock& target = result.blocks[block.terminator.target];
                into_header = !target.phis.empty();
            }
            assert(into_header);
        }
    }
}

void testInlineRefusesSlotCallee() {
    SsaFunction callee = function("with_slot", {0}, TypeKind::I32);
    const std::uint32_t slot = addSlot(callee, 4, TypeKind::I32);
    callee.blocks[0].instructions.push_back(allocaInst(1, TypeKind::I32, slot));
    callee.blocks[0].instructions.push_back(storeInst(slot, 1, 0, 0, 4));
    // The call keeps the store from being forwarded, and the second store keeps promotion
    // from seeing a single dominating store, so the slot survives and inlining must refuse.
    callee.blocks[0].instructions.push_back(call(2, "touch", {}));
    callee.blocks[0].instructions.push_back(loadInst(3, TypeKind::I32, slot, 1, 0, 4));
    callee.blocks[0].instructions.push_back(constInt(4, 7));
    callee.blocks[0].instructions.push_back(storeInst(slot, 1, 4, 0, 4));
    ret(callee, 0, true, 3);
    finish(callee, 5);

    SsaFunction caller = function("calls_slot", {}, TypeKind::I32);
    caller.blocks[0].instructions.push_back(constInt(3, 5));
    caller.blocks[0].instructions.push_back(call(0, "with_slot", {3}));
    caller.blocks[0].instructions.push_back(call(1, "with_slot", {3}));
    caller.blocks[0].instructions.push_back(binary(2, HirExpr::BinaryOp::Add, 0, 1));
    ret(caller, 0, true, 2);
    finish(caller, 4);

    SsaProgram program = programOf(caller, {callee, declaration("touch", {}, TypeKind::I32)});
    verifyOk(program);
    opt::optimize(program, {opt::Level::O2, true, false, nullptr});
    verifyOk(program);
    std::size_t calls = 0;
    for (const SsaBlock& block : program.functions[0].blocks) {
        for (const SsaInst& inst : block.instructions) {
            calls += inst.kind == SsaInst::Kind::Call && inst.callee == "with_slot" ? 1U : 0U;
        }
    }
    assert(calls == 2);
}

void run(const char* name, void (*fn)()) {
    try {
        fn();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAILED %s: %s\n", name, error.what());
        std::abort();
    }
}

int main() {
    run("testContractsDeclared", testContractsDeclared);
    run("testConstantFoldKeepsTraps", testConstantFoldKeepsTraps);
    run("testSccpFoldsBranchAndBlocks", testSccpFoldsBranchAndBlocks);
    run("testDceKeepsCallsAndReturns", testDceKeepsCallsAndReturns);
    run("testGvnDominatorScoped", testGvnDominatorScoped);
    run("testGvnMergesDominatedRuns", testGvnMergesDominatedRuns);
    run("testDeadTrapsSurvive", testDeadTrapsSurvive);
    run("testParamPhiIsNotFolded", testParamPhiIsNotFolded);
    run("testDeadPhiKeepsIncoming", testDeadPhiKeepsIncoming);
    run("testDeadTrapsAllFamiliesSurvive", testDeadTrapsAllFamiliesSurvive);
    run("testMergeKeepsLoopEntry", testMergeKeepsLoopEntry);
    run("testRandomizedIrInvariants", testRandomizedIrInvariants);
    run("testVerifierRejectsBrokenIr", testVerifierRejectsBrokenIr);
    run("testSccpFoldsEqualArmPhi", testSccpFoldsEqualArmPhi);
    run("testSccpUsesExecutableEdges", testSccpUsesExecutableEdges);
    run("testInstructionCombineIdentities", testInstructionCombineIdentities);
    run("testO0IsNoOp", testO0IsNoOp);
    run("testDumpAndStats", testDumpAndStats);
    run("testDeterministic", testDeterministic);
    run("testPrinterFormat", testPrinterFormat);
    run("testLoopAnalysisPreheader", testLoopAnalysisPreheader);
    run("testLicmHoistsInvariantCast", testLicmHoistsInvariantCast);
    run("testIvSimplifiesBoundedComparison", testIvSimplifiesBoundedComparison);
    run("testStrengthReductionAccumulates", testStrengthReductionAccumulates);
    run("testStrengthReduceSkipsSelfLoopHeader", testStrengthReduceSkipsSelfLoopHeader);
    run("testInlineSkipsDuplicateNames", testInlineSkipsDuplicateNames);
    run("testInlineSkipsEntryPhi", testInlineSkipsEntryPhi);
    run("testLoopWithMultipleOutsideSkipped", testLoopWithMultipleOutsideSkipped);
    run("testAdceRemovesDeadDiamond", testAdceRemovesDeadDiamond);
    run("testInliningClonesCall", testInliningClonesCall);
    run("testInliningTailWrapper", testInliningTailWrapper);
    run("testIvKeepsHeaderComparison", testIvKeepsHeaderComparison);
    run("testIvKeepsEqNeInteriorConstant", testIvKeepsEqNeInteriorConstant);
    run("testInlineUnreachableCallee", testInlineUnreachableCallee);
    run("testSingleSiteNonTailNotInlined", testSingleSiteNonTailNotInlined);
    run("testInlineRetargetsSuccessorPhi", testInlineRetargetsSuccessorPhi);
    run("testInlineRetargetsSuccessorPhiBranch", testInlineRetargetsSuccessorPhiBranch);
    run("testAdceSkipsJoinWithPhi", testAdceSkipsJoinWithPhi);
    run("testMemoryIrRoundTrip", testMemoryIrRoundTrip);
    run("testRandomizedMemoryInvariants", testRandomizedMemoryInvariants);
    run("testGvnDoesNotMergeMemory", testGvnDoesNotMergeMemory);
    run("testVerifierMemoryRules", testVerifierMemoryRules);
    run("testAliasModel", testAliasModel);
    run("testSlotPromoteSingleStore", testSlotPromoteSingleStore);
    run("testTypedProjectionAcceptsMemory", testTypedProjectionAcceptsMemory);
    run("testTypedProjectionBoolAndMixed", testTypedProjectionBoolAndMixed);
    run("testTypedProjectionCanonicalAggregates", testTypedProjectionCanonicalAggregates);
    run("testLoadValueIsNotFolded", testLoadValueIsNotFolded);
    run("testDceKeepsAlloca", testDceKeepsAlloca);
    run("testSlotPromoteAcrossBlocks", testSlotPromoteAcrossBlocks);
    run("testSlotPromoteRejectsLoadBeforeStore", testSlotPromoteRejectsLoadBeforeStore);
    run("testSlotPromoteDeclinesAggregate", testSlotPromoteDeclinesAggregate);
    run("testStoreForwardSameBlock", testStoreForwardSameBlock);
    run("testLoadCseSameBlock", testLoadCseSameBlock);
    run("testDeadStoreEliminationSameBlock", testDeadStoreEliminationSameBlock);
    run("testDeadStoreRespectsCall", testDeadStoreRespectsCall);
    run("testStoreIsDceRoot", testStoreIsDceRoot);
    run("testSroaSplitsAggregateSlot", testSroaSplitsAggregateSlot);
    run("testLoadCseRespectsCall", testLoadCseRespectsCall);
    run("testLoadLicmRespectsStore", testLoadLicmRespectsStore);
    run("testLoadLicmRespectsCall", testLoadLicmRespectsCall);
    run("testLoadLicmHoistsInvariantLoad", testLoadLicmHoistsInvariantLoad);
    run("testInlineRefusesSlotCallee", testInlineRefusesSlotCallee);
    return 0;
}
