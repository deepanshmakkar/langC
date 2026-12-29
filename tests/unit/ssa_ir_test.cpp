#include "langc/ssa/provenance.h"
#include "langc/ssa/typed_ir.h"
#include <map>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace langc::typed_ssa;

TypePtr i32() {
    return scalar(Type::Kind::I32);
}
TypePtr u32() {
    return scalar(Type::Kind::U32);
}
TypePtr usize() {
    return scalar(Type::Kind::Usize);
}
TypePtr boolean() {
    return scalar(Type::Kind::Bool);
}
TypePtr unit() {
    return scalar(Type::Kind::Unit);
}

Function function(std::string name, std::vector<TypePtr> parameter_types, TypePtr result,
                  std::uint32_t blocks = 1) {
    Function fn;
    fn.name = std::move(name);
    fn.parameters.resize(parameter_types.size());
    for (std::size_t index = 0; index < parameter_types.size(); ++index) {
        fn.parameters[index].value = static_cast<std::uint32_t>(fn.values.size());
        fn.parameters[index].source_index = static_cast<std::uint32_t>(index);
        fn.values.push_back(std::move(parameter_types[index]));
    }
    fn.result = std::move(result);
    std::vector<Type> signature_parameters;
    signature_parameters.reserve(fn.values.size());
    for (const auto& value : fn.values) {
        signature_parameters.push_back(*value);
    }
    fn.signature = function_type(std::move(signature_parameters), *fn.result);
    fn.blocks.resize(blocks);
    for (std::uint32_t index = 0; index < blocks; ++index) {
        fn.blocks[index].id = index;
    }
    fn.entry = 0;
    return fn;
}

std::uint32_t value(Function& fn, TypePtr type) {
    const std::uint32_t id = static_cast<std::uint32_t>(fn.values.size());
    fn.values.push_back(std::move(type));
    return id;
}

void ret(Function& fn, std::uint32_t block, std::uint32_t result) {
    fn.blocks[block].terminator.kind = TerminatorKind::Ret;
    fn.blocks[block].terminator.value = result;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void branch(Function& fn, std::uint32_t block, std::uint32_t condition, std::uint32_t yes,
            std::uint32_t no) {
    fn.blocks[block].terminator.kind = TerminatorKind::CondBr;
    fn.blocks[block].terminator.condition = condition;
    fn.blocks[block].terminator.true_target = yes;
    fn.blocks[block].terminator.false_target = no;
}

void jump(Function& fn, std::uint32_t block, std::uint32_t target) {
    fn.blocks[block].terminator.kind = TerminatorKind::Br;
    fn.blocks[block].terminator.target = target;
}

Instruction instruction(Opcode opcode, TypePtr type, std::vector<std::uint32_t> results,
                        std::vector<std::uint32_t> operands) {
    Instruction result;
    result.opcode = opcode;
    result.type = std::move(type);
    result.results = std::move(results);
    result.operands = std::move(operands);
    return result;
}

void expectThrowContaining(const Function& fn, const std::string& expected) {
    bool threw = false;
    try {
        verify(fn);
    } catch (const std::runtime_error& error) {
        threw = true;
        if (std::string(error.what()).find(expected) == std::string::npos) {
            std::fprintf(stderr, "unexpected diagnostic in %s: expected '%s', got '%s'\n",
                         fn.name.c_str(), expected.c_str(), error.what());
        }
        assert(std::string(error.what()).find(expected) != std::string::npos);
    }
    if (!threw) {
        std::fprintf(stderr, "no throw: %s (expected %s)\n", fn.name.c_str(), expected.c_str());
    }
    assert(threw);
}

void expectThrow(const Function& fn) {
    // Smoke coverage for opcode shape/effect handling only. Per-family positive and
    // negative cases (enum proof, provenance, aliasing, memcpy) live in the tests above.
    bool threw = false;
    try {
        verify(fn);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testProgramAndIntegerFamilies() {
    Function fn = function("arith", {i32(), i32()}, i32());
    const std::uint32_t lhs = fn.parameters[0].value;
    const std::uint32_t rhs = fn.parameters[1].value;
    const std::uint32_t sum = value(fn, i32());
    fn.blocks[0].instructions.push_back(instruction(Opcode::IaddWrap, i32(), {sum}, {lhs, rhs}));
    fn.blocks[0].instructions.back().effects = Effect::None;
    const std::uint32_t bit = value(fn, i32());
    fn.blocks[0].instructions.push_back(instruction(Opcode::And, i32(), {bit}, {sum, lhs}));
    const std::uint32_t flag = value(fn, boolean());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Icmp, boolean(), {flag}, {bit, rhs}));
    fn.blocks[0].instructions.back().predicate = Predicate::Slt;
    const std::uint32_t selected = value(fn, i32());
    fn.blocks[0].instructions.push_back(
        instruction(Opcode::Select, i32(), {selected}, {flag, bit, rhs}));
    ret(fn, 0, selected);
    Program program;
    program.functions.push_back(fn);
    verify(program);
}

void testCheckedGuardAndTrap() {
    Function fn = function("checked", {i32(), i32()}, i32(), 3);
    const std::uint32_t lhs = fn.parameters[0].value;
    const std::uint32_t rhs = fn.parameters[1].value;
    const std::uint32_t result = value(fn, i32());
    const std::uint32_t valid = value(fn, boolean());
    Instruction add = instruction(Opcode::IaddChecked, i32(), {result, valid}, {lhs, rhs});
    add.effects = Effect::MayTrap;
    add.may_trap = true;
    add.guard = 0;
    fn.blocks[0].instructions.push_back(add);
    fn.guards.push_back(Guard{0, GuardKind::Overflow, valid, 0, 1});
    branch(fn, 0, valid, 1, 2);
    ret(fn, 1, result);
    fn.blocks[2].terminator.kind = TerminatorKind::Trap;
    fn.blocks[2].terminator.trap_kind = GuardKind::Overflow;
    verify(fn);

    Function bad = fn;
    bad.blocks[2].terminator.trap_kind = GuardKind::DivisionByZero;
    expectThrow(bad);
}

void testDivisionAndShiftGuards() {
    Function fn = function("div", {i32(), i32()}, i32(), 3);
    const std::uint32_t lhs = fn.parameters[0].value;
    const std::uint32_t rhs = fn.parameters[1].value;
    const std::uint32_t result = value(fn, i32());
    const std::uint32_t valid = value(fn, boolean());
    Instruction div = instruction(Opcode::SdivChecked, i32(), {result, valid}, {lhs, rhs});
    div.effects = Effect::MayTrap;
    div.may_trap = true;
    div.guard = 0;
    fn.blocks[0].instructions.push_back(div);
    fn.guards.push_back(Guard{0, GuardKind::DivisionByZero, valid, 0, 1});
    branch(fn, 0, valid, 1, 2);
    ret(fn, 1, result);
    fn.blocks[2].terminator.kind = TerminatorKind::Trap;
    fn.blocks[2].terminator.trap_kind = GuardKind::DivisionByZero;
    verify(fn);
}

void testFloatingAndCasts() {
    Function fn = function("float", {scalar(Type::Kind::F64), u32()}, boolean());
    const std::uint32_t f = fn.parameters[0].value;
    const std::uint32_t integer = fn.parameters[1].value;
    const std::uint32_t sum = value(fn, scalar(Type::Kind::F64));
    fn.blocks[0].instructions.push_back(
        instruction(Opcode::Fadd, scalar(Type::Kind::F64), {sum}, {f, f}));
    const std::uint32_t cmp = value(fn, boolean());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Fcmp, boolean(), {cmp}, {sum, f}));
    fn.blocks[0].instructions.back().predicate = Predicate::Une;
    const std::uint32_t wide = value(fn, scalar(Type::Kind::U64));
    fn.blocks[0].instructions.push_back(
        instruction(Opcode::Zext, scalar(Type::Kind::U64), {wide}, {integer}));
    const std::uint32_t as_float = value(fn, scalar(Type::Kind::F64));
    fn.blocks[0].instructions.push_back(
        instruction(Opcode::Uitofp, scalar(Type::Kind::F64), {as_float}, {wide}));
    ret(fn, 0, cmp);
    verify(fn);
}

void testAggregateMemoryAndAddresses() {
    auto pair = aggregate("Pair", {*i32(), *i32()});
    auto pair_ptr = pointer(pair, true);
    Function fn = function("aggregate", {pair_ptr}, unit());
    const std::uint32_t base = fn.parameters[0].value;
    const std::uint32_t field = value(fn, pointer(i32(), true));
    Instruction addr = instruction(Opcode::FieldAddr, pointer(i32(), true), {field}, {base});
    addr.field_index = 1;
    fn.blocks[0].instructions.push_back(addr);
    const std::uint32_t loaded = value(fn, i32());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Load, i32(), {loaded}, {field}));
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory;
    fn.blocks[0].instructions.push_back(instruction(Opcode::Store, i32(), {}, {field, loaded}));
    fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
    fn.blocks[0].terminator.kind = TerminatorKind::Ret;
    verify(fn);

    Function bad = fn;
    bad.blocks[0].instructions.back().effects = Effect::None;
    expectThrow(bad);
}

void testBoundsProofDominance() {
    Function fn = function("bounds", {pointer(i32(), false), usize()}, pointer(i32(), false), 3);
    const std::uint32_t base = fn.parameters[0].value;
    const std::uint32_t index = fn.parameters[1].value;
    const std::uint32_t length = value(fn, usize());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Iconst, usize(), {length}, {}));
    const std::uint32_t valid = value(fn, boolean());
    Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
    check.guard = 0;
    check.base_token = 7;
    fn.blocks[0].instructions.push_back(check);
    fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
    branch(fn, 0, valid, 1, 2);
    const std::uint32_t element = value(fn, pointer(i32(), false));
    Instruction element_addr =
        instruction(Opcode::ElementAddr, pointer(i32(), false), {element}, {base, index});
    element_addr.proof = 0;
    element_addr.base_token = 7;
    fn.blocks[1].instructions.push_back(element_addr);
    ret(fn, 1, element);
    fn.blocks[2].terminator.kind = TerminatorKind::Trap;
    fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
    fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue});
    verify(fn);

    Function bad = fn;
    bad.proofs[0].index = length;
    expectThrow(bad);
}

void testFatReferenceBundleAndPairPhi() {
    Function fn =
        function("fat", {pointer(i32(), false), usize(), pointer(i32(), false), usize(), boolean()},
                 unit(), 4);
    const std::uint32_t p1 = fn.parameters[0].value;
    const std::uint32_t l1 = fn.parameters[1].value;
    const std::uint32_t p2 = fn.parameters[2].value;
    const std::uint32_t l2 = fn.parameters[3].value;
    const std::uint32_t condition = fn.parameters[4].value;
    branch(fn, 0, condition, 1, 2);
    jump(fn, 1, 3);
    jump(fn, 2, 3);
    const std::uint32_t data_phi = value(fn, pointer(i32(), false));
    const std::uint32_t length_phi = value(fn, usize());
    Phi data;
    data.dest = data_phi;
    data.type = pointer(i32(), false);
    data.incoming = {{1, p1}, {2, p2}};
    data.carrier = 0;
    Phi length;
    length.dest = length_phi;
    length.type = usize();
    length.incoming = {{1, l1}, {2, l2}};
    length.carrier = 0;
    fn.blocks[3].phis = {data, length};
    fn.blocks[3].terminator.kind = TerminatorKind::Ret;
    fn.fat_carriers.push_back(FatCarrier{
        0, data_phi, length_phi, i32(), false, false, 12, {3}, true, data_phi, length_phi});
    verify(fn);

    Function bad = fn;
    bad.fat_carriers[0].length = data_phi;
    expectThrow(bad);
}

void testCallsAndDebug() {
    Function callee = function("add", {i32(), i32()}, i32());
    const std::uint32_t lhs = callee.parameters[0].value;
    const std::uint32_t rhs = callee.parameters[1].value;
    const std::uint32_t sum = value(callee, i32());
    callee.blocks[0].instructions.push_back(
        instruction(Opcode::IaddWrap, i32(), {sum}, {lhs, rhs}));
    ret(callee, 0, sum);

    Function caller = function("call", {i32(), i32()}, i32());
    const std::uint32_t result = value(caller, i32());
    Instruction call = instruction(Opcode::CallDirect, i32(), {result},
                                   {caller.parameters[0].value, caller.parameters[1].value});
    call.callee = "add";
    call.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    call.may_trap = true;
    caller.blocks[0].instructions.push_back(call);
    Instruction debug = instruction(Opcode::DbgValue, unit(), {}, {result});
    debug.source_location = "test.lang:1:1";
    caller.blocks[0].instructions.push_back(debug);
    ret(caller, 0, result);

    Program program;
    program.functions = {callee, caller};
    verify(program);

    caller.blocks[0].instructions[0].operands = {lhs};
    program.functions[1] = caller;
    bool threw = false;
    try {
        verify(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);

    const TypePtr callee_signature = function_type({*i32()}, *i32());
    Function indirect = function("indirect", {pointer(callee_signature, false), i32()}, i32());
    const std::uint32_t clean_callee = indirect.parameters[0].value;
    const std::uint32_t clean_argument = indirect.parameters[1].value;
    const std::uint32_t indirect_result = value(indirect, i32());
    Instruction indirect_call =
        instruction(Opcode::CallIndirect, i32(), {indirect_result}, {clean_callee, clean_argument});
    indirect_call.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    indirect_call.may_trap = true;
    indirect.blocks[0].instructions.push_back(indirect_call);
    ret(indirect, 0, indirect_result);
    verify(indirect);

    Function bad_indirect = function("indirect_bad", {i32(), i32()}, i32());
    const std::uint32_t integer_callee = bad_indirect.parameters[0].value;
    const std::uint32_t integer_argument = bad_indirect.parameters[1].value;
    const std::uint32_t bad_result = value(bad_indirect, i32());
    Instruction bad_call =
        instruction(Opcode::CallIndirect, i32(), {bad_result}, {integer_callee, integer_argument});
    bad_call.effects = Effect::ReadMemory | Effect::WriteMemory;
    bad_indirect.blocks[0].instructions.push_back(bad_call);
    ret(bad_indirect, 0, bad_result);
    expectThrowContaining(bad_indirect, "function pointer");
}

void testCfgDominatorsLivenessAndPhis() {
    Function fn = function("diamond", {boolean()}, unit(), 4);
    const std::uint32_t condition = fn.parameters[0].value;
    branch(fn, 0, condition, 1, 2);
    jump(fn, 1, 3);
    jump(fn, 2, 3);
    fn.blocks[3].terminator.kind = TerminatorKind::Ret;

    CfgAnalysis cfg = analyzeCfg(fn);
    assert(cfg.predecessors[3].size() == 2);
    assert(cfg.reachable[3]);
    assert(cfg.dominators[3][0] == 1);
    assert(cfg.dominators[1][0] == 1);
    assert(!cfg.dominators[1][2]);

    Variable variable;
    variable.name = "x";
    variable.definitions = {1, 2};
    const auto placements = placePhis(fn, {variable});
    assert(placements.size() == 1 && placements[0].block == 3);

    Variable loop_variable;
    loop_variable.name = "i";
    loop_variable.definitions = {0, 2};
    assert(!placePhis(fn, {loop_variable}).empty());
}

void testLoopAndIrreducibleCfg() {
    Function loop = function("loop", {}, unit(), 3);
    jump(loop, 0, 1);
    branch(loop, 1, value(loop, boolean()), 2, 2);
    jump(loop, 2, 1);
    CfgAnalysis cfg = analyzeCfg(loop);
    assert(cfg.reachable[1] && cfg.reachable[2]);
    assert(cfg.dominators[1][0] && cfg.dominators[2][1]);

    Function irregular = function("irreducible", {}, unit(), 4);
    irregular.blocks[0].terminator.kind = TerminatorKind::CondBr;
    irregular.blocks[0].terminator.condition = value(irregular, boolean());
    irregular.blocks[0].terminator.true_target = 1;
    irregular.blocks[0].terminator.false_target = 2;
    jump(irregular, 1, 2);
    branch(irregular, 2, value(irregular, boolean()), 1, 3);
    irregular.blocks[3].terminator.kind = TerminatorKind::Ret;
    cfg = analyzeCfg(irregular);
    assert(cfg.reachable[1] && cfg.reachable[2]);
    assert(cfg.dominators[3][0]);
}

void testPhiDestructionCycles() {
    const auto cycle =
        destroyPhi(std::vector<std::pair<std::string, std::string>>{{"a", "b"}, {"b", "a"}});
    assert(cycle.size() == 3);
    assert(cycle[0].temporary || cycle[1].temporary || cycle[2].temporary);
    const auto three = destroyPhi(
        std::vector<std::pair<std::string, std::string>>{{"a", "b"}, {"b", "c"}, {"c", "a"}});
    std::map<std::string, std::string> state{{"a", "a"}, {"b", "b"}, {"c", "c"}};
    for (const ParallelCopy& copy : three) {
        state[copy.destination] = state[copy.source];
    }
    assert(state["a"] == "b" && state["b"] == "c" && state["c"] == "a");
    const auto straight = destroyPhi("x", "y");
    assert(straight.size() == 1);
    assert(straight[0].destination == "x" && straight[0].source == "y");
    assert(destroyPhi("x", "x").empty());
}

void testInjectedInvalidStates() {
    Function fn = function("bad", {}, i32());
    const std::uint32_t first = value(fn, i32());
    const std::uint32_t second = value(fn, i32());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Iconst, i32(), {first}, {}));
    fn.blocks[0].instructions.push_back(instruction(Opcode::Iconst, i32(), {first}, {}));
    ret(fn, 0, first);
    (void)second;
    expectThrow(fn);

    Function wrong_type = function("wrong", {}, i32());
    const std::uint32_t integer = value(wrong_type, i32());
    wrong_type.blocks[0].instructions.push_back(instruction(Opcode::Bconst, i32(), {integer}, {}));
    ret(wrong_type, 0, integer);
    expectThrow(wrong_type);

    Function missing_phi = function("phi", {boolean()}, unit(), 4);
    const std::uint32_t condition = missing_phi.parameters[0].value;
    branch(missing_phi, 0, condition, 1, 2);
    jump(missing_phi, 1, 3);
    jump(missing_phi, 2, 3);
    Phi phi;
    phi.dest = value(missing_phi, i32());
    phi.type = i32();
    phi.incoming = {{1, missing_phi.parameters[0].value}};
    missing_phi.blocks[3].phis.push_back(phi);
    missing_phi.blocks[3].terminator.kind = TerminatorKind::Ret;
    expectThrow(missing_phi);
}

void testFatReferenceInstructions() {
    auto fat = fat_reference(i32(), false);
    auto fat_ptr = pointer(fat, true);
    Function fn = function("fatops", {pointer(i32(), false), usize(), fat_ptr}, unit());
    const std::uint32_t data = fn.parameters[0].value;
    const std::uint32_t length = fn.parameters[1].value;
    const std::uint32_t descriptor = fn.parameters[2].value;
    const std::uint32_t made = value(fn, fat);
    Instruction make = instruction(Opcode::FatrefMake, fat, {made}, {data, length});
    make.carrier = 0;
    fn.blocks[0].instructions.push_back(make);
    Instruction store = instruction(Opcode::FatrefStore, fat, {}, {descriptor, data, length});
    store.carrier = 1;
    store.effects = Effect::WriteMemory;
    fn.blocks[0].instructions.push_back(store);
    const std::uint32_t loaded = value(fn, fat);
    Instruction load = instruction(Opcode::FatrefLoad, fat, {loaded}, {descriptor});
    load.carrier = 1;
    load.effects = Effect::ReadMemory;
    fn.blocks[0].instructions.push_back(load);
    const std::uint32_t extracted = value(fn, pointer(i32(), false));
    Instruction extract =
        instruction(Opcode::FatrefData, pointer(i32(), false), {extracted}, {made});
    extract.carrier = 0;
    fn.blocks[0].instructions.push_back(extract);
    ret(fn, 0, kNoValue);
    fn.fat_carriers.push_back(
        FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
    fn.fat_carriers.push_back(
        FatCarrier{1, data, length, i32(), false, false, 2, {}, true, kNoValue, kNoValue});
    verify(fn);
}

void testDescriptorProvenance() {
    auto fat = fat_reference(i32(), false);
    auto fat_ptr = pointer(fat, true);
    const TypePtr holder = aggregate("Holder", {*fat});

    Function clobber = function("descriptor_clobber",
                                {pointer(holder, true), pointer(i32(), false), usize()}, unit());
    const std::uint32_t holder_pointer = clobber.parameters[0].value;
    const std::uint32_t data = clobber.parameters[1].value;
    const std::uint32_t length = clobber.parameters[2].value;
    const std::uint32_t field = value(clobber, pointer(fat, true));
    Instruction field_addr =
        instruction(Opcode::FieldAddr, pointer(fat, true), {field}, {holder_pointer});
    field_addr.field_index = 0;
    clobber.blocks[0].instructions.push_back(field_addr);
    Instruction store = instruction(Opcode::FatrefStore, fat, {}, {field, data, length});
    store.carrier = 1;
    store.effects = Effect::WriteMemory;
    clobber.blocks[0].instructions.push_back(store);
    const std::uint32_t made = value(clobber, fat);
    Instruction make = instruction(Opcode::FatrefMake, fat, {made}, {data, length});
    make.carrier = 0;
    clobber.blocks[0].instructions.push_back(make);
    clobber.blocks[0].instructions.push_back(
        instruction(Opcode::AggregateMake, unit(), {}, {holder_pointer, made}));
    clobber.blocks[0].instructions.back().effects = Effect::WriteMemory;
    const std::uint32_t loaded = value(clobber, fat);
    Instruction load = instruction(Opcode::FatrefLoad, fat, {loaded}, {field});
    load.carrier = 1;
    load.effects = Effect::ReadMemory;
    clobber.blocks[0].instructions.push_back(load);
    ret(clobber, 0, kNoValue);
    clobber.fat_carriers.push_back(
        FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
    clobber.fat_carriers.push_back(
        FatCarrier{1, data, length, i32(), false, false, 2, {}, true, kNoValue, kNoValue});
    expectThrowContaining(clobber, "uninitialized");

    Function aliased =
        function("descriptor_alias", {pointer(i32(), false), usize(), fat_ptr, fat_ptr}, unit());
    const std::uint32_t alias_data = aliased.parameters[0].value;
    const std::uint32_t alias_length = aliased.parameters[1].value;
    const std::uint32_t first = aliased.parameters[2].value;
    const std::uint32_t second = aliased.parameters[3].value;
    Instruction first_store =
        instruction(Opcode::FatrefStore, fat, {}, {first, alias_data, alias_length});
    first_store.carrier = 0;
    first_store.effects = Effect::WriteMemory;
    aliased.blocks[0].instructions.push_back(first_store);
    Instruction second_store =
        instruction(Opcode::FatrefStore, fat, {}, {second, alias_data, alias_length});
    second_store.carrier = 1;
    second_store.effects = Effect::WriteMemory;
    aliased.blocks[0].instructions.push_back(second_store);
    const std::uint32_t aliased_load_value = value(aliased, fat);
    Instruction aliased_load = instruction(Opcode::FatrefLoad, fat, {aliased_load_value}, {first});
    aliased_load.carrier = 0;
    aliased_load.effects = Effect::ReadMemory;
    aliased.blocks[0].instructions.push_back(aliased_load);
    ret(aliased, 0, kNoValue);
    aliased.fat_carriers.push_back(FatCarrier{
        0, alias_data, alias_length, i32(), false, false, 3, {}, true, kNoValue, kNoValue});
    aliased.fat_carriers.push_back(FatCarrier{
        1, alias_data, alias_length, i32(), false, false, 4, {}, true, kNoValue, kNoValue});
    expectThrowContaining(aliased, "uninitialized");

    Function memory =
        function("descriptor_memcpy", {pointer(holder, true), pointer(holder, false)}, unit());
    const std::uint32_t destination = memory.parameters[0].value;
    const std::uint32_t source = memory.parameters[1].value;
    const std::uint32_t count = value(memory, usize());
    memory.blocks[0].instructions.push_back(instruction(Opcode::Iconst, usize(), {count}, {}));
    memory.blocks[0].instructions.back().immediate = 16;
    Instruction copy = instruction(Opcode::Memcpy, unit(), {}, {destination, source, count});
    copy.effects = Effect::ReadMemory | Effect::WriteMemory;
    memory.blocks[0].instructions.push_back(copy);
    ret(memory, 0, kNoValue);
    expectThrowContaining(memory, "live descriptor");
}

void testSwitchAndNoreturn() {
    Function fn = function("switch", {i32()}, unit(), 4);
    const std::uint32_t selector = fn.parameters[0].value;
    fn.blocks[0].terminator.kind = TerminatorKind::Switch;
    fn.blocks[0].terminator.value = selector;
    fn.blocks[0].terminator.cases = {{0, 1}, {1, 2}};
    fn.blocks[0].terminator.default_target = 3;
    fn.blocks[1].terminator.kind = TerminatorKind::Ret;
    fn.blocks[2].terminator.kind = TerminatorKind::Ret;
    fn.blocks[3].terminator.kind = TerminatorKind::Ret;
    verify(fn);

    Function duplicate = fn;
    duplicate.blocks[0].terminator.cases.push_back({0, 2});
    expectThrow(duplicate);

    Function noreturn = function("abort", {}, unit());
    noreturn.blocks[0].terminator.kind = TerminatorKind::Trap;
    noreturn.blocks[0].terminator.trap_kind = GuardKind::None;
    verify(noreturn);
}

void testCriticalEdgeSplitting() {
    Function fn = function("critical", {boolean()}, unit(), 4);
    const std::uint32_t condition = fn.parameters[0].value;
    branch(fn, 0, condition, 1, 2);
    branch(fn, 1, condition, 3, 1);
    jump(fn, 2, 3);
    fn.blocks[3].terminator.kind = TerminatorKind::Ret;
    splitCriticalEdges(fn);
    const CfgAnalysis cfg = analyzeCfg(fn);
    assert(fn.blocks.size() >= 5);
    assert(cfg.successors[1].size() == 2);
    assert(std::find(cfg.successors[1].begin(), cfg.successors[1].end(), 3) ==
           cfg.successors[1].end());
    verify(fn);
}

void testRemainingOpcodeFamilies() {
    auto pair = aggregate("Pair", {*i32(), *i32()});
    auto ptr_i32 = pointer(i32(), false);
    auto ptr_pair = pointer(pair, false);
    Function fn = function("catalogue",
                           {i32(), i32(), u32(), scalar(Type::Kind::F64), scalar(Type::Kind::F32),
                            scalar(Type::Kind::Char), ptr_pair, ptr_i32, boolean()},
                           unit());
    const std::uint32_t a = fn.parameters[0].value;
    const std::uint32_t b = fn.parameters[1].value;
    (void)b;
    const std::uint32_t c = fn.parameters[2].value;
    const std::uint32_t f = fn.parameters[3].value;
    const std::uint32_t g = fn.parameters[4].value;
    const std::uint32_t ch = fn.parameters[5].value;
    const std::uint32_t base = fn.parameters[6].value;
    const std::uint32_t p = fn.parameters[7].value;
    const std::uint32_t cond = fn.parameters[8].value;

    const auto emit = [&](Opcode opcode, TypePtr type, std::vector<std::uint32_t> results,
                          std::vector<std::uint32_t> operands) {
        fn.blocks[0].instructions.push_back(
            instruction(opcode, std::move(type), std::move(results), std::move(operands)));
        return fn.blocks[0].instructions.size() - 1;
    };

    emit(Opcode::Fconst, scalar(Type::Kind::F64), {value(fn, scalar(Type::Kind::F64))}, {});
    emit(Opcode::Charconst, scalar(Type::Kind::Char), {value(fn, scalar(Type::Kind::Char))}, {});
    emit(Opcode::Nullconst, ptr_i32, {value(fn, ptr_i32)}, {});
    emit(Opcode::InegWrap, i32(), {value(fn, i32())}, {a});
    emit(Opcode::UnegWrap, u32(), {value(fn, u32())}, {c});
    emit(Opcode::Not, i32(), {value(fn, i32())}, {a});
    emit(Opcode::UaddWrap, u32(), {value(fn, u32())}, {c, c});
    emit(Opcode::UsubWrap, u32(), {value(fn, u32())}, {c, c});
    emit(Opcode::UmulWrap, u32(), {value(fn, u32())}, {c, c});
    emit(Opcode::BoolNot, boolean(), {value(fn, boolean())}, {cond});
    emit(Opcode::BoolEq, boolean(), {value(fn, boolean())}, {cond, cond});
    emit(Opcode::BoolNe, boolean(), {value(fn, boolean())}, {cond, cond});
    const auto char_cmp = emit(Opcode::CharIcmp, boolean(), {value(fn, boolean())}, {ch, ch});
    fn.blocks[0].instructions[char_cmp].predicate = Predicate::Slt;
    emit(Opcode::PtrEq, boolean(), {value(fn, boolean())}, {p, p});
    emit(Opcode::PtrNe, boolean(), {value(fn, boolean())}, {p, p});
    emit(Opcode::RefToRaw, ptr_i32, {value(fn, ptr_i32)}, {p});
    emit(Opcode::PtrQualify, ptr_i32, {value(fn, ptr_i32)}, {p});
    emit(Opcode::PtrReinterpretUnsafe, ptr_i32, {value(fn, ptr_i32)}, {p});
    fn.blocks[0].instructions.back().effects = Effect::MayTrap;
    fn.blocks[0].instructions.back().may_trap = true;
    emit(Opcode::PtrToIntUnsafe, scalar(Type::Kind::Usize), {value(fn, scalar(Type::Kind::Usize))},
         {p});
    emit(Opcode::IntToPtrUnsafe, ptr_i32, {value(fn, ptr_i32)}, {c});
    fn.blocks[0].instructions.back().effects = Effect::MayTrap;
    fn.blocks[0].instructions.back().may_trap = true;
    emit(Opcode::Sext, i32(), {value(fn, i32())}, {a});
    emit(Opcode::Zext, scalar(Type::Kind::U64), {value(fn, scalar(Type::Kind::U64))}, {c});
    emit(Opcode::Trunc, i32(), {value(fn, i32())}, {a});
    emit(Opcode::Sitofp, scalar(Type::Kind::F64), {value(fn, scalar(Type::Kind::F64))}, {a});
    emit(Opcode::Uitofp, scalar(Type::Kind::F64), {value(fn, scalar(Type::Kind::F64))}, {c});
    emit(Opcode::Fpext, scalar(Type::Kind::F64), {value(fn, scalar(Type::Kind::F64))}, {g});
    emit(Opcode::Fptrunc, scalar(Type::Kind::F32), {value(fn, scalar(Type::Kind::F32))}, {f});
    emit(Opcode::CharToInt, i32(), {value(fn, i32())}, {ch});
    emit(Opcode::StackAddr, ptr_i32, {value(fn, ptr_i32)}, {});
    fn.blocks[0].instructions.back().operands = {a};
    emit(Opcode::GlobalAddr, ptr_i32, {value(fn, ptr_i32)}, {a});
    emit(Opcode::FnAddr, function_type({*i32()}, *i32()),
         {value(fn, function_type({*i32()}, *i32()))}, {});
    const auto field = emit(Opcode::FieldAddr, ptr_i32, {value(fn, ptr_i32)}, {base});
    fn.blocks[0].instructions[field].field_index = 1;
    emit(Opcode::PtrOffsetUnsafe, ptr_i32, {value(fn, ptr_i32)}, {p, c});
    fn.blocks[0].instructions.back().effects = Effect::MayTrap;
    fn.blocks[0].instructions.back().may_trap = true;
    emit(Opcode::AggregateMake, unit(), {}, {base});
    fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
    emit(Opcode::AggregateCopy, unit(), {}, {base, base});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
    emit(Opcode::AggregateMove, unit(), {}, {base, base});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
    emit(Opcode::EnumMake, unit(), {}, {base});
    fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
    emit(Opcode::ExtractValue, i32(), {value(fn, i32())}, {base});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory;
    emit(Opcode::InsertValue, unit(), {}, {base, a});
    fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
    emit(Opcode::EnumTag, u32(), {value(fn, u32())}, {base});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory;
    emit(Opcode::EnumPayload, ptr_i32, {value(fn, ptr_i32)}, {base});
    emit(Opcode::Memcpy, unit(), {}, {p, p, c});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
    emit(Opcode::Memmove, unit(), {}, {p, p, c});
    fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
    emit(Opcode::Memset, unit(), {}, {p, c, c});
    fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
    emit(Opcode::LifetimeStart, unit(), {}, {p, c});
    emit(Opcode::LifetimeEnd, unit(), {}, {p});
    emit(Opcode::DbgValue, unit(), {}, {a});
    emit(Opcode::DbgDeclare, unit(), {}, {p});

    for (Instruction& instruction_value : fn.blocks[0].instructions) {
        if (instruction_value.opcode == Opcode::PtrReinterpretUnsafe ||
            instruction_value.opcode == Opcode::PtrToIntUnsafe ||
            instruction_value.opcode == Opcode::IntToPtrUnsafe ||
            instruction_value.opcode == Opcode::PtrOffsetUnsafe) {
            instruction_value.effects = Effect::MayTrap;
            instruction_value.may_trap = true;
        }
    }
    fn.blocks[0].terminator.kind = TerminatorKind::Ret;

    // Shape/effect smoke coverage for the opcode set. Per-family positives and negatives
    // (enum proofs, provenance, aliasing, memcpy) are covered by the dedicated tests.
    // The catalogue is a shape smoke test that deliberately declares unsafe
    // pointer ops as trapping; the effect pass rejects it before the per-opcode
    // switch, so pin that reachable failure instead of any error.
    expectThrowContaining(fn, "effect declaration mismatch");
}

void testLiveness() {
    Function fn = function("live", {i32()}, i32());
    const std::uint32_t parameter = fn.parameters[0].value;
    const std::uint32_t dead = value(fn, i32());
    fn.blocks[0].instructions.push_back(instruction(Opcode::Iconst, i32(), {dead}, {}));
    ret(fn, 0, parameter);
    const CfgAnalysis cfg = analyzeCfg(fn);
    assert(std::find(cfg.live_in[0].begin(), cfg.live_in[0].end(), parameter) !=
           cfg.live_in[0].end());
    assert(std::find(cfg.live_out[0].begin(), cfg.live_out[0].end(), dead) ==
           cfg.live_out[0].end());
}

void testSourcePipelineAdapter() {
    langc::ssa::SsaProgram program;
    langc::ssa::SsaFunction function;
    function.name = "main";
    function.result = langc::sema::TypeKind::I32;
    function.values = {langc::sema::TypeKind::I32};
    langc::ssa::SsaBlock block;
    block.id = 0;
    block.terminator.kind = langc::ssa::SsaTerminator::Kind::Return;
    block.terminator.has_value = true;
    block.terminator.value = 0;
    function.parameters = {0};
    function.blocks.push_back(block);
    program.functions.push_back(function);
    Program typed = fromSsa(program);
    verify(typed);

    langc::ssa::SsaFunction dividing = function;
    dividing.name = "divide";
    dividing.values = {langc::sema::TypeKind::I32, langc::sema::TypeKind::I32,
                       langc::sema::TypeKind::I32, langc::sema::TypeKind::I32};
    langc::ssa::SsaBlock body;
    body.id = 0;
    langc::ssa::SsaInst one;
    one.kind = langc::ssa::SsaInst::Kind::ConstInt;
    one.dest = 1;
    one.type = langc::sema::TypeKind::I32;
    one.integer = 6;
    langc::ssa::SsaInst two = one;
    two.dest = 2;
    two.integer = 3;
    langc::ssa::SsaInst divide;
    divide.kind = langc::ssa::SsaInst::Kind::Binary;
    divide.binary_op = langc::sema::HirExpr::BinaryOp::Divide;
    divide.dest = 3;
    divide.type = langc::sema::TypeKind::I32;
    divide.lhs = 1;
    divide.rhs = 2;
    body.instructions = {one, two, divide};
    body.terminator.kind = langc::ssa::SsaTerminator::Kind::Return;
    body.terminator.has_value = true;
    body.terminator.value = 3;
    dividing.blocks = {body};
    langc::ssa::SsaProgram division_program;
    division_program.functions = {dividing};
    verify(fromSsa(division_program));
}

TypePtr enum_type(std::string name, std::vector<Type> variants) {
    TypePtr result = aggregate(std::move(name), std::move(variants));
    result->is_enum = true;
    return result;
}

std::uint32_t stack_pointer(Function& fn, const TypePtr& pointee, std::uint32_t allocation) {
    const std::uint32_t id = value(fn, pointer(pointee, true));
    Instruction addr = instruction(Opcode::StackAddr, fn.values[id], {id}, {});
    addr.allocation = allocation;
    fn.blocks[0].instructions.push_back(addr);
    return id;
}

std::uint32_t integer_constant(Function& fn, TypePtr type, std::uint64_t immediate) {
    const std::uint32_t id = value(fn, std::move(type));
    Instruction constant = instruction(Opcode::Iconst, fn.values[id], {id}, {});
    constant.immediate = immediate;
    fn.blocks[0].instructions.push_back(constant);
    return id;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void make_enum(Function& fn, std::uint32_t block, std::uint32_t base, std::uint32_t variant,
               std::uint32_t tag, std::uint32_t payload) {
    Instruction make =
        instruction(Opcode::EnumMake, unit(), {},
                    payload == kNoValue ? std::vector<std::uint32_t>{base, tag}
                                        : std::vector<std::uint32_t>{base, tag, payload});
    make.variant = variant;
    make.effects = Effect::WriteMemory;
    fn.blocks[block].instructions.push_back(make);
}

std::uint32_t tag_and_compare(
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    Function& fn, std::uint32_t block, std::uint32_t base, std::uint32_t variant) {
    const std::uint32_t tag = value(fn, u32());
    Instruction read = instruction(Opcode::EnumTag, u32(), {tag}, {base});
    read.effects = Effect::ReadMemory;
    fn.blocks[block].instructions.push_back(read);
    const std::uint32_t expected = value(fn, u32());
    Instruction constant = instruction(Opcode::Iconst, u32(), {expected}, {});
    constant.immediate = variant;
    fn.blocks[block].instructions.push_back(constant);
    const std::uint32_t equal = value(fn, boolean());
    Instruction compare = instruction(Opcode::Icmp, boolean(), {equal}, {tag, expected});
    compare.predicate = Predicate::Eq;
    fn.blocks[block].instructions.push_back(compare);
    return equal;
}

void testEnumProvenanceAndAggregateAliasing() {
    const TypePtr choice = enum_type("Choice", {*i32(), *unit()});

    Function valid = function("enum_proof", {}, unit(), 3);
    const std::uint32_t slot = stack_pointer(valid, choice, 1);
    const std::uint32_t zero = integer_constant(valid, u32(), 0);
    const std::uint32_t seven = integer_constant(valid, i32(), 7);
    make_enum(valid, 0, slot, 0, zero, seven);
    const std::uint32_t condition = tag_and_compare(valid, 0, slot, 0);
    branch(valid, 0, condition, 1, 2);
    const std::uint32_t payload = value(valid, pointer(i32(), true));
    Instruction proof = instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {slot});
    proof.variant = 0;
    proof.proof = 0;
    proof.base_token = slot;
    valid.blocks[1].instructions.push_back(proof);
    ret(valid, 1, kNoValue);
    ret(valid, 2, kNoValue);
    valid.proofs.push_back(
        BoundsProof{0, condition, 0, slot, kNoValue, kNoValue, kNoValue, true, 0});
    verify(valid);

    Function reopened = valid;
    const std::uint32_t one = value(reopened, u32());
    reopened.blocks[0].instructions.push_back(instruction(Opcode::Iconst, u32(), {one}, {}));
    reopened.blocks[0].instructions.back().immediate = 1;
    Instruction clobber = instruction(Opcode::EnumMake, unit(), {}, {slot, one});
    clobber.variant = 1;
    clobber.effects = Effect::WriteMemory;
    reopened.blocks[1].instructions.insert(reopened.blocks[1].instructions.begin(), clobber);
    expectThrow(reopened);

    Function aliasing = function("enum_alias", {pointer(choice, true)}, unit(), 3);
    const std::uint32_t other = aliasing.parameters[0].value;
    const std::uint32_t aliased_slot = stack_pointer(aliasing, choice, 1);
    const std::uint32_t aliased_zero = integer_constant(aliasing, u32(), 0);
    const std::uint32_t aliased_seven = integer_constant(aliasing, i32(), 7);
    make_enum(aliasing, 0, aliased_slot, 0, aliased_zero, aliased_seven);
    const std::uint32_t aliased_condition = tag_and_compare(aliasing, 0, aliased_slot, 0);
    branch(aliasing, 0, aliased_condition, 1, 2);
    make_enum(aliasing, 1, other, 0, aliased_zero, aliased_seven);
    const std::uint32_t aliased_payload = value(aliasing, pointer(i32(), true));
    Instruction aliased =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {aliased_payload}, {aliased_slot});
    aliased.variant = 0;
    aliased.proof = 0;
    aliased.base_token = aliased_slot;
    aliasing.blocks[1].instructions.push_back(aliased);
    ret(aliasing, 1, kNoValue);
    ret(aliasing, 2, kNoValue);
    aliasing.proofs.push_back(
        BoundsProof{0, aliased_condition, 0, aliased_slot, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(aliasing);

    Function external = function("enum_external", {pointer(choice, true)}, unit(), 3);
    const std::uint32_t parameter = external.parameters[0].value;
    const std::uint32_t external_condition = tag_and_compare(external, 0, parameter, 0);
    branch(external, 0, external_condition, 1, 2);
    const std::uint32_t external_payload = value(external, pointer(i32(), true));
    Instruction refined =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {external_payload}, {parameter});
    refined.variant = 0;
    refined.proof = 0;
    refined.base_token = parameter;
    external.blocks[1].instructions.push_back(refined);
    ret(external, 1, kNoValue);
    ret(external, 2, kNoValue);
    external.proofs.push_back(
        BoundsProof{0, external_condition, 0, parameter, kNoValue, kNoValue, kNoValue, true, 0});
    verify(external);

    Function dynamic = function("enum_dynamic_memset", {usize()}, unit(), 3);
    const std::uint32_t dynamic_count_value = dynamic.parameters[0].value;
    const std::uint32_t dynamic_slot = stack_pointer(dynamic, choice, 1);
    const std::uint32_t dynamic_zero = integer_constant(dynamic, u32(), 0);
    const std::uint32_t dynamic_seven = integer_constant(dynamic, i32(), 7);
    const std::uint32_t dynamic_fill = integer_constant(dynamic, i32(), 0);
    make_enum(dynamic, 0, dynamic_slot, 0, dynamic_zero, dynamic_seven);
    const std::uint32_t dynamic_condition = tag_and_compare(dynamic, 0, dynamic_slot, 0);
    branch(dynamic, 0, dynamic_condition, 1, 2);
    Instruction wipe =
        instruction(Opcode::Memset, unit(), {}, {dynamic_slot, dynamic_fill, dynamic_count_value});
    wipe.effects = Effect::WriteMemory;
    dynamic.blocks[1].instructions.push_back(wipe);
    const std::uint32_t dynamic_payload = value(dynamic, pointer(i32(), true));
    Instruction wiped =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {dynamic_payload}, {dynamic_slot});
    wiped.variant = 0;
    wiped.proof = 0;
    wiped.base_token = dynamic_slot;
    dynamic.blocks[1].instructions.push_back(wiped);
    ret(dynamic, 1, kNoValue);
    ret(dynamic, 2, kNoValue);
    dynamic.proofs.push_back(
        BoundsProof{0, dynamic_condition, 0, dynamic_slot, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(dynamic);

    Function scanned = function("enum_dynamic_between_read_and_guard", {usize()}, unit(), 3);
    const std::uint32_t scan_count = scanned.parameters[0].value;
    const std::uint32_t scan_slot = stack_pointer(scanned, choice, 1);
    const std::uint32_t scan_zero = integer_constant(scanned, u32(), 0);
    const std::uint32_t scan_seven = integer_constant(scanned, i32(), 7);
    const std::uint32_t scan_fill = integer_constant(scanned, i32(), 0);
    make_enum(scanned, 0, scan_slot, 0, scan_zero, scan_seven);
    const std::uint32_t scan_tag = value(scanned, u32());
    Instruction scan_read = instruction(Opcode::EnumTag, u32(), {scan_tag}, {scan_slot});
    scan_read.effects = Effect::ReadMemory;
    scanned.blocks[0].instructions.push_back(scan_read);
    Instruction scan_wipe =
        instruction(Opcode::Memset, unit(), {}, {scan_slot, scan_fill, scan_count});
    scan_wipe.effects = Effect::WriteMemory;
    scanned.blocks[0].instructions.push_back(scan_wipe);
    const std::uint32_t scan_expected = integer_constant(scanned, u32(), 0);
    const std::uint32_t scan_condition = value(scanned, boolean());
    Instruction scan_compare =
        instruction(Opcode::Icmp, boolean(), {scan_condition}, {scan_tag, scan_expected});
    scan_compare.predicate = Predicate::Eq;
    scanned.blocks[0].instructions.push_back(scan_compare);
    branch(scanned, 0, scan_condition, 1, 2);
    const std::uint32_t scan_payload = value(scanned, pointer(i32(), true));
    Instruction scan_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {scan_payload}, {scan_slot});
    scan_proof.variant = 0;
    scan_proof.proof = 0;
    scan_proof.base_token = scan_slot;
    scanned.blocks[1].instructions.push_back(scan_proof);
    ret(scanned, 1, kNoValue);
    ret(scanned, 2, kNoValue);
    scanned.proofs.push_back(
        BoundsProof{0, scan_condition, 0, scan_slot, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(scanned);

    Function symbolic =
        function("enum_dynamic_symbolic", {pointer(choice, true), usize()}, unit(), 3);
    const std::uint32_t symbolic_base = symbolic.parameters[0].value;
    const std::uint32_t symbolic_count = symbolic.parameters[1].value;
    const std::uint32_t symbolic_slot = stack_pointer(symbolic, choice, 1);
    const std::uint32_t symbolic_fill = integer_constant(symbolic, i32(), 0);
    const std::uint32_t symbolic_condition = tag_and_compare(symbolic, 0, symbolic_base, 0);
    branch(symbolic, 0, symbolic_condition, 1, 2);
    Instruction symbolic_wipe =
        instruction(Opcode::Memset, unit(), {}, {symbolic_slot, symbolic_fill, symbolic_count});
    symbolic_wipe.effects = Effect::WriteMemory;
    symbolic.blocks[1].instructions.push_back(symbolic_wipe);
    const std::uint32_t symbolic_payload = value(symbolic, pointer(i32(), true));
    Instruction symbolic_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {symbolic_payload}, {symbolic_base});
    symbolic_proof.variant = 0;
    symbolic_proof.proof = 0;
    symbolic_proof.base_token = symbolic_base;
    symbolic.blocks[1].instructions.push_back(symbolic_proof);
    ret(symbolic, 1, kNoValue);
    ret(symbolic, 2, kNoValue);
    symbolic.proofs.push_back(BoundsProof{0, symbolic_condition, 0, symbolic_base, kNoValue,
                                          kNoValue, kNoValue, true, 0});
    expectThrow(symbolic);

    Function copied = function("enum_copy", {}, unit(), 3);
    const std::uint32_t copy_source = stack_pointer(copied, choice, 1);
    const std::uint32_t copy_destination = stack_pointer(copied, choice, 2);
    const std::uint32_t copy_zero = integer_constant(copied, u32(), 0);
    const std::uint32_t copy_seven = integer_constant(copied, i32(), 7);
    make_enum(copied, 0, copy_source, 0, copy_zero, copy_seven);
    const std::uint32_t copy_condition = tag_and_compare(copied, 0, copy_source, 0);
    Instruction copy =
        instruction(Opcode::AggregateCopy, unit(), {}, {copy_destination, copy_source});
    copy.effects = Effect::ReadMemory | Effect::WriteMemory;
    copied.blocks[0].instructions.push_back(copy);
    branch(copied, 0, copy_condition, 1, 2);
    const std::uint32_t copy_payload = value(copied, pointer(i32(), true));
    Instruction copied_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {copy_payload}, {copy_destination});
    copied_proof.variant = 0;
    copied_proof.proof = 0;
    copied_proof.base_token = copy_destination;
    copied.blocks[1].instructions.push_back(copied_proof);
    ret(copied, 1, kNoValue);
    ret(copied, 2, kNoValue);
    copied.proofs.push_back(
        BoundsProof{0, copy_condition, 0, copy_destination, kNoValue, kNoValue, kNoValue, true, 0});
    verify(copied);

    Function moved_overlapping = function("memmove_overlap", {}, unit(), 3);
    const std::uint32_t move_slot = stack_pointer(moved_overlapping, choice, 1);
    const std::uint32_t move_zero = integer_constant(moved_overlapping, u32(), 0);
    const std::uint32_t move_seven = integer_constant(moved_overlapping, i32(), 7);
    make_enum(moved_overlapping, 0, move_slot, 0, move_zero, move_seven);
    const std::uint32_t move_condition = tag_and_compare(moved_overlapping, 0, move_slot, 0);
    branch(moved_overlapping, 0, move_condition, 1, 2);
    const std::uint32_t move_bytes = integer_constant(moved_overlapping, usize(), 16);
    Instruction move = instruction(Opcode::Memmove, unit(), {}, {move_slot, move_slot, move_bytes});
    move.effects = Effect::ReadMemory | Effect::WriteMemory;
    moved_overlapping.blocks[1].instructions.push_back(move);
    ret(moved_overlapping, 1, kNoValue);
    ret(moved_overlapping, 2, kNoValue);
    verify(moved_overlapping);

    std::vector<Type> many_fields;
    many_fields.reserve(300);
    for (std::size_t index = 0; index < 300; ++index) {
        many_fields.push_back(*choice);
    }
    const TypePtr many = aggregate("ManyChoice", many_fields);
    Function narrow = function("enum_u8_offset", {}, unit(), 3);
    const std::uint32_t narrow_slot = stack_pointer(narrow, many, 1);
    const std::uint32_t narrow_first = value(narrow, pointer(choice, true));
    Instruction narrow_first_addr =
        instruction(Opcode::FieldAddr, pointer(choice, true), {narrow_first}, {narrow_slot});
    narrow_first_addr.field_index = 0;
    narrow.blocks[0].instructions.push_back(narrow_first_addr);
    const std::uint32_t narrow_second = value(narrow, pointer(choice, true));
    Instruction narrow_second_addr =
        instruction(Opcode::FieldAddr, pointer(choice, true), {narrow_second}, {narrow_slot});
    narrow_second_addr.field_index = 255;
    narrow.blocks[0].instructions.push_back(narrow_second_addr);
    const std::uint32_t narrow_delta = integer_constant(narrow, scalar(Type::Kind::U8), 255);
    const std::uint32_t narrow_offset = value(narrow, pointer(choice, true));
    Instruction narrow_scaled = instruction(Opcode::PtrOffsetUnsafe, pointer(choice, true),
                                            {narrow_offset}, {narrow_first, narrow_delta});
    narrow.blocks[0].instructions.push_back(narrow_scaled);
    const std::uint32_t narrow_zero = integer_constant(narrow, u32(), 0);
    const std::uint32_t narrow_seven = integer_constant(narrow, i32(), 7);
    make_enum(narrow, 0, narrow_offset, 0, narrow_zero, narrow_seven);
    const std::uint32_t narrow_condition = tag_and_compare(narrow, 0, narrow_offset, 0);
    branch(narrow, 0, narrow_condition, 1, 2);
    const std::uint32_t narrow_one = integer_constant(narrow, u32(), 1);
    make_enum(narrow, 1, narrow_second, 1, narrow_one, kNoValue);
    const std::uint32_t narrow_payload = value(narrow, pointer(i32(), true));
    Instruction narrow_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {narrow_payload}, {narrow_offset});
    narrow_proof.variant = 0;
    narrow_proof.proof = 0;
    narrow_proof.base_token = narrow_offset;
    narrow.blocks[1].instructions.push_back(narrow_proof);
    ret(narrow, 1, kNoValue);
    ret(narrow, 2, kNoValue);
    narrow.proofs.push_back(
        BoundsProof{0, narrow_condition, 0, narrow_offset, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(narrow);

    Function global_write =
        function("enum_global_write", {pointer(choice, true), usize()}, unit(), 3);
    const std::uint32_t global_key = global_write.parameters[0].value;
    const std::uint32_t global_index = global_write.parameters[1].value;
    const std::uint32_t global_zero = integer_constant(global_write, u32(), 0);
    const std::uint32_t global_seven = integer_constant(global_write, i32(), 7);
    make_enum(global_write, 0, global_key, 0, global_zero, global_seven);
    const std::uint32_t global_base = value(global_write, pointer(choice, true));
    Instruction global_address =
        instruction(Opcode::GlobalAddr, pointer(choice, true), {global_base}, {global_key});
    global_write.blocks[0].instructions.push_back(global_address);
    const std::uint32_t global_offset = value(global_write, pointer(choice, true));
    Instruction global_scaled = instruction(Opcode::PtrOffsetUnsafe, pointer(choice, true),
                                            {global_offset}, {global_base, global_index});
    global_write.blocks[0].instructions.push_back(global_scaled);
    const std::uint32_t global_tag = value(global_write, u32());
    Instruction global_read = instruction(Opcode::EnumTag, u32(), {global_tag}, {global_key});
    global_read.effects = Effect::ReadMemory;
    global_write.blocks[0].instructions.push_back(global_read);
    const std::uint32_t global_fill = integer_constant(global_write, i32(), 0);
    const std::uint32_t global_bytes = integer_constant(global_write, usize(), 8);
    Instruction global_wipe =
        instruction(Opcode::Memset, unit(), {}, {global_offset, global_fill, global_bytes});
    global_wipe.effects = Effect::WriteMemory;
    global_write.blocks[0].instructions.push_back(global_wipe);
    const std::uint32_t global_expected = integer_constant(global_write, u32(), 0);
    const std::uint32_t global_condition = value(global_write, boolean());
    Instruction global_compare =
        instruction(Opcode::Icmp, boolean(), {global_condition}, {global_tag, global_expected});
    global_compare.predicate = Predicate::Eq;
    global_write.blocks[0].instructions.push_back(global_compare);
    branch(global_write, 0, global_condition, 1, 2);
    const std::uint32_t global_payload = value(global_write, pointer(i32(), true));
    Instruction global_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {global_payload}, {global_key});
    global_proof.variant = 0;
    global_proof.proof = 0;
    global_proof.base_token = global_key;
    global_write.blocks[1].instructions.push_back(global_proof);
    ret(global_write, 1, kNoValue);
    ret(global_write, 2, kNoValue);
    global_write.proofs.push_back(
        BoundsProof{0, global_condition, 0, global_key, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(global_write);

    Function unrelated_known = function("enum_unrelated_known", {}, unit(), 3);
    const std::uint32_t unrelated_slot = stack_pointer(unrelated_known, choice, 1);
    const std::uint32_t unrelated_other = stack_pointer(unrelated_known, choice, 2);
    const std::uint32_t unrelated_zero = integer_constant(unrelated_known, u32(), 0);
    const std::uint32_t unrelated_one = integer_constant(unrelated_known, u32(), 1);
    const std::uint32_t unrelated_seven = integer_constant(unrelated_known, i32(), 7);
    make_enum(unrelated_known, 0, unrelated_slot, 0, unrelated_zero, unrelated_seven);
    const std::uint32_t unrelated_tag = value(unrelated_known, u32());
    Instruction unrelated_read =
        instruction(Opcode::EnumTag, u32(), {unrelated_tag}, {unrelated_slot});
    unrelated_read.effects = Effect::ReadMemory;
    unrelated_known.blocks[0].instructions.push_back(unrelated_read);
    make_enum(unrelated_known, 0, unrelated_other, 1, unrelated_one, kNoValue);
    const std::uint32_t unrelated_expected = integer_constant(unrelated_known, u32(), 0);
    const std::uint32_t unrelated_condition = value(unrelated_known, boolean());
    Instruction unrelated_compare = instruction(Opcode::Icmp, boolean(), {unrelated_condition},
                                                {unrelated_tag, unrelated_expected});
    unrelated_compare.predicate = Predicate::Eq;
    unrelated_known.blocks[0].instructions.push_back(unrelated_compare);
    branch(unrelated_known, 0, unrelated_condition, 1, 2);
    const std::uint32_t unrelated_payload = value(unrelated_known, pointer(i32(), true));
    Instruction unrelated_proof = instruction(Opcode::EnumPayload, pointer(i32(), true),
                                              {unrelated_payload}, {unrelated_slot});
    unrelated_proof.variant = 0;
    unrelated_proof.proof = 0;
    unrelated_proof.base_token = unrelated_slot;
    unrelated_known.blocks[1].instructions.push_back(unrelated_proof);
    ret(unrelated_known, 1, kNoValue);
    ret(unrelated_known, 2, kNoValue);
    unrelated_known.proofs.push_back(BoundsProof{0, unrelated_condition, 0, unrelated_slot,
                                                 kNoValue, kNoValue, kNoValue, true, 0});
    verify(unrelated_known);

    Function pointer_extract = function(
        "extract_pointer", {pointer(aggregate("Holder", {*pointer(i32(), true)}), true)}, unit());
    const std::uint32_t holder_value = pointer_extract.parameters[0].value;
    const std::uint32_t holder_pointer = value(pointer_extract, pointer(i32(), true));
    Instruction extract =
        instruction(Opcode::ExtractValue, pointer(i32(), true), {holder_pointer}, {holder_value});
    extract.field_index = 0;
    extract.effects = Effect::None;
    pointer_extract.blocks[0].instructions.push_back(extract);
    ret(pointer_extract, 0, kNoValue);
    verify(pointer_extract);

    Function unit_extract =
        function("extract_unit", {pointer(aggregate("UnitHolder", {*unit()}), true)}, unit());
    const std::uint32_t unit_holder = unit_extract.parameters[0].value;
    Instruction unit_extract_value = instruction(Opcode::ExtractValue, unit(), {}, {unit_holder});
    unit_extract_value.field_index = 0;
    unit_extract_value.effects = Effect::None;
    unit_extract.blocks[0].instructions.push_back(unit_extract_value);
    ret(unit_extract, 0, kNoValue);
    verify(unit_extract);

    Function signed_offset = function("enum_i32_offset", {}, unit(), 3);
    const TypePtr pair_choice = aggregate("PairChoice", {*choice, *choice});
    const std::uint32_t signed_slot = stack_pointer(signed_offset, pair_choice, 1);
    const std::uint32_t signed_first = value(signed_offset, pointer(choice, true));
    Instruction signed_first_addr =
        instruction(Opcode::FieldAddr, pointer(choice, true), {signed_first}, {signed_slot});
    signed_first_addr.field_index = 0;
    signed_offset.blocks[0].instructions.push_back(signed_first_addr);
    const std::uint32_t signed_second = value(signed_offset, pointer(choice, true));
    Instruction signed_second_addr =
        instruction(Opcode::FieldAddr, pointer(choice, true), {signed_second}, {signed_slot});
    signed_second_addr.field_index = 1;
    signed_offset.blocks[0].instructions.push_back(signed_second_addr);
    const std::uint32_t signed_delta = integer_constant(signed_offset, i32(), 0xFFFFFFFFU);
    const std::uint32_t signed_offset_value = value(signed_offset, pointer(choice, true));
    Instruction signed_scaled = instruction(Opcode::PtrOffsetUnsafe, pointer(choice, true),
                                            {signed_offset_value}, {signed_second, signed_delta});
    signed_offset.blocks[0].instructions.push_back(signed_scaled);
    const std::uint32_t signed_zero = integer_constant(signed_offset, u32(), 0);
    const std::uint32_t signed_seven = integer_constant(signed_offset, i32(), 7);
    make_enum(signed_offset, 0, signed_offset_value, 0, signed_zero, signed_seven);
    const std::uint32_t signed_condition =
        tag_and_compare(signed_offset, 0, signed_offset_value, 0);
    branch(signed_offset, 0, signed_condition, 1, 2);
    const std::uint32_t signed_one = integer_constant(signed_offset, u32(), 1);
    make_enum(signed_offset, 1, signed_first, 1, signed_one, kNoValue);
    const std::uint32_t signed_payload = value(signed_offset, pointer(i32(), true));
    Instruction signed_proof = instruction(Opcode::EnumPayload, pointer(i32(), true),
                                           {signed_payload}, {signed_offset_value});
    signed_proof.variant = 0;
    signed_proof.proof = 0;
    signed_proof.base_token = signed_offset_value;
    signed_offset.blocks[1].instructions.push_back(signed_proof);
    ret(signed_offset, 1, kNoValue);
    ret(signed_offset, 2, kNoValue);
    signed_offset.proofs.push_back(BoundsProof{0, signed_condition, 0, signed_offset_value,
                                               kNoValue, kNoValue, kNoValue, true, 0});
    expectThrowContaining(signed_offset, "lacks a definite matching variant");

    Function qualified = function("enum_qualify", {}, unit(), 3);
    const std::uint32_t qualify_slot = stack_pointer(qualified, choice, 1);
    const std::uint32_t qualify_zero = integer_constant(qualified, u32(), 0);
    const std::uint32_t qualify_seven = integer_constant(qualified, i32(), 7);
    make_enum(qualified, 0, qualify_slot, 0, qualify_zero, qualify_seven);
    const std::uint32_t qualified_pointer = value(qualified, pointer(choice, true));
    Instruction qualify =
        instruction(Opcode::PtrQualify, pointer(choice, true), {qualified_pointer}, {qualify_slot});
    qualified.blocks[0].instructions.push_back(qualify);
    const std::uint32_t qualify_condition = tag_and_compare(qualified, 0, qualified_pointer, 0);
    branch(qualified, 0, qualify_condition, 1, 2);
    const std::uint32_t qualify_payload = value(qualified, pointer(i32(), true));
    Instruction qualify_proof = instruction(Opcode::EnumPayload, pointer(i32(), true),
                                            {qualify_payload}, {qualified_pointer});
    qualify_proof.variant = 0;
    qualify_proof.proof = 0;
    qualify_proof.base_token = qualified_pointer;
    qualified.blocks[1].instructions.push_back(qualify_proof);
    ret(qualified, 1, kNoValue);
    ret(qualified, 2, kNoValue);
    qualified.proofs.push_back(BoundsProof{0, qualify_condition, 0, qualified_pointer, kNoValue,
                                           kNoValue, kNoValue, true, 0});
    verify(qualified);

    const TypePtr empty_choice = enum_type("EmptyChoice", {*unit()});
    Function unit_enum = function("enum_unit", {}, unit(), 3);
    const std::uint32_t unit_slot = stack_pointer(unit_enum, empty_choice, 1);
    const std::uint32_t unit_zero = integer_constant(unit_enum, u32(), 0);
    make_enum(unit_enum, 0, unit_slot, 0, unit_zero, kNoValue);
    const std::uint32_t unit_condition = tag_and_compare(unit_enum, 0, unit_slot, 0);
    branch(unit_enum, 0, unit_condition, 1, 2);
    Instruction unit_payload = instruction(Opcode::EnumPayload, unit(), {}, {unit_slot});
    unit_payload.variant = 0;
    unit_payload.proof = 0;
    unit_payload.base_token = unit_slot;
    unit_enum.blocks[1].instructions.push_back(unit_payload);
    ret(unit_enum, 1, kNoValue);
    ret(unit_enum, 2, kNoValue);
    unit_enum.proofs.push_back(
        BoundsProof{0, unit_condition, 0, unit_slot, kNoValue, kNoValue, kNoValue, true, 0});
    verify(unit_enum);

    Function moved_enum = function("enum_move", {}, unit(), 3);
    const std::uint32_t move_source = stack_pointer(moved_enum, choice, 1);
    const std::uint32_t move_destination = stack_pointer(moved_enum, choice, 2);
    const std::uint32_t moved_enum_zero = integer_constant(moved_enum, u32(), 0);
    const std::uint32_t moved_enum_seven = integer_constant(moved_enum, i32(), 7);
    make_enum(moved_enum, 0, move_source, 0, moved_enum_zero, moved_enum_seven);
    const std::uint32_t moved_enum_condition = tag_and_compare(moved_enum, 0, move_source, 0);
    Instruction move_value =
        instruction(Opcode::AggregateMove, unit(), {}, {move_destination, move_source});
    move_value.effects = Effect::ReadMemory | Effect::WriteMemory;
    moved_enum.blocks[0].instructions.push_back(move_value);
    branch(moved_enum, 0, moved_enum_condition, 1, 2);
    const std::uint32_t moved_enum_payload = value(moved_enum, pointer(i32(), true));
    Instruction moved_enum_proof = instruction(Opcode::EnumPayload, pointer(i32(), true),
                                               {moved_enum_payload}, {move_destination});
    moved_enum_proof.variant = 0;
    moved_enum_proof.proof = 0;
    moved_enum_proof.base_token = move_destination;
    moved_enum.blocks[1].instructions.push_back(moved_enum_proof);
    ret(moved_enum, 1, kNoValue);
    ret(moved_enum, 2, kNoValue);
    moved_enum.proofs.push_back(BoundsProof{0, moved_enum_condition, 0, move_destination, kNoValue,
                                            kNoValue, kNoValue, true, 0});
    verify(moved_enum);

    Function same_block = valid;
    make_enum(same_block, 1, slot, 0, zero, seven);
    std::rotate(same_block.blocks[1].instructions.begin(),
                same_block.blocks[1].instructions.end() - 1,
                same_block.blocks[1].instructions.end());
    verify(same_block);

    Function guard_write = valid;
    const std::uint32_t byte_zero = integer_constant(guard_write, usize(), 8);
    Instruction guard_wipe = instruction(Opcode::Memset, unit(), {}, {slot, zero, byte_zero});
    guard_wipe.effects = Effect::WriteMemory;
    guard_write.blocks[0].instructions.push_back(guard_wipe);
    expectThrowContaining(guard_write, "invalidated");

    Function unreachable = valid;
    unreachable.blocks.resize(4);
    unreachable.blocks[3].id = 3;
    const std::uint32_t dead_payload = value(unreachable, pointer(i32(), true));
    Instruction dead =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {dead_payload}, {slot});
    dead.variant = 0;
    dead.proof = 0;
    dead.base_token = slot;
    unreachable.blocks[3].instructions.push_back(dead);
    ret(unreachable, 3, kNoValue);
    expectThrow(unreachable);

    Function bad_variant = valid;
    bad_variant.blocks[1].instructions[0].variant = 99;
    bad_variant.proofs[0].variant = 99;
    expectThrow(bad_variant);

    Function extra_operand = valid;
    extra_operand.blocks[1].instructions[0].operands.push_back(
        extra_operand.parameters.empty() ? slot : extra_operand.parameters[0].value);
    expectThrow(extra_operand);

    Function joined = function("enum_sibling", {}, unit(), 5);
    const std::uint32_t join_slot = stack_pointer(joined, choice, 1);
    const std::uint32_t join_zero = integer_constant(joined, u32(), 0);
    const std::uint32_t join_seven = integer_constant(joined, i32(), 7);
    const std::uint32_t join_one = value(joined, u32());
    joined.blocks[0].instructions.push_back(instruction(Opcode::Iconst, u32(), {join_one}, {}));
    joined.blocks[0].instructions.back().immediate = 1;
    const std::uint32_t join_condition = tag_and_compare(joined, 0, join_slot, 0);
    branch(joined, 0, join_condition, 1, 2);
    make_enum(joined, 1, join_slot, 0, join_zero, join_seven);
    jump(joined, 1, 3);
    make_enum(joined, 2, join_slot, 1, join_one, kNoValue);
    jump(joined, 2, 3);
    const std::uint32_t join_payload = value(joined, pointer(i32(), true));
    Instruction merged =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {join_payload}, {join_slot});
    merged.variant = 0;
    merged.proof = 0;
    merged.base_token = join_slot;
    joined.blocks[3].instructions.push_back(merged);
    ret(joined, 3, kNoValue);
    ret(joined, 4, kNoValue);
    joined.proofs.push_back(
        BoundsProof{0, join_condition, 0, join_slot, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(joined);

    const TypePtr pair = aggregate("Pair", {*i32(), *i32()});
    Function fields = function("field_copy", {pointer(pair, true)}, unit());
    const std::uint32_t pair_base = fields.parameters[0].value;
    const std::uint32_t first = value(fields, pointer(i32(), true));
    Instruction first_addr =
        instruction(Opcode::FieldAddr, pointer(i32(), true), {first}, {pair_base});
    first_addr.field_index = 0;
    fields.blocks[0].instructions.push_back(first_addr);
    const std::uint32_t second = value(fields, pointer(i32(), true));
    Instruction second_addr =
        instruction(Opcode::FieldAddr, pointer(i32(), true), {second}, {pair_base});
    second_addr.field_index = 1;
    fields.blocks[0].instructions.push_back(second_addr);
    const std::uint32_t count = value(fields, usize());
    Instruction size_bytes = instruction(Opcode::Iconst, usize(), {count}, {});
    size_bytes.immediate = 4;
    fields.blocks[0].instructions.push_back(size_bytes);
    Instruction disjoint = instruction(Opcode::Memcpy, unit(), {}, {first, second, count});
    disjoint.effects = Effect::ReadMemory | Effect::WriteMemory;
    fields.blocks[0].instructions.push_back(disjoint);
    ret(fields, 0, kNoValue);
    verify(fields);

    Function overlapping = fields;
    overlapping.blocks[0].instructions.back().effects = Effect::None;
    overlapping.blocks[0].instructions.pop_back();
    const std::uint32_t same_count = value(overlapping, usize());
    Instruction same_size = instruction(Opcode::Iconst, usize(), {same_count}, {});
    same_size.immediate = 4;
    overlapping.blocks[0].instructions.push_back(same_size);
    Instruction same = instruction(Opcode::Memcpy, unit(), {}, {first, first, same_count});
    same.effects = Effect::ReadMemory | Effect::WriteMemory;
    overlapping.blocks[0].instructions.push_back(same);
    expectThrow(overlapping);

    const TypePtr trio = aggregate(
        "Trio", {*scalar(Type::Kind::U64), *scalar(Type::Kind::U64), *scalar(Type::Kind::U64)});
    Function scaled = function("offset_copy", {pointer(trio, false), usize()}, unit());
    const std::uint32_t trio_base = scaled.parameters[0].value;
    const std::uint32_t two = integer_constant(scaled, usize(), 2);
    const std::uint32_t field_zero = value(scaled, pointer(scalar(Type::Kind::U64), false));
    Instruction zero_addr = instruction(Opcode::FieldAddr, pointer(scalar(Type::Kind::U64), false),
                                        {field_zero}, {trio_base});
    zero_addr.field_index = 0;
    scaled.blocks[0].instructions.push_back(zero_addr);
    const std::uint32_t field_two = value(scaled, pointer(scalar(Type::Kind::U64), false));
    Instruction two_addr = instruction(Opcode::FieldAddr, pointer(scalar(Type::Kind::U64), false),
                                       {field_two}, {trio_base});
    two_addr.field_index = 2;
    scaled.blocks[0].instructions.push_back(two_addr);
    const std::uint32_t moved = value(scaled, pointer(scalar(Type::Kind::U64), false));
    scaled.blocks[0].instructions.push_back(instruction(Opcode::PtrOffsetUnsafe,
                                                        pointer(scalar(Type::Kind::U64), false),
                                                        {moved}, {field_zero, two}));
    const std::uint32_t eight = value(scaled, usize());
    Instruction overlap_size = instruction(Opcode::Iconst, usize(), {eight}, {});
    overlap_size.immediate = 8;
    scaled.blocks[0].instructions.push_back(overlap_size);
    Instruction overlap = instruction(Opcode::Memcpy, unit(), {}, {moved, field_two, eight});
    overlap.effects = Effect::ReadMemory | Effect::WriteMemory;
    scaled.blocks[0].instructions.push_back(overlap);
    ret(scaled, 0, kNoValue);
    expectThrow(scaled);

    Function reinterpreted = function("reinterpret_copy", {pointer(pair, false)}, unit());
    const std::uint32_t original = reinterpreted.parameters[0].value;
    const std::uint32_t view = value(reinterpreted, pointer(pair, false));
    reinterpreted.blocks[0].instructions.push_back(
        instruction(Opcode::PtrReinterpretUnsafe, pointer(pair, false), {view}, {original}));
    const std::uint32_t viewed_field = value(reinterpreted, pointer(i32(), false));
    Instruction viewed_addr =
        instruction(Opcode::FieldAddr, pointer(i32(), false), {viewed_field}, {view});
    viewed_addr.field_index = 0;
    reinterpreted.blocks[0].instructions.push_back(viewed_addr);
    const std::uint32_t view_count = value(reinterpreted, usize());
    Instruction view_size = instruction(Opcode::Iconst, usize(), {view_count}, {});
    view_size.immediate = 4;
    reinterpreted.blocks[0].instructions.push_back(view_size);
    Instruction viewpoint =
        instruction(Opcode::Memcpy, unit(), {}, {original, viewed_field, view_count});
    viewpoint.effects = Effect::ReadMemory | Effect::WriteMemory;
    reinterpreted.blocks[0].instructions.push_back(viewpoint);
    ret(reinterpreted, 0, kNoValue);
    expectThrow(reinterpreted);

    Function plain = function("non_enum_make", {}, unit());
    const std::uint32_t plain_slot = stack_pointer(plain, pair, 4);
    const std::uint32_t plain_tag = integer_constant(plain, u32(), 0);
    Instruction bad_make = instruction(Opcode::EnumMake, unit(), {}, {plain_slot, plain_tag});
    bad_make.variant = 0;
    bad_make.effects = Effect::WriteMemory;
    plain.blocks[0].instructions.push_back(bad_make);
    ret(plain, 0, kNoValue);
    expectThrow(plain);
}

} // namespace

void testEnumDataflowMatrix() {
    const TypePtr choice = enum_type("Choice", {*i32(), *unit()});
    const TypePtr other_choice = enum_type("OtherChoice", {*i32(), *i32()});

    Function second = function("enum_second_symbolic", {pointer(choice, true)}, unit(), 3);
    const std::uint32_t second_other = second.parameters[0].value;
    const std::uint32_t second_slot = stack_pointer(second, choice, 1);
    const std::uint32_t second_zero = integer_constant(second, u32(), 0);
    const std::uint32_t second_seven = integer_constant(second, i32(), 7);
    make_enum(second, 0, second_slot, 0, second_zero, second_seven);
    const std::uint32_t second_condition = tag_and_compare(second, 0, second_slot, 0);
    branch(second, 0, second_condition, 1, 2);
    const std::uint32_t second_payload = value(second, pointer(i32(), true));
    Instruction second_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {second_payload}, {second_other});
    second_proof.variant = 0;
    second_proof.proof = 0;
    second_proof.base_token = second_other;
    second.blocks[1].instructions.push_back(second_proof);
    ret(second, 1, kNoValue);
    ret(second, 2, kNoValue);
    second.proofs.push_back(
        BoundsProof{0, second_condition, 0, second_slot, kNoValue, kNoValue, kNoValue, true, 0});
    expectThrow(second);

    Function both = function("enum_both_branches", {boolean()}, unit(), 6);
    const std::uint32_t both_condition = both.parameters[0].value;
    branch(both, 0, both_condition, 1, 2);
    const std::uint32_t both_slot = stack_pointer(both, choice, 1);
    const std::uint32_t both_zero = integer_constant(both, u32(), 0);
    const std::uint32_t both_seven = integer_constant(both, i32(), 7);
    make_enum(both, 1, both_slot, 0, both_zero, both_seven);
    make_enum(both, 2, both_slot, 0, both_zero, both_seven);
    jump(both, 1, 3);
    jump(both, 2, 3);
    const std::uint32_t both_guard = tag_and_compare(both, 3, both_slot, 0);
    branch(both, 3, both_guard, 4, 5);
    const std::uint32_t both_payload = value(both, pointer(i32(), true));
    Instruction both_proof =
        instruction(Opcode::EnumPayload, pointer(i32(), true), {both_payload}, {both_slot});
    both_proof.variant = 0;
    both_proof.proof = 0;
    both_proof.base_token = both_slot;
    both.blocks[4].instructions.push_back(both_proof);
    ret(both, 4, kNoValue);
    ret(both, 5, kNoValue);
    both.proofs.push_back(
        BoundsProof{0, both_guard, 3, both_slot, kNoValue, kNoValue, kNoValue, true, 0});
    verify(both);
}

void testVerifierPinMatrix() {
    const TypePtr choice = enum_type("PinChoice", {*i32(), *unit()});

    // 5.3/join: the guard edge only refines the tag key. The payload reads a
    // moved key whose joined state is unknown because the branches disagree; a
    // join that keeps one Definite cell and its origin would accept this.
    {
        Function fn = function("enum_merge_origin", {boolean()}, unit(), 6);
        const std::uint32_t first = fn.parameters[0].value;
        const std::uint32_t source = stack_pointer(fn, choice, 1);
        const std::uint32_t destination = stack_pointer(fn, choice, 2);
        branch(fn, 0, first, 1, 2);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t one = integer_constant(fn, u32(), 1);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 1, source, 0, zero, seven);
        make_enum(fn, 2, source, 1, one, kNoValue);
        for (const std::uint32_t block : {1U, 2U}) {
            Instruction move =
                instruction(Opcode::AggregateMove, unit(), {}, {destination, source});
            move.effects = Effect::ReadMemory | Effect::WriteMemory;
            fn.blocks[block].instructions.push_back(move);
            jump(fn, block, 3);
        }
        const std::uint32_t guard = tag_and_compare(fn, 3, source, 0);
        branch(fn, 3, guard, 4, 5);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction refined =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {destination});
        refined.variant = 0;
        refined.proof = 0;
        refined.base_token = destination;
        fn.blocks[4].instructions.push_back(refined);
        ret(fn, 4, kNoValue);
        ret(fn, 5, kNoValue);
        fn.proofs.push_back(
            BoundsProof{0, guard, 3, destination, kNoValue, kNoValue, kNoValue, true, 0});
        expectThrowContaining(fn, "does not match the payload location");
    }

    const auto fat = fat_reference(i32(), false);
    const auto holder = aggregate("PinHolder", {*i32(), *fat});

    // F1: copy keeps the source slot live; move invalidates it.
    {
        Function fn = function("descriptor_copy", {pointer(i32(), false), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t source = stack_pointer(fn, fat, 1);
        const std::uint32_t destination = stack_pointer(fn, fat, 2);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {source, data, length});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        const std::uint32_t source_value = value(fn, fat);
        Instruction source_load = instruction(Opcode::FatrefLoad, fat, {source_value}, {source});
        source_load.carrier = 0;
        source_load.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(source_load);
        Instruction copy = instruction(Opcode::FatrefStore, fat, {}, {destination, data, length});
        copy.carrier = 1;
        copy.source_carrier = 0;
        copy.destination_carrier = 1;
        copy.copy_transfer = true;
        copy.effects = Effect::WriteMemory;
        const std::size_t copy_index = fn.blocks[0].instructions.size();
        fn.blocks[0].instructions.push_back(copy);
        const std::uint32_t source_again = value(fn, fat);
        Instruction kept = instruction(Opcode::FatrefLoad, fat, {source_again}, {source});
        kept.carrier = 0;
        kept.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(kept);
        const std::uint32_t destination_value = value(fn, fat);
        Instruction copied =
            instruction(Opcode::FatrefLoad, fat, {destination_value}, {destination});
        copied.carrier = 1;
        copied.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(copied);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        fn.fat_carriers.push_back(
            FatCarrier{1, data, length, i32(), false, false, 2, {}, true, kNoValue, kNoValue});
        verify(fn);

        fn.blocks[0].instructions[copy_index].copy_transfer = false;
        expectThrowContaining(fn, "uninitialized");
    }
    {
        Function fn =
            function("descriptor_transfer_metadata", {pointer(i32(), false), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t slot = stack_pointer(fn, fat, 1);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {slot, data, length});
        store.carrier = 0;
        store.source_carrier = 0;
        store.copy_transfer = true;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "transfer metadata");
    }

    // 5.2: a slot only holds the carrier that was stored into it.
    {
        Function fn =
            function("descriptor_carrier_mismatch", {pointer(i32(), false), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t slot = stack_pointer(fn, fat, 1);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {slot, data, length});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        const std::uint32_t loaded = value(fn, fat);
        Instruction wrong = instruction(Opcode::FatrefLoad, fat, {loaded}, {slot});
        wrong.carrier = 1;
        wrong.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(wrong);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        fn.fat_carriers.push_back(
            FatCarrier{1, data, length, i32(), false, false, 2, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "uninitialized");
    }
    {
        Function fn = function("descriptor_slot_type", {pointer(i32(), true), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t slot = stack_pointer(fn, fat, 1);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {slot, data, length});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), true, false, 1, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "fatref.store malformed");
    }
    {
        Function fn = function("memcpy_descriptor_destination",
                               {pointer(holder, true), pointer(i32(), true)}, unit());
        const std::uint32_t destination = fn.parameters[0].value;
        const std::uint32_t source = fn.parameters[1].value;
        const std::uint32_t count = integer_constant(fn, usize(), 16);
        Instruction copy = instruction(Opcode::Memcpy, unit(), {}, {destination, source, count});
        copy.effects = Effect::ReadMemory | Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(copy);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "live descriptor");
    }
    {
        Function fn = function("insertvalue_descriptor", {pointer(i32(), false), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t base = stack_pointer(fn, holder, 1);
        const std::uint32_t field = value(fn, pointer(fat, true));
        Instruction address = instruction(Opcode::FieldAddr, pointer(fat, true), {field}, {base});
        address.field_index = 1;
        fn.blocks[0].instructions.push_back(address);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {field, data, length});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        const std::uint32_t made = value(fn, fat);
        Instruction make = instruction(Opcode::FatrefMake, fat, {made}, {data, length});
        make.carrier = 1;
        fn.blocks[0].instructions.push_back(make);
        Instruction insert = instruction(Opcode::InsertValue, unit(), {}, {base, made});
        insert.field_index = 1;
        insert.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(insert);
        const std::uint32_t loaded = value(fn, fat);
        Instruction load = instruction(Opcode::FatrefLoad, fat, {loaded}, {field});
        load.carrier = 0;
        load.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(load);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        fn.fat_carriers.push_back(
            FatCarrier{1, data, length, i32(), false, false, 2, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "uninitialized");
    }

    // F4: slice/string shapes and slot/carrier agreement.
    {
        Function fn = function("slice_from_array", {usize()}, unit());
        const std::uint32_t mutable_data = stack_pointer(fn, i32(), 1);
        const std::uint32_t data = value(fn, pointer(i32(), false));
        Instruction qualify =
            instruction(Opcode::PtrQualify, pointer(i32(), false), {data}, {mutable_data});
        fn.blocks[0].instructions.push_back(qualify);
        // A four-byte i32 object holds exactly one element; the declared length
        // must not exceed the object it was derived from.
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t result = value(fn, fat);
        Instruction slice = instruction(Opcode::SliceFromArray, fat, {result}, {data, length});
        slice.carrier = 0;
        fn.blocks[0].instructions.push_back(slice);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        verify(fn);

        fn.blocks[0].instructions.back().type = fat_reference(scalar(Type::Kind::U64), false);
        fn.values[result] = fat_reference(scalar(Type::Kind::U64), false);
        expectThrowContaining(fn, "slice.from.array");
    }
    {
        Function fn = function("string_literal", {}, unit());
        const TypePtr byte = scalar(Type::Kind::U8);
        // String bytes come from an immutable global symbol, not the stack.
        const std::uint32_t symbol = integer_constant(fn, usize(), 7);
        const std::uint32_t data = value(fn, pointer(byte, false));
        Instruction global =
            instruction(Opcode::GlobalAddr, pointer(byte, false), {data}, {symbol});
        fn.blocks[0].instructions.push_back(global);
        const std::uint32_t length = integer_constant(fn, usize(), 5);
        const std::uint32_t result = value(fn, fat_reference(byte, false));
        Instruction literal = instruction(Opcode::StringLiteral, fat_reference(byte, false),
                                          {result}, {data, length});
        literal.carrier = 0;
        fn.blocks[0].instructions.push_back(literal);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, byte, false, true, 1, {}, true, kNoValue, kNoValue});
        verify(fn);

        fn.fat_carriers[0].is_string = false;
        expectThrowContaining(fn, "string literal");
    }

    // R7-1: every write operation needs a mutable destination.
    {
        Function fn = function("store_const_destination", {pointer(i32(), false), i32()}, unit());
        fn.blocks[0].instructions.push_back(instruction(
            Opcode::Store, i32(), {}, {fn.parameters[0].value, fn.parameters[1].value}));
        fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        Function fn =
            function("memset_const_destination", {pointer(i32(), false), i32(), usize()}, unit());
        Instruction fill =
            instruction(Opcode::Memset, unit(), {},
                        {fn.parameters[0].value, fn.parameters[1].value, fn.parameters[2].value});
        fill.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(fill);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        Function fn = function("memcpy_const_destination",
                               {pointer(i32(), false), pointer(i32(), true), usize()}, unit());
        Instruction copy =
            instruction(Opcode::Memcpy, unit(), {},
                        {fn.parameters[0].value, fn.parameters[1].value, fn.parameters[2].value});
        copy.effects = Effect::ReadMemory | Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(copy);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        const TypePtr r7_pair = aggregate("PinWritePair", {*i32(), *i32()});
        Function fn = function("aggregate_make_const_destination",
                               {pointer(r7_pair, false), i32(), i32()}, unit());
        fn.blocks[0].instructions.push_back(
            instruction(Opcode::AggregateMake, unit(), {},
                        {fn.parameters[0].value, fn.parameters[1].value, fn.parameters[2].value}));
        fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        const TypePtr r7_pair = aggregate("PinWriteCopyPair", {*i32(), *i32()});
        Function fn = function("aggregate_copy_const_destination",
                               {pointer(r7_pair, false), pointer(r7_pair, true)}, unit());
        fn.blocks[0].instructions.push_back(instruction(
            Opcode::AggregateCopy, unit(), {}, {fn.parameters[0].value, fn.parameters[1].value}));
        fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        const TypePtr r7_pair = aggregate("PinWriteMovePair", {*i32(), *i32()});
        Function fn = function("aggregate_move_const_destination",
                               {pointer(r7_pair, false), pointer(r7_pair, true)}, unit());
        fn.blocks[0].instructions.push_back(instruction(
            Opcode::AggregateMove, unit(), {}, {fn.parameters[0].value, fn.parameters[1].value}));
        fn.blocks[0].instructions.back().effects = Effect::ReadMemory | Effect::WriteMemory;
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        Function fn = function("enum_make_const_destination", {pointer(choice, false)}, unit());
        const std::uint32_t tag = integer_constant(fn, u32(), 0);
        fn.blocks[0].instructions.push_back(
            instruction(Opcode::EnumMake, unit(), {}, {fn.parameters[0].value, tag}));
        fn.blocks[0].instructions.back().variant = 0;
        fn.blocks[0].instructions.back().effects = Effect::WriteMemory;
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        const TypePtr r7_pair = aggregate("PinWriteInsertPair", {*i32(), *i32()});
        Function fn =
            function("insert_value_const_destination", {pointer(r7_pair, false), i32()}, unit());
        Instruction insert = instruction(Opcode::InsertValue, unit(), {},
                                         {fn.parameters[0].value, fn.parameters[1].value});
        insert.field_index = 1;
        insert.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(insert);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "const-qualified");
    }
    {
        Function fn = function(
            "fatref_store_const_destination",
            {pointer(fat_reference(i32(), false), false), pointer(i32(), false), usize()}, unit());
        Instruction store =
            instruction(Opcode::FatrefStore, unit(), {},
                        {fn.parameters[0].value, fn.parameters[1].value, fn.parameters[2].value});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             i32(),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "const-qualified");
    }

    // R7-2: constness cannot be strengthened by address projections.
    {
        const TypePtr r7_pair = aggregate("PinConstPair", {*i32(), *i32()});
        Function fn = function("field_addr_const_to_mut", {pointer(r7_pair, false)}, unit());
        Instruction field =
            instruction(Opcode::FieldAddr, pointer(i32(), true), {value(fn, pointer(i32(), true))},
                        {fn.parameters[0].value});
        field.field_index = 0;
        fn.blocks[0].instructions.push_back(field);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "field.addr");
    }

    // R7-3: fat-reference projections must match the operand's fat-reference type.
    {
        Function fn = function("fatref_data_element_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false), usize()}, unit());
        Instruction data = instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false),
                                       {value(fn, pointer(scalar(Type::Kind::U64), false))},
                                       {fn.parameters[0].value});
        data.carrier = 0;
        fn.blocks[0].instructions.push_back(data);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "component extraction");
    }
    {
        Function fn =
            function("fatref_data_shared_to_mut", {fat, pointer(i32(), true), usize()}, unit());
        Instruction data = instruction(Opcode::FatrefData, pointer(i32(), true),
                                       {value(fn, pointer(i32(), true))}, {fn.parameters[0].value});
        data.carrier = 0;
        fn.blocks[0].instructions.push_back(data);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             i32(),
                                             true,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "component extraction");
    }
    {
        Function fn = function("slice_element_addr_fatref_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false), usize()}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check =
            instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, fn.parameters[2].value});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element = instruction(
            Opcode::SliceElementAddr, pointer(scalar(Type::Kind::U64), false),
            {value(fn, pointer(scalar(Type::Kind::U64), false))}, {fn.parameters[0].value, index});
        element.carrier = 0;
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, fn.parameters[2].value, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "slice element address");
    }

    // R7-4: joined cells written as different enum types carry no type fact.
    {
        const TypePtr j1 = enum_type("PinJoinOne", {*i32(), *unit()});
        const TypePtr j2 = enum_type("PinJoinTwo", {*i32(), *unit()});
        Function fn = function("enum_join_type_conflict", {boolean()}, unit(), 6);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        branch(fn, 0, fn.parameters[0].value, 1, 2);
        const std::uint32_t first = stack_pointer(fn, j1, 1);
        make_enum(fn, 1, first, 0, zero, seven);
        jump(fn, 1, 3);
        const std::uint32_t second = stack_pointer(fn, j2, 1);
        make_enum(fn, 2, second, 0, zero, seven);
        jump(fn, 2, 3);
        const std::uint32_t guard = tag_and_compare(fn, 3, first, 0);
        branch(fn, 3, guard, 4, 5);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction read =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {first});
        read.variant = 0;
        read.proof = 0;
        read.base_token = first;
        fn.blocks[4].instructions.push_back(read);
        ret(fn, 4, kNoValue);
        ret(fn, 5, kNoValue);
        fn.proofs.push_back(BoundsProof{0, guard, 3, first, kNoValue, kNoValue, kNoValue, true, 0});
        expectThrowContaining(fn, "lacks a definite matching variant");
    }

    // R7-5: an unsafe offset may weaken mutability but never strengthen it.
    {
        Function fn = function("offset_const_to_mut", {pointer(i32(), false), usize()}, unit());
        fn.blocks[0].instructions.push_back(instruction(
            Opcode::PtrOffsetUnsafe, pointer(i32(), true), {value(fn, pointer(i32(), true))},
            {fn.parameters[0].value, fn.parameters[1].value}));
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "pointer offset");
    }

    // R7-6: the slot's declared fat reference must equal the loaded type.
    {
        Function fn = function(
            "descriptor_load_slot_mutability",
            {pointer(fat_reference(i32(), false), true), pointer(i32(), true), usize()}, unit());
        const std::uint32_t result = value(fn, fat_reference(i32(), true));
        Instruction load = instruction(Opcode::FatrefLoad, fat_reference(i32(), true), {result},
                                       {fn.parameters[0].value});
        load.carrier = 0;
        load.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(load);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             i32(),
                                             true,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "slot type mismatch");
    }

    // R7-7: slice length is a compile-time constant; string data is a global.
    {
        Function fn =
            function("slice_non_constant_length", {pointer(i32(), true), usize()}, unit());
        Instruction slice = instruction(Opcode::SliceFromArray, fat_reference(i32(), true),
                                        {value(fn, fat_reference(i32(), true))},
                                        {fn.parameters[0].value, fn.parameters[1].value});
        slice.carrier = 0;
        fn.blocks[0].instructions.push_back(slice);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             fn.parameters[1].value,
                                             i32(),
                                             true,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "slice.from.array");
    }
    {
        Function fn = function("string_non_global_data", {}, unit());
        const TypePtr byte = scalar(Type::Kind::U8);
        const std::uint32_t mutable_data = stack_pointer(fn, byte, 1);
        const std::uint32_t data = value(fn, pointer(byte, false));
        fn.blocks[0].instructions.push_back(
            instruction(Opcode::PtrQualify, pointer(byte, false), {data}, {mutable_data}));
        const std::uint32_t length = integer_constant(fn, usize(), 5);
        Instruction literal = instruction(Opcode::StringLiteral, fat_reference(byte, false),
                                          {value(fn, fat_reference(byte, false))}, {data, length});
        literal.carrier = 0;
        fn.blocks[0].instructions.push_back(literal);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, byte, false, true, 1, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "string literal");
    }

    // R9: null-pointee values are rejected where they are defined, so a pointer
    // without a pointee can never reach the per-opcode checks.
    {
        Function fn = function("null_pointee_stack_addr", {pointer(i32(), false)}, unit());
        Instruction made = instruction(Opcode::StackAddr, pointer(nullptr, false),
                                       {value(fn, pointer(nullptr, false))}, {});
        made.allocation = 1;
        fn.blocks[0].instructions.push_back(made);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "result type mismatch");
    }
    {
        Function fn = function("null_pointee_parameter", {pointer(nullptr, false)}, unit());
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "parameter type mismatch");
    }

    // R8: bounds proofs and projections are tied to the slice's carrier.
    {
        Function fn =
            function("element_addr_const_to_mut", {pointer(i32(), false), usize()}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check =
            instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, fn.parameters[1].value});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(i32(), true),
                        {value(fn, pointer(i32(), true))}, {fn.parameters[0].value, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(
            BoundsProof{0, 0, 1, 7, index, fn.parameters[1].value, kNoValue, false, 0});
        expectThrowContaining(fn, "element address");
    }
    {
        Function fn = function("slice_bounds_length_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false), usize()}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element = instruction(
            Opcode::SliceElementAddr, pointer(scalar(Type::Kind::U64), false),
            {value(fn, pointer(scalar(Type::Kind::U64), false))}, {fn.parameters[0].value, index});
        element.carrier = 0;
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             integer_constant(fn, usize(), 1),
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "proof length mismatch");
    }
    {
        Function fn = function("slice_proof_carrier_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false), usize()}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check =
            instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, fn.parameters[2].value});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element = instruction(
            Opcode::SliceElementAddr, pointer(scalar(Type::Kind::U64), false),
            {value(fn, pointer(scalar(Type::Kind::U64), false))}, {fn.parameters[0].value, index});
        element.carrier = 0;
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, fn.parameters[2].value, 1, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "proof carrier mismatch");
    }
    {
        Function fn = function("slice_operand_carrier_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction slice =
            instruction(Opcode::SliceFromArray, fat_reference(scalar(Type::Kind::U64), false),
                        {value(fn, fat_reference(scalar(Type::Kind::U64), false))},
                        {fn.parameters[1].value, length});
        slice.carrier = 0;
        fn.blocks[1].instructions.push_back(slice);
        Instruction element = instruction(
            Opcode::SliceElementAddr, pointer(scalar(Type::Kind::U64), false),
            {value(fn, pointer(scalar(Type::Kind::U64), false))}, {slice.results[0], index});
        element.carrier = 1;
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 1, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        fn.fat_carriers.push_back(FatCarrier{1,
                                             fn.parameters[1].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "slice element address");
    }

    {
        Function fn = function("fatref_data_carrier_mismatch",
                               {fat, pointer(scalar(Type::Kind::U64), false), usize()}, unit());
        const std::uint32_t made = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {made},
                        {fn.parameters[1].value, fn.parameters[2].value});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        Instruction data =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {made});
        data.carrier = 1;
        fn.blocks[0].instructions.push_back(data);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        fn.fat_carriers.push_back(FatCarrier{1,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "component extraction");
    }
    {
        const TypePtr byte = scalar(Type::Kind::U8);
        Function fn =
            function("string_non_constant_length", {pointer(byte, false), usize()}, unit());
        Instruction literal = instruction(Opcode::StringLiteral, fat_reference(byte, false),
                                          {value(fn, fat_reference(byte, false))},
                                          {fn.parameters[0].value, fn.parameters[1].value});
        literal.carrier = 0;
        fn.blocks[0].instructions.push_back(literal);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             fn.parameters[1].value,
                                             byte,
                                             false,
                                             true,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "string literal");
    }
    // R9: a declared result whose SSA value has a different type must be rejected.
    {
        Function fn = function("result_type_confusion",
                               {fat, pointer(scalar(Type::Kind::U8), false), usize()}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check =
            instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, fn.parameters[2].value});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element = instruction(
            Opcode::SliceElementAddr, pointer(scalar(Type::Kind::U8), false),
            {value(fn, pointer(scalar(Type::Kind::U64), false))}, {fn.parameters[0].value, index});
        element.carrier = 0;
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, fn.parameters[2].value, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U8),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "result type mismatch");
    }
    // R9: a projection on a fat-reference parameter has no producing carrier.
    {
        Function fn = function("fatref_parameter_projection",
                               {fat_reference(scalar(Type::Kind::U64), false),
                                pointer(scalar(Type::Kind::U64), false), usize()},
                               unit());
        Instruction data = instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false),
                                       {value(fn, pointer(scalar(Type::Kind::U64), false))},
                                       {fn.parameters[0].value});
        data.carrier = 0;
        fn.blocks[0].instructions.push_back(data);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[1].value,
                                             fn.parameters[2].value,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "component extraction");
    }
    // R9: string length must be a compile-time constant even with global data.
    {
        Function fn = function("string_non_constant_length_with_global", {usize()}, unit());
        const TypePtr byte = scalar(Type::Kind::U8);
        const std::uint32_t symbol = integer_constant(fn, usize(), 7);
        const std::uint32_t data = value(fn, pointer(byte, false));
        fn.blocks[0].instructions.push_back(
            instruction(Opcode::GlobalAddr, pointer(byte, false), {data}, {symbol}));
        Instruction literal =
            instruction(Opcode::StringLiteral, fat_reference(byte, false),
                        {value(fn, fat_reference(byte, false))}, {data, fn.parameters[0].value});
        literal.carrier = 0;
        fn.blocks[0].instructions.push_back(literal);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(FatCarrier{
            0, data, fn.parameters[0].value, byte, false, true, 1, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "string literal");
    }

    // R10-F1: element.addr derived from a carrier must use that carrier's length.
    {
        Function fn = function("element_addr_carrier_length",
                               {pointer(scalar(Type::Kind::U64), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {raw, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    // R11-F1: carrier identity survives element.addr and pointer offsets.
    {
        Function fn = function("element_addr_projection_chain",
                               {pointer(scalar(Type::Kind::U64), false)}, unit(), 5);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t zero = integer_constant(fn, usize(), 0);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t inner_valid = value(fn, boolean());
        Instruction inner_check =
            instruction(Opcode::BoundsCheck, boolean(), {inner_valid}, {zero, length});
        inner_check.guard = 0;
        inner_check.base_token = 7;
        fn.blocks[0].instructions.push_back(inner_check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, inner_valid, 0, 1});
        branch(fn, 0, inner_valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        Instruction inner =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {raw, zero});
        inner.proof = 0;
        inner.base_token = 7;
        fn.blocks[1].instructions.push_back(inner);
        const std::uint32_t outer_index = integer_constant(fn, usize(), 999);
        const std::uint32_t outer_bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t outer_valid = value(fn, boolean());
        Instruction outer_check =
            instruction(Opcode::BoundsCheck, boolean(), {outer_valid}, {outer_index, outer_bound});
        outer_check.guard = 1;
        outer_check.base_token = 7;
        fn.blocks[1].instructions.push_back(outer_check);
        fn.guards.push_back(Guard{1, GuardKind::Bounds, outer_valid, 1, 3});
        branch(fn, 1, outer_valid, 3, 4);
        Instruction outer =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {raw, outer_index});
        outer.proof = 1;
        outer.base_token = 7;
        fn.blocks[3].instructions.push_back(outer);
        ret(fn, 3, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.blocks[4].terminator.kind = TerminatorKind::Trap;
        fn.blocks[4].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, zero, length, 0, false, 0});
        fn.proofs.push_back(BoundsProof{1, 1, 3, 7, outer_index, outer_bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    {
        Function fn = function("element_addr_offset_chain",
                               {pointer(scalar(Type::Kind::U64), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        const std::uint32_t offset = integer_constant(fn, usize(), 999);
        const std::uint32_t moved = value(fn, pointer(scalar(Type::Kind::U64), false));
        fn.blocks[1].instructions.push_back(instruction(Opcode::PtrOffsetUnsafe,
                                                        pointer(scalar(Type::Kind::U64), false),
                                                        {moved}, {raw, offset}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {moved, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    // R11-F2: a malformed carrier id must be a diagnostic, never an out-of-range read.
    {
        Function fn = function("element_addr_carrier_out_of_range",
                               {pointer(scalar(Type::Kind::U64), false)}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, index});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw},
                        {fn.parameters[0].value});
        projection.carrier = 999;
        fn.blocks[1].instructions.push_back(projection);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {raw, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, index, 999, false, 0});
        expectThrowContaining(fn, "carrier id out of range");
    }

    // R12-F1: a pointer origin defined after its use in vector order must still be found.
    {
        Function fn = function("element_addr_order_chain",
                               {pointer(scalar(Type::Kind::U64), false), boolean()}, unit(), 6);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        branch(fn, 0, fn.parameters[1].value, 2, 3);
        const std::uint32_t left = value(fn, pointer(scalar(Type::Kind::U64), false));
        const std::uint32_t right = value(fn, pointer(scalar(Type::Kind::U64), false));
        const std::uint32_t merged = value(fn, pointer(scalar(Type::Kind::U64), false));
        fn.blocks[1].phis.push_back(
            Phi{merged, pointer(scalar(Type::Kind::U64), false), {{2, left}, {3, right}}});
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[1].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 1, 4});
        branch(fn, 1, valid, 4, 5);
        Instruction left_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {left}, {data});
        left_projection.carrier = 0;
        fn.blocks[2].instructions.push_back(left_projection);
        jump(fn, 2, 1);
        Instruction right_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {right}, {data});
        right_projection.carrier = 0;
        fn.blocks[3].instructions.push_back(right_projection);
        jump(fn, 3, 1);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {merged, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[4].instructions.push_back(element);
        ret(fn, 4, kNoValue);
        fn.blocks[5].terminator.kind = TerminatorKind::Trap;
        fn.blocks[5].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 4, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    // R12-F2: field.addr, select and phi keep the origin; disagreeing select origins are
    // rejected conservatively.
    {
        Function fn = function(
            "element_addr_field_chain",
            {pointer(aggregate("Pair64", {*scalar(Type::Kind::U64), *scalar(Type::Kind::U64)}),
                     false)},
            unit(), 3);
        const TypePtr pair =
            aggregate("Pair64", {*scalar(Type::Kind::U64), *scalar(Type::Kind::U64)});
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(pair, false));
        Instruction make = instruction(Opcode::FatrefMake, fat_reference(pair, false), {data},
                                       {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(pair, false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(pair, false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        const std::uint32_t field_ptr = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction field = instruction(Opcode::FieldAddr, pointer(scalar(Type::Kind::U64), false),
                                        {field_ptr}, {raw});
        field.field_index = 0;
        fn.blocks[1].instructions.push_back(field);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {field_ptr, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             pair,
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    {
        Function fn = function("element_addr_select_chain",
                               {pointer(scalar(Type::Kind::U64), false), boolean()}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::U64), false));
        fn.blocks[1].instructions.push_back(
            instruction(Opcode::Select, pointer(scalar(Type::Kind::U64), false), {chosen},
                        {fn.parameters[1].value, raw, raw}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {chosen, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    {
        Function fn = function("element_addr_phi_chain",
                               {pointer(scalar(Type::Kind::U64), false), boolean()}, unit(), 6);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 999);
        const std::uint32_t bound = integer_constant(fn, usize(), 1000);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        branch(fn, 0, fn.parameters[1].value, 1, 2);
        const std::uint32_t left = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction left_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {left}, {data});
        left_projection.carrier = 0;
        fn.blocks[1].instructions.push_back(left_projection);
        jump(fn, 1, 3);
        const std::uint32_t right = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction right_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {right}, {data});
        right_projection.carrier = 0;
        fn.blocks[2].instructions.push_back(right_projection);
        jump(fn, 2, 3);
        const std::uint32_t merged = value(fn, pointer(scalar(Type::Kind::U64), false));
        fn.blocks[3].phis.push_back(
            Phi{merged, pointer(scalar(Type::Kind::U64), false), {{1, left}, {2, right}}});
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, bound});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[3].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 3, 4});
        branch(fn, 3, valid, 4, 5);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {merged, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[4].instructions.push_back(element);
        ret(fn, 4, kNoValue);
        fn.blocks[5].terminator.kind = TerminatorKind::Trap;
        fn.blocks[5].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 4, 7, index, bound, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    // R12-F4: a proof naming a different carrier of equal length is rejected.
    {
        Function fn = function("element_addr_carrier_mismatch",
                               {pointer(scalar(Type::Kind::U64), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t data = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {data},
                        {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[0].instructions.push_back(make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction projection =
            instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw}, {data});
        projection.carrier = 0;
        fn.blocks[1].instructions.push_back(projection);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {raw, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 1, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        fn.fat_carriers.push_back(FatCarrier{1,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address carrier mismatch");
    }
    // R12-F2: disagreeing origins are rejected conservatively.
    {
        Function fn = function("element_addr_ambiguous_origin",
                               {pointer(scalar(Type::Kind::U64), false),
                                pointer(scalar(Type::Kind::U64), false), boolean()},
                               unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t first = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        const std::uint32_t second = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction first_make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {first},
                        {fn.parameters[0].value, length});
        first_make.carrier = 0;
        fn.blocks[0].instructions.push_back(first_make);
        Instruction second_make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false), {second},
                        {fn.parameters[1].value, length});
        second_make.carrier = 1;
        fn.blocks[0].instructions.push_back(second_make);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t raw_first = value(fn, pointer(scalar(Type::Kind::U64), false));
        const std::uint32_t raw_second = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction first_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw_first}, {first});
        first_projection.carrier = 0;
        fn.blocks[1].instructions.push_back(first_projection);
        Instruction second_projection = instruction(
            Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false), {raw_second}, {second});
        second_projection.carrier = 1;
        fn.blocks[1].instructions.push_back(second_projection);
        const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::U64), false));
        fn.blocks[1].instructions.push_back(
            instruction(Opcode::Select, pointer(scalar(Type::Kind::U64), false), {chosen},
                        {fn.parameters[2].value, raw_first, raw_second}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {chosen, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        fn.fat_carriers.push_back(FatCarrier{1,
                                             fn.parameters[1].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "origin is ambiguous");
    }
    // R12-F3: an operand-less pointer instruction is rejected, not read.
    {
        Function fn = function("element_addr_without_operand", {}, unit());
        Instruction element = instruction(Opcode::ElementAddr, pointer(i32(), false),
                                          {value(fn, pointer(i32(), false))}, {});
        fn.blocks[0].instructions.push_back(element);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "SSA element address");
    }

    // R13-F1/F2: arity is checked before any operand read, with a valid proof present.
    {
        Function fn = function("element_addr_zero_operand_proof",
                               {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "element address malformed");
    }
    {
        Function fn = function("element_addr_one_operand_proof",
                               {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "element address malformed");
    }
    {
        Function fn = function("slice_element_addr_zero_operand_proof",
                               {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t fat_value = value(fn, fat_reference(scalar(Type::Kind::I32), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::I32), false),
                        {fat_value}, {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[1].instructions.push_back(make);
        Instruction element =
            instruction(Opcode::SliceElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {});
        element.proof = 0;
        element.base_token = 7;
        element.carrier = 0;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::I32),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "malformed");
    }
    // R13-F3: element.addr and slice.element.addr results carry their origin.
    {
        Function fn = function("element_addr_chain_operand",
                               {pointer(scalar(Type::Kind::U64), false), boolean()}, unit(), 4);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t longer = integer_constant(fn, usize(), 1000);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        const std::uint32_t long_valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 3);
        const std::uint32_t fat_value = value(fn, fat_reference(scalar(Type::Kind::U64), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::U64), false),
                        {fat_value}, {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[1].instructions.push_back(make);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction data = instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::U64), false),
                                       {raw}, {fat_value});
        data.carrier = 0;
        fn.blocks[1].instructions.push_back(data);
        const std::uint32_t first = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction inner = instruction(
            Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false), {first}, {raw, index});
        inner.proof = 0;
        inner.base_token = 7;
        fn.blocks[1].instructions.push_back(inner);
        Instruction long_check =
            instruction(Opcode::BoundsCheck, boolean(), {long_valid}, {index, longer});
        long_check.guard = 1;
        long_check.base_token = 7;
        fn.blocks[1].instructions.push_back(long_check);
        fn.guards.push_back(Guard{1, GuardKind::Bounds, long_valid, 1, 2});
        branch(fn, 1, long_valid, 2, 3);
        Instruction outer =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::U64), false),
                        {value(fn, pointer(scalar(Type::Kind::U64), false))}, {first, index});
        outer.proof = 1;
        outer.base_token = 7;
        fn.blocks[2].instructions.push_back(outer);
        ret(fn, 2, kNoValue);
        fn.blocks[3].terminator.kind = TerminatorKind::Trap;
        fn.blocks[3].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 0, false, 0});
        fn.proofs.push_back(BoundsProof{1, 1, 2, 7, index, longer, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::U64),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    {
        Function fn = function("element_addr_slice_operand",
                               {pointer(scalar(Type::Kind::I32), false), boolean()}, unit(), 4);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t longer = integer_constant(fn, usize(), 1000);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        const std::uint32_t long_valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 3);
        const std::uint32_t fat_value = value(fn, fat_reference(scalar(Type::Kind::I32), false));
        Instruction make =
            instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::I32), false),
                        {fat_value}, {fn.parameters[0].value, length});
        make.carrier = 0;
        fn.blocks[1].instructions.push_back(make);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction data = instruction(Opcode::FatrefData, pointer(scalar(Type::Kind::I32), false),
                                       {raw}, {fat_value});
        data.carrier = 0;
        fn.blocks[1].instructions.push_back(data);
        const std::uint32_t sliced = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slice =
            instruction(Opcode::SliceElementAddr, pointer(scalar(Type::Kind::I32), false), {sliced},
                        {fat_value, index});
        slice.proof = 0;
        slice.base_token = 7;
        slice.carrier = 0;
        fn.blocks[1].instructions.push_back(slice);
        Instruction long_check =
            instruction(Opcode::BoundsCheck, boolean(), {long_valid}, {index, longer});
        long_check.guard = 1;
        long_check.base_token = 7;
        fn.blocks[1].instructions.push_back(long_check);
        fn.guards.push_back(Guard{1, GuardKind::Bounds, long_valid, 1, 2});
        branch(fn, 1, long_valid, 2, 3);
        Instruction outer =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {sliced, index});
        outer.proof = 1;
        outer.base_token = 7;
        fn.blocks[2].instructions.push_back(outer);
        ret(fn, 2, kNoValue);
        fn.blocks[3].terminator.kind = TerminatorKind::Trap;
        fn.blocks[3].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, 0, false, 0});
        fn.proofs.push_back(BoundsProof{1, 1, 2, 7, index, longer, 0, false, 0});
        fn.fat_carriers.push_back(FatCarrier{0,
                                             fn.parameters[0].value,
                                             length,
                                             scalar(Type::Kind::I32),
                                             false,
                                             false,
                                             1,
                                             {},
                                             true,
                                             kNoValue,
                                             kNoValue});
        expectThrowContaining(fn, "element address length mismatch");
    }
    // Owner extent model: stack objects, declared globals and their bounds.
    {
        Function fn = function("stack_extent_positive", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        verify(fn);
    }
    {
        Function fn = function("stack_extent_oversized", {}, unit(), 3);
        const std::uint32_t claimed = integer_constant(fn, usize(), 4);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, claimed});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, claimed, kNoValue, false, 0});
        expectThrowContaining(fn, "extent length mismatch");
    }
    {
        Function fn = function("global_extent_positive", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t symbol = integer_constant(fn, usize(), 9);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(instruction(
            Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {base}, {symbol}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 4});
        verify(fn);
    }
    {
        Function fn = function("global_extent_unknown_symbol", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t symbol = integer_constant(fn, usize(), 9);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(instruction(
            Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {base}, {symbol}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "global symbol out of range");
    }
    // Owner extent model: unknown contributors stay unchecked; ambiguous origins are rejected.
    {
        Function fn = function("select_stack_param_extent",
                               {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t claimed = integer_constant(fn, usize(), 2);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, claimed});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(
            instruction(Opcode::Select, pointer(scalar(Type::Kind::I32), false), {chosen},
                        {valid, base, fn.parameters[0].value}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {chosen, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, claimed, kNoValue, false, 0});
        verify(fn);
    }
    {
        Function fn = function("select_two_stack_origins", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t first = value(fn, pointer(scalar(Type::Kind::I32), false));
        const std::uint32_t second = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction one =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {first}, {});
        one.allocation = 4;
        fn.blocks[1].instructions.push_back(one);
        Instruction two =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {second}, {});
        two.allocation = 5;
        fn.blocks[1].instructions.push_back(two);
        const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                        pointer(scalar(Type::Kind::I32), false),
                                                        {chosen}, {valid, first, second}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {chosen, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "origin is ambiguous");
    }
    {
        Function fn = function("global_extent_oversized", {}, unit(), 3);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t claimed = integer_constant(fn, usize(), 2);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, claimed});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t symbol = integer_constant(fn, usize(), 9);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(instruction(
            Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {base}, {symbol}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, claimed, kNoValue, false, 0});
        fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 4});
        expectThrowContaining(fn, "extent length mismatch");
    }
    {
        Function fn = function("global_size_not_multiple", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t symbol = integer_constant(fn, usize(), 9);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[1].instructions.push_back(instruction(
            Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {base}, {symbol}));
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 6});
        expectThrowContaining(fn, "not a multiple of the element size");
    }
    {
        Function fn = function("zero_size_element", {}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = value(fn, pointer(unit(), false));
        Instruction slot = instruction(Opcode::StackAddr, pointer(unit(), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        Instruction element = instruction(Opcode::ElementAddr, pointer(unit(), false),
                                          {value(fn, pointer(unit(), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "element size is zero");
    }
    // Owner extent model: offsets, unknown contributors and malformed types.
    const auto extent_case = [&](const std::string& name, auto make_base, std::uint64_t claimed,
                                 const char* expected) {
        Function fn = function(name, {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), claimed);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = make_base(fn, valid);
        Instruction element =
            instruction(Opcode::ElementAddr, pointer(scalar(Type::Kind::I32), false),
                        {value(fn, pointer(scalar(Type::Kind::I32), false))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        if (expected == nullptr) {
            verify(fn);
        } else {
            expectThrowContaining(fn, expected);
        }
    };
    extent_case(
        "unknown_second_merge",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t first = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::Select, pointer(scalar(Type::Kind::I32), false), {first},
                            {valid, base, fn.parameters[0].value}));
            const std::uint32_t second = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {second}, {valid, base, first}));
            return second;
        },
        2, nullptr);
    extent_case(
        "unknown_then_two_stack_origins",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t first = value(fn, pointer(scalar(Type::Kind::I32), false));
            const std::uint32_t second = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction one = instruction(Opcode::StackAddr,
                                          pointer(scalar(Type::Kind::I32), false), {first}, {});
            one.allocation = 4;
            fn.blocks[1].instructions.push_back(one);
            Instruction two = instruction(Opcode::StackAddr,
                                          pointer(scalar(Type::Kind::I32), false), {second}, {});
            two.allocation = 5;
            fn.blocks[1].instructions.push_back(two);
            const std::uint32_t merged = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::Select, pointer(scalar(Type::Kind::I32), false), {merged},
                            {valid, fn.parameters[0].value, first}));
            const std::uint32_t result = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {result}, {valid, merged, second}));
            return result;
        },
        1, "origin is ambiguous");
    extent_case(
        "global_field_offset",
        [](Function& fn, std::uint32_t) {
            const std::uint32_t symbol = integer_constant(fn, usize(), 9);
            const TypePtr global_holder =
                aggregate("PinHolder", {*scalar(Type::Kind::I32), *scalar(Type::Kind::I32)});
            const std::uint32_t global = value(fn, pointer(global_holder, false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::GlobalAddr, pointer(global_holder, false), {global}, {symbol}));
            const std::uint32_t field = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false), {field}, {global}));
            fn.blocks[1].instructions.back().field_index = 1;
            fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 8});
            return field;
        },
        2, "extent length mismatch");
    extent_case(
        "global_ptr_offset",
        [](Function& fn, std::uint32_t) {
            const std::uint32_t symbol = integer_constant(fn, usize(), 9);
            const std::uint32_t global = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {global}, {symbol}));
            const std::uint32_t delta = integer_constant(fn, usize(), 1);
            const std::uint32_t offset = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::PtrOffsetUnsafe,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {offset}, {global, delta}));
            fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 4});
            return offset;
        },
        0, "too small for the element");
    extent_case(
        "global_too_small",
        [](Function& fn, std::uint32_t) {
            const std::uint32_t symbol = integer_constant(fn, usize(), 9);
            const std::uint32_t global = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {global}, {symbol}));
            fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 2});
            return global;
        },
        1, "too small for the element");
    extent_case(
        "unknown_global_extent",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t symbol = integer_constant(fn, usize(), 9);
            const std::uint32_t global = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::GlobalAddr, pointer(scalar(Type::Kind::I32), false), {global}, {symbol}));
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::Select, pointer(scalar(Type::Kind::I32), false), {chosen},
                            {valid, global, fn.parameters[0].value}));
            fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 4});
            return chosen;
        },
        4, nullptr);
    {
        Function fn =
            function("element_addr_bad_type", {pointer(scalar(Type::Kind::I32), false)}, unit(), 3);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, boolean(), {valid}, {index, length});
        check.guard = 0;
        check.base_token = 7;
        fn.blocks[0].instructions.push_back(check);
        fn.guards.push_back(Guard{0, GuardKind::Bounds, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        Instruction element = instruction(Opcode::ElementAddr, scalar(Type::Kind::I32),
                                          {value(fn, scalar(Type::Kind::I32))}, {base, index});
        element.proof = 0;
        element.base_token = 7;
        fn.blocks[1].instructions.push_back(element);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Bounds;
        fn.proofs.push_back(BoundsProof{0, 0, 1, 7, index, length, kNoValue, false, 0});
        expectThrowContaining(fn, "element address malformed");
    }
    extent_case(
        "unknown_carrier_extent",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t data = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {data}, {});
            slot.allocation = 11;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t length = integer_constant(fn, usize(), 1);
            const std::uint32_t made = value(fn, fat_reference(scalar(Type::Kind::I32), false));
            Instruction make =
                instruction(Opcode::FatrefMake, fat_reference(scalar(Type::Kind::I32), false),
                            {made}, {data, length});
            make.carrier = 0;
            fn.blocks[1].instructions.push_back(make);
            fn.fat_carriers.push_back(FatCarrier{0,
                                                 data,
                                                 length,
                                                 scalar(Type::Kind::I32),
                                                 false,
                                                 false,
                                                 1,
                                                 {},
                                                 true,
                                                 kNoValue,
                                                 kNoValue});
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::Select, pointer(scalar(Type::Kind::I32), false), {chosen},
                            {valid, data, fn.parameters[0].value}));
            return chosen;
        },
        9, nullptr);
    extent_case(
        "element_addr_no_origin_extent",
        [](Function& fn, std::uint32_t) { return fn.parameters[0].value; }, 99, nullptr);
    extent_case(
        "select_known_offsets",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t delta = integer_constant(fn, usize(), 1);
            const std::uint32_t offset = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::PtrOffsetUnsafe,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {offset}, {base, delta}));
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {chosen}, {valid, base, offset}));
            return chosen;
        },
        1, "origin is ambiguous");
    extent_case(
        "select_known_unknown_offset",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t offset = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::PtrOffsetUnsafe, pointer(scalar(Type::Kind::I32), false),
                            {offset}, {base, fn.parameters[0].value}));
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {chosen}, {valid, base, offset}));
            return chosen;
        },
        1, "offset is not statically known");
    extent_case(
        "global_two_offsets",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t symbol = integer_constant(fn, usize(), 9);
            const TypePtr pair_type =
                aggregate("PinPair", {*scalar(Type::Kind::I32), *scalar(Type::Kind::I32)});
            const std::uint32_t global = value(fn, pointer(pair_type, false));
            fn.blocks[1].instructions.push_back(
                instruction(Opcode::GlobalAddr, pointer(pair_type, false), {global}, {symbol}));
            const std::uint32_t zero = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false), {zero}, {global}));
            fn.blocks[1].instructions.back().field_index = 0;
            const std::uint32_t one = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false), {one}, {global}));
            fn.blocks[1].instructions.back().field_index = 1;
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {chosen}, {valid, zero, one}));
            fn.globals.push_back(GlobalSymbol{fn.blocks[1].instructions[0].operands[0], 8});
            return chosen;
        },
        2, "origin is ambiguous");
    extent_case(
        "stack_oob_offset2",
        [](Function& fn, std::uint32_t) {
            const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t delta = integer_constant(fn, usize(), 2);
            const std::uint32_t offset = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::PtrOffsetUnsafe,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {offset}, {base, delta}));
            return offset;
        },
        1, "not statically bounded");
    extent_case(
        "stack_field_claim1",
        [](Function& fn, std::uint32_t) {
            const TypePtr pair_type =
                aggregate("PinPair", {*scalar(Type::Kind::I32), *scalar(Type::Kind::I32)});
            const std::uint32_t base = value(fn, pointer(pair_type, false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(pair_type, false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t field = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false), {field}, {base}));
            fn.blocks[1].instructions.back().field_index = 1;
            return field;
        },
        1, nullptr);
    extent_case(
        "stack_field_claim2",
        [](Function& fn, std::uint32_t) {
            const TypePtr pair_type =
                aggregate("PinPair", {*scalar(Type::Kind::I32), *scalar(Type::Kind::I32)});
            const std::uint32_t base = value(fn, pointer(pair_type, false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(pair_type, false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t field = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(
                Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false), {field}, {base}));
            fn.blocks[1].instructions.back().field_index = 1;
            return field;
        },
        2, "extent length mismatch");
    {
        Function fn = function("field_addr_bad_operand", {}, unit(), 1);
        const std::uint32_t base = value(fn, scalar(Type::Kind::I32));
        Instruction slot = instruction(Opcode::StackAddr, scalar(Type::Kind::I32), {base}, {});
        slot.allocation = 4;
        fn.blocks[0].instructions.push_back(slot);
        const std::uint32_t field = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction access = instruction(Opcode::FieldAddr, pointer(scalar(Type::Kind::I32), false),
                                         {field}, {base});
        fn.blocks[0].instructions.push_back(access);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "stack.addr malformed");
    }
    {
        Function fn = function("ptr_offset_bad_operand", {}, unit(), 1);
        const std::uint32_t base = value(fn, scalar(Type::Kind::I32));
        Instruction slot = instruction(Opcode::StackAddr, scalar(Type::Kind::I32), {base}, {});
        slot.allocation = 4;
        fn.blocks[0].instructions.push_back(slot);
        const std::uint32_t delta = integer_constant(fn, usize(), 1);
        const std::uint32_t offset = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction access =
            instruction(Opcode::PtrOffsetUnsafe, pointer(scalar(Type::Kind::I32), false), {offset},
                        {base, delta});
        fn.blocks[0].instructions.push_back(access);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "stack.addr malformed");
    }
    extent_case(
        "mixed_select_known_offset",
        [](Function& fn, std::uint32_t valid) {
            const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
            Instruction slot =
                instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
            slot.allocation = 4;
            fn.blocks[1].instructions.push_back(slot);
            const std::uint32_t inner = static_cast<std::uint32_t>(fn.values.size());
            fn.values.push_back(pointer(scalar(Type::Kind::I32), false));
            Parameter parameter;
            parameter.value = inner;
            parameter.source_index = 0;
            fn.parameters.push_back(parameter);
            std::vector<Type> signature_parameters;
            signature_parameters.reserve(fn.parameters.size());
            for (const Parameter& entry : fn.parameters) {
                signature_parameters.push_back(*fn.values[entry.value]);
            }
            fn.signature = function_type(std::move(signature_parameters), *fn.result);
            const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
            fn.blocks[1].instructions.push_back(instruction(Opcode::Select,
                                                            pointer(scalar(Type::Kind::I32), false),
                                                            {chosen}, {valid, base, inner}));
            return chosen;
        },
        1, nullptr);
    {
        Function fn = function("null_type_stack_addr", {}, unit(), 1);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot = instruction(Opcode::StackAddr, nullptr, {base}, {});
        slot.allocation = 4;
        fn.blocks[0].instructions.push_back(slot);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "instruction type is missing");
    }
    {
        Function fn = function("null_type_element_addr", {}, unit(), 3);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot =
            instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), false), {base}, {});
        slot.allocation = 4;
        fn.blocks[1].instructions.push_back(slot);
        const std::uint32_t index = integer_constant(fn, usize(), 0);
        const std::uint32_t length = integer_constant(fn, usize(), 1);
        const std::uint32_t valid = value(fn, boolean());
        Instruction check = instruction(Opcode::BoundsCheck, unit(), {valid}, {index, length});
        check.carrier = kNoValue;
        fn.blocks[0].instructions.push_back(check);
        Guard guard;
        guard.id = 0;
        guard.kind = GuardKind::Bounds;
        guard.valid_value = valid;
        guard.consuming_block = 0;
        guard.success_block = 1;
        fn.guards.push_back(guard);
        branch(fn, 0, valid, 1, 2);
        const std::uint32_t element = value(fn, nullptr);
        Instruction access = instruction(Opcode::ElementAddr, nullptr, {element}, {base, index});
        access.proof = 0;
        access.base_token = 7;
        fn.blocks[1].instructions.push_back(access);
        ret(fn, 1, kNoValue);
        BoundsProof proof;
        proof.id = 0;
        proof.guard = 0;
        proof.block = 1;
        proof.base_token = 7;
        proof.index = index;
        proof.length = length;
        fn.proofs.push_back(proof);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        expectThrowContaining(fn, "instruction type is missing");
    }
    {
        Function fn = function("null_value_type",
                               {boolean(), pointer(scalar(Type::Kind::I32), false)}, unit(), 1);
        const std::uint32_t valid = fn.parameters[0].value;
        const std::uint32_t base = fn.parameters[1].value;
        const std::uint32_t bad = value(fn, nullptr);
        fn.blocks[0].instructions.push_back(
            instruction(Opcode::Nullconst, pointer(scalar(Type::Kind::I32), false), {bad}, {}));
        const std::uint32_t chosen = value(fn, pointer(scalar(Type::Kind::I32), false));
        fn.blocks[0].instructions.push_back(instruction(
            Opcode::Select, pointer(scalar(Type::Kind::I32), false), {chosen}, {valid, base, bad}));
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "value has no type");
    }
    {
        Function fn = function("provenance_missing_instruction_type", {}, unit(), 1);
        const std::uint32_t base = value(fn, pointer(scalar(Type::Kind::I32), false));
        Instruction slot = instruction(Opcode::StackAddr, nullptr, {base}, {});
        slot.allocation = 4;
        fn.blocks[0].instructions.push_back(slot);
        ret(fn, 0, kNoValue);
        const CfgAnalysis cfg = analyzeCfg(fn);
        bool threw = false;
        try {
            verifyProvenance(fn, cfg);
        } catch (const std::runtime_error& error) {
            threw =
                std::string(error.what()).find("instruction type is missing") != std::string::npos;
        }
        assert(threw);
    }
    {
        Function fn = function("undefined_sret", {}, unit(), 1);
        Instruction call = instruction(Opcode::CallDirect, unit(), {}, {});
        call.callee = "callee";
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        call.sret = value(fn, nullptr);
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "undefined value");
    }
    {
        Function fn = function("undefined_noreturn_callee", {}, unit(), 1);
        fn.blocks[0].terminator.kind = TerminatorKind::CallNoreturnIndirect;
        fn.blocks[0].terminator.callee = value(fn, nullptr);
        expectThrowContaining(fn, "undefined value");
    }
    {
        // A hidden sret value defined after the call is a same-block use before definition.
        Function fn = function("sret_use_before_definition", {}, unit(), 1);
        const TypePtr aggregate_type = aggregate("PinAgg", {*scalar(Type::Kind::I32)});
        Instruction call = instruction(Opcode::CallDirect, unit(), {}, {});
        call.callee = "callee";
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        call.sret = value(fn, nullptr);
        fn.blocks[0].instructions.push_back(call);
        Instruction address =
            instruction(Opcode::StackAddr, pointer(aggregate_type, true), {call.sret}, {});
        address.allocation = 1;
        fn.blocks[0].instructions.push_back(address);
        fn.values[call.sret] = pointer(aggregate_type, true);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "use before definition in block");
    }
    {
        // The same value defined before the call is a legal sret argument.
        Function fn = function("sret_used_after_definition", {}, unit(), 1);
        const TypePtr aggregate_type = aggregate("PinAgg", {*scalar(Type::Kind::I32)});
        const std::uint32_t slot = value(fn, pointer(aggregate_type, true));
        Instruction address =
            instruction(Opcode::StackAddr, pointer(aggregate_type, true), {slot}, {});
        address.allocation = 1;
        fn.blocks[0].instructions.push_back(address);
        Instruction call = instruction(Opcode::CallDirect, aggregate_type, {}, {});
        call.callee = "callee";
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        call.sret = slot;
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, kNoValue);
        verify(fn);
    }
    {
        Function fn = function("environment_use_before_definition", {}, unit(), 1);
        Instruction call = instruction(Opcode::CallDirect, unit(), {}, {});
        call.callee = "callee";
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        call.environment = value(fn, nullptr);
        fn.blocks[0].instructions.push_back(call);
        Instruction address = instruction(Opcode::StackAddr, pointer(scalar(Type::Kind::I32), true),
                                          {call.environment}, {});
        address.allocation = 2;
        fn.blocks[0].instructions.push_back(address);
        fn.values[call.environment] = pointer(scalar(Type::Kind::I32), true);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "use before definition in block");
    }
    {
        Function fn = function("noreturn_callee_type", {}, unit(), 1);
        fn.blocks[0].terminator.kind = TerminatorKind::CallNoreturnIndirect;
        fn.blocks[0].terminator.callee = integer_constant(fn, scalar(Type::Kind::I32), 0);
        expectThrowContaining(fn, "noreturn indirect target is not a function");
    }
    {
        Function fn = function("sret_not_a_pointer", {}, unit(), 1);
        const TypePtr aggregate_type = aggregate("PinAgg", {*scalar(Type::Kind::I32)});
        Instruction call = instruction(Opcode::CallDirect, aggregate_type, {}, {});
        call.callee = "callee";
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        call.sret = integer_constant(fn, scalar(Type::Kind::I32), 0);
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "sret type mismatch");
    }
    // R10-F2: every instruction's declared type matches its first result.
    {
        Function fn = function("checked_inst_type_lie",
                               {scalar(Type::Kind::I32), scalar(Type::Kind::I32)}, unit(), 3);
        const std::uint32_t valid = value(fn, boolean());
        const std::uint32_t sum = value(fn, scalar(Type::Kind::I32));
        Instruction add =
            instruction(Opcode::IaddChecked, pointer(scalar(Type::Kind::U8), false), {sum, valid},
                        {fn.parameters[0].value, fn.parameters[1].value});
        add.guard = 0;
        add.effects = Effect::MayTrap;
        add.may_trap = true;
        fn.blocks[0].instructions.push_back(add);
        fn.guards.push_back(Guard{0, GuardKind::Overflow, valid, 0, 1});
        branch(fn, 0, valid, 1, 2);
        ret(fn, 1, kNoValue);
        fn.blocks[2].terminator.kind = TerminatorKind::Trap;
        fn.blocks[2].terminator.trap_kind = GuardKind::Overflow;
        expectThrowContaining(fn, "result type mismatch");
    }

    // F2: typed shape pins that previously had no negative fixture.
    {
        Function fn = function("fnaddr_result", {}, i32());
        const std::uint32_t result = value(fn, i32());
        fn.blocks[0].instructions.push_back(instruction(Opcode::FnAddr, i32(), {result}, {}));
        ret(fn, 0, result);
        expectThrowContaining(fn, "fn.addr");
    }
    {
        const TypePtr signature = function_type({*i32()}, *i32());
        Function fn = function("indirect_arity", {pointer(signature, false), i32(), i32()}, i32());
        const std::uint32_t callee = fn.parameters[0].value;
        const std::uint32_t first = fn.parameters[1].value;
        const std::uint32_t second = fn.parameters[2].value;
        const std::uint32_t result = value(fn, i32());
        Instruction call =
            instruction(Opcode::CallIndirect, i32(), {result}, {callee, first, second});
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, result);
        expectThrowContaining(fn, "arity mismatch");
    }
    {
        const TypePtr signature = function_type({*i32(), *i32()}, *i32());
        Function fn =
            function("indirect_argument", {pointer(signature, false), i32(), boolean()}, i32());
        const std::uint32_t callee = fn.parameters[0].value;
        const std::uint32_t first = fn.parameters[1].value;
        const std::uint32_t second = fn.parameters[2].value;
        const std::uint32_t result = value(fn, i32());
        Instruction call =
            instruction(Opcode::CallIndirect, i32(), {result}, {callee, first, second});
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, result);
        expectThrowContaining(fn, "argument type mismatch");
    }
    {
        const TypePtr signature = function_type({*i32()}, *i32());
        Function fn = function("indirect_result", {pointer(signature, false), i32()}, boolean());
        const std::uint32_t callee = fn.parameters[0].value;
        const std::uint32_t argument = fn.parameters[1].value;
        const std::uint32_t result = value(fn, boolean());
        Instruction call =
            instruction(Opcode::CallIndirect, boolean(), {result}, {callee, argument});
        call.effects =
            Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
        call.may_trap = true;
        fn.blocks[0].instructions.push_back(call);
        ret(fn, 0, result);
        expectThrowContaining(fn, "result type mismatch");
    }

    {
        Function fn = function("char_predicate", {scalar(Type::Kind::Char)}, boolean());
        const std::uint32_t value0 = fn.parameters[0].value;
        const std::uint32_t result = value(fn, boolean());
        Instruction compare = instruction(Opcode::CharIcmp, boolean(), {result}, {value0, value0});
        compare.predicate = Predicate::Slt;
        fn.blocks[0].instructions.push_back(compare);
        ret(fn, 0, result);
        expectThrowContaining(fn, "char.icmp");
    }

    // 5.3: a path that never writes the moved key joins to unknown, not to the
    // written branch's Definite cell.
    {
        Function fn = function("enum_merge_not_written", {boolean()}, unit(), 6);
        const std::uint32_t first = fn.parameters[0].value;
        const std::uint32_t source = stack_pointer(fn, choice, 1);
        const std::uint32_t destination = stack_pointer(fn, choice, 2);
        branch(fn, 0, first, 1, 2);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 1, source, 0, zero, seven);
        Instruction move = instruction(Opcode::AggregateMove, unit(), {}, {destination, source});
        move.effects = Effect::ReadMemory | Effect::WriteMemory;
        fn.blocks[1].instructions.push_back(move);
        jump(fn, 1, 3);
        jump(fn, 2, 3);
        const std::uint32_t guard = tag_and_compare(fn, 3, source, 0);
        branch(fn, 3, guard, 4, 5);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction refined =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {destination});
        refined.variant = 0;
        refined.proof = 0;
        refined.base_token = destination;
        fn.blocks[4].instructions.push_back(refined);
        ret(fn, 4, kNoValue);
        ret(fn, 5, kNoValue);
        fn.proofs.push_back(
            BoundsProof{0, guard, 3, destination, kNoValue, kNoValue, kNoValue, true, 0});
        expectThrowContaining(fn, "does not match the payload location");
    }
    {
        const TypePtr twin = enum_type("PinTwin", {*i32(), *unit()});
        Function fn = function("enum_guard_type", {boolean()}, unit(), 6);
        const std::uint32_t first = fn.parameters[0].value;
        const std::uint32_t guarded = stack_pointer(fn, choice, 1);
        const std::uint32_t slot = stack_pointer(fn, twin, 2);
        branch(fn, 0, first, 1, 2);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 1, guarded, 0, zero, seven);
        make_enum(fn, 2, slot, 0, zero, seven);
        jump(fn, 1, 3);
        jump(fn, 2, 3);
        const std::uint32_t guard = tag_and_compare(fn, 3, guarded, 0);
        branch(fn, 3, guard, 4, 5);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction refined =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {slot});
        refined.variant = 0;
        refined.proof = 0;
        refined.base_token = slot;
        fn.blocks[4].instructions.push_back(refined);
        ret(fn, 4, kNoValue);
        ret(fn, 5, kNoValue);
        fn.proofs.push_back(BoundsProof{0, guard, 3, slot, kNoValue, kNoValue, kNoValue, true, 0});
        expectThrowContaining(fn, "does not match the payload location");
    }
    {
        const TypePtr only_unit = enum_type("PinUnit", {*unit()});
        Function fn = function("unit_only_enum", {boolean()}, unit(), 3);
        const std::uint32_t slot = stack_pointer(fn, only_unit, 1);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        make_enum(fn, 0, slot, 0, zero, kNoValue);
        const std::uint32_t guard = tag_and_compare(fn, 0, slot, 0);
        branch(fn, 0, guard, 1, 2);
        Instruction refined = instruction(Opcode::EnumPayload, unit(), {}, {slot});
        refined.variant = 0;
        refined.proof = 0;
        refined.base_token = slot;
        fn.blocks[1].instructions.push_back(refined);
        ret(fn, 1, kNoValue);
        ret(fn, 2, kNoValue);
        fn.proofs.push_back(BoundsProof{0, guard, 0, slot, kNoValue, kNoValue, kNoValue, true, 0});
        verify(fn);
    }

    // 5.2/M8D-11: a zero-count memcpy writes nothing and stays accepted.
    {
        Function fn = function("memcpy_zero", {}, unit(), 3);
        const std::uint32_t slot = stack_pointer(fn, choice, 1);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 0, slot, 0, zero, seven);
        const std::uint32_t guard = tag_and_compare(fn, 0, slot, 0);
        branch(fn, 0, guard, 1, 2);
        const std::uint32_t count = integer_constant(fn, usize(), 0);
        Instruction copy = instruction(Opcode::Memcpy, unit(), {}, {slot, slot, count});
        copy.effects = Effect::ReadMemory | Effect::WriteMemory;
        fn.blocks[1].instructions.push_back(copy);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction proof =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {slot});
        proof.variant = 0;
        proof.proof = 0;
        proof.base_token = slot;
        fn.blocks[1].instructions.push_back(proof);
        ret(fn, 1, kNoValue);
        ret(fn, 2, kNoValue);
        fn.proofs.push_back(BoundsProof{0, guard, 0, slot, kNoValue, kNoValue, kNoValue, true, 0});
        verify(fn);
    }

    // R6-1: safe pointer operations keep the pointee type; mutable -> const only.
    {
        Function fn = function("qualify_pointee_mismatch", {}, unit());
        const std::uint32_t slot = stack_pointer(fn, scalar(Type::Kind::U64), 1);
        const std::uint32_t wider = value(
            fn, pointer(aggregate("PinPair", {*scalar(Type::Kind::U64), *scalar(Type::Kind::U64)}),
                        true));
        Instruction qualify = instruction(
            Opcode::PtrQualify,
            pointer(aggregate("PinPair", {*scalar(Type::Kind::U64), *scalar(Type::Kind::U64)}),
                    true),
            {wider}, {slot});
        fn.blocks[0].instructions.push_back(qualify);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "pointer qualification");
    }
    {
        Function fn = function("ref_to_raw_const_mismatch", {}, unit());
        const std::uint32_t slot = stack_pointer(fn, scalar(Type::Kind::U64), 1);
        const std::uint32_t constant = value(fn, pointer(scalar(Type::Kind::U64), false));
        Instruction weaken = instruction(
            Opcode::PtrQualify, pointer(scalar(Type::Kind::U64), false), {constant}, {slot});
        fn.blocks[0].instructions.push_back(weaken);
        const std::uint32_t raw = value(fn, pointer(scalar(Type::Kind::U64), true));
        Instruction raw_view = instruction(Opcode::RefToRaw, pointer(scalar(Type::Kind::U64), true),
                                           {raw}, {constant});
        fn.blocks[0].instructions.push_back(raw_view);
        ret(fn, 0, kNoValue);
        expectThrowContaining(fn, "ref.to.raw");
    }

    // R6-2: a tag guard must not relabel bytes written as another enum type.
    {
        const TypePtr first = enum_type("PinE1", {*i32(), *unit()});
        const TypePtr second = enum_type("PinE2", {*i32(), *unit()});
        Function fn = function("enum_guard_type_launder", {boolean()}, unit(), 3);
        const std::uint32_t value_id = fn.parameters[0].value;
        const std::uint32_t slot = stack_pointer(fn, first, 1);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 0, slot, 0, zero, seven);
        // A second view of the same allocation (same provenance root) with the
        // other enum type: the bytes were written as `first`.
        const std::uint32_t second_slot = stack_pointer(fn, second, 1);
        const std::uint32_t guard = tag_and_compare(fn, 0, second_slot, 0);
        branch(fn, 0, guard, 1, 2);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction read =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {second_slot});
        read.variant = 0;
        read.proof = 0;
        read.base_token = second_slot;
        fn.blocks[1].instructions.push_back(read);
        ret(fn, 1, kNoValue);
        ret(fn, 2, kNoValue);
        fn.proofs.push_back(
            BoundsProof{0, guard, 0, second_slot, kNoValue, kNoValue, kNoValue, true, 0});
        (void)value_id;
        expectThrowContaining(fn, "lacks a definite matching variant");
    }
    {
        const TypePtr first = enum_type("PinF1", {*i32(), *unit()});
        const TypePtr second = enum_type("PinF2", {*i32(), *unit()});
        Function fn = function("enum_payload_type_mismatch", {boolean()}, unit(), 3);
        const std::uint32_t slot = stack_pointer(fn, first, 1);
        const std::uint32_t zero = integer_constant(fn, u32(), 0);
        const std::uint32_t seven = integer_constant(fn, i32(), 7);
        make_enum(fn, 0, slot, 0, zero, seven);
        const std::uint32_t other = stack_pointer(fn, second, 1);
        const std::uint32_t guard = tag_and_compare(fn, 0, slot, 0);
        branch(fn, 0, guard, 1, 2);
        const std::uint32_t payload = value(fn, pointer(i32(), true));
        Instruction read =
            instruction(Opcode::EnumPayload, pointer(i32(), true), {payload}, {other});
        read.variant = 0;
        read.proof = 0;
        read.base_token = other;
        fn.blocks[1].instructions.push_back(read);
        ret(fn, 1, kNoValue);
        ret(fn, 2, kNoValue);
        fn.proofs.push_back(BoundsProof{0, guard, 0, other, kNoValue, kNoValue, kNoValue, true, 0});
        expectThrowContaining(fn, "does not match the payload location");
    }

    // R6-4: the loaded fat reference must match the carrier element/mutability.
    {
        Function fn =
            function("descriptor_load_slot_type", {pointer(i32(), false), usize()}, unit());
        const std::uint32_t data = fn.parameters[0].value;
        const std::uint32_t length = fn.parameters[1].value;
        const std::uint32_t slot = stack_pointer(fn, fat, 1);
        Instruction store = instruction(Opcode::FatrefStore, fat, {}, {slot, data, length});
        store.carrier = 0;
        store.effects = Effect::WriteMemory;
        fn.blocks[0].instructions.push_back(store);
        const auto wide = fat_reference(scalar(Type::Kind::U64), false);
        const std::uint32_t loaded = value(fn, wide);
        Instruction wrong = instruction(Opcode::FatrefLoad, wide, {loaded}, {slot});
        wrong.carrier = 0;
        wrong.effects = Effect::ReadMemory;
        fn.blocks[0].instructions.push_back(wrong);
        ret(fn, 0, kNoValue);
        fn.fat_carriers.push_back(
            FatCarrier{0, data, length, i32(), false, false, 1, {}, true, kNoValue, kNoValue});
        expectThrowContaining(fn, "fatref.load malformed");
    }
}

int main() {
    testProgramAndIntegerFamilies();
    testCheckedGuardAndTrap();
    testDivisionAndShiftGuards();
    testFloatingAndCasts();
    testAggregateMemoryAndAddresses();
    testBoundsProofDominance();
    testFatReferenceBundleAndPairPhi();
    testCallsAndDebug();
    testCfgDominatorsLivenessAndPhis();
    testLoopAndIrreducibleCfg();
    testPhiDestructionCycles();
    testInjectedInvalidStates();
    testFatReferenceInstructions();
    testDescriptorProvenance();
    testEnumDataflowMatrix();
    testVerifierPinMatrix();
    testSwitchAndNoreturn();
    testCriticalEdgeSplitting();
    testLiveness();
    testRemainingOpcodeFamilies();
    testSourcePipelineAdapter();
    testEnumProvenanceAndAggregateAliasing();
    return 0;
}
