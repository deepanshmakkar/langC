#include "langc/backend/machine_ir.h"
#include "langc/backend/x86_64.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace langc;
using namespace langc::machine;

namespace {

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

void expectError(const Function& fn, const std::string& fragment) {
    try {
        verify(fn);
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()).find(fragment) != std::string::npos)
            return;
        fail(std::string("unexpected verifier diagnostic: ") + error.what());
    }
    fail("expected error: " + fragment + "\n" + text(Program{{fn}}));
}

std::uint32_t virtualRegister(Function& fn, RegClass reg_class = RegClass::Gpr,
                              Width width = Width::B32) {
    const auto id = static_cast<std::uint32_t>(fn.vregs.size());
    fn.vregs.push_back(VReg{id, reg_class, width, 0});
    return id;
}

Function emptyFunction() {
    Function fn;
    fn.name = "machine_test";
    fn.entry = 0;
    fn.blocks.resize(1);
    fn.blocks[0].id = 0;
    return fn;
}

Operand validOperand(const Descriptor& desc, unsigned position, Function& fn) {
    const unsigned form = static_cast<unsigned>((desc.forms >> (position * 6U)) & 63U);
    const auto add = [&](unsigned mask) { return (form & mask) != 0; };
    if (add(OperandForm::Reg)) {
        const auto id = 0U;
        return Operand{Operand::Kind::VReg, id, 0, 0, 0, 0, fn.vregs.at(id).width};
    }
    if (add(OperandForm::Mem))
        return Operand{Operand::Kind::Memory, 0, 0, 0, 0, 0, Width::B64};
    if (add(OperandForm::Imm))
        return Operand{Operand::Kind::Immediate, 0, 7};
    if (add(OperandForm::Sym))
        return Operand{Operand::Kind::Symbol};
    if (add(OperandForm::Frame))
        return Operand{Operand::Kind::FrameAddress, 0, 0, 0, 0};
    return Operand{Operand::Kind::BlockRef, 0};
}

Function validInstruction(const Descriptor& desc) {
    Function fn = emptyFunction();
    fn.frame.push_back(FrameObject{0, 8, 8});
    const bool floating = desc.opcode >= Opcode::Fmov && desc.opcode <= Opcode::Fselect;
    virtualRegister(fn, floating ? RegClass::Xmm : RegClass::Gpr,
                    desc.opcode == Opcode::Mul || desc.opcode == Opcode::Trunc ? Width::B64
                                                                               : Width::B32);
    fn.blocks[0].instructions.push_back(
        Instruction{Opcode::Copy, {0}, {Operand{Operand::Kind::Immediate, 0, 0}}});
    // Every definition gets its own width-compatible virtual register.
    for (std::uint32_t i = 0; i < desc.defs; ++i) {
        const bool integer_conversion = desc.opcode == Opcode::Cvttss2si ||
                                       desc.opcode == Opcode::Cvttsd2si;
        Width width = Width::B32;
        if (desc.opcode == Opcode::Mul || desc.opcode == Opcode::FrameAddr ||
            desc.opcode == Opcode::Lea || desc.opcode == Opcode::FatCopy ||
            desc.opcode == Opcode::Cvtss2sd)
            width = Width::B64;
        if (desc.opcode == Opcode::Setcc || desc.opcode == Opcode::Cqo)
            width = Width::B8;
        virtualRegister(fn, floating && !integer_conversion ? RegClass::Xmm : RegClass::Gpr,
                        width);
    }
    fn.bundles.push_back(FatBundle{0, virtualRegister(fn, RegClass::Gpr, Width::B64),
                                   virtualRegister(fn, RegClass::Gpr, Width::B64)});
    Instruction inst;
    inst.opcode = desc.opcode;
    if (desc.opcode == Opcode::Cmp || desc.opcode == Opcode::Test || desc.opcode == Opcode::Cqo ||
        desc.opcode == Opcode::Store || desc.opcode == Opcode::Fcmp ||
        desc.opcode == Opcode::Cvtsi2ss || desc.opcode == Opcode::Cvtsi2sd ||
        desc.opcode == Opcode::Cvttss2si || desc.opcode == Opcode::Cvttsd2si ||
        desc.opcode == Opcode::Cvtss2sd || desc.opcode == Opcode::Cvtsd2ss) {
        inst.width = Width::B32;
    }
    for (std::uint32_t i = 0; i < desc.defs; ++i)
        inst.defs.push_back(i + 1);
    for (std::uint32_t i = 0; i < desc.uses; ++i) {
        inst.operands.push_back(validOperand(desc, i, fn));
    }
    if (desc.opcode == Opcode::Cvtsi2ss || desc.opcode == Opcode::Cvtsi2sd) {
        const auto source = virtualRegister(fn, RegClass::Gpr, Width::B32);
        fn.blocks[0].instructions.push_back(Instruction{
            Opcode::Copy, {source}, {Operand{Operand::Kind::Immediate, 0, 0}}});
        inst.operands[0] = Operand{Operand::Kind::VReg, source, 0, 0, 0, 0, Width::B32};
    }
    if (desc.opcode == Opcode::Cvtss2sd)
        inst.width = Width::B64;
    if (desc.opcode == Opcode::Cvtsd2ss) {
        const auto source = virtualRegister(fn, RegClass::Xmm, Width::B64);
        fn.blocks[0].instructions.push_back(Instruction{
            Opcode::Copy, {source}, {Operand{Operand::Kind::Immediate, 0, 0}}});
        inst.operands[0] = Operand{Operand::Kind::VReg, source, 0, 0, 0, 0, Width::B64};
    }
    if (desc.opcode == Opcode::Fselect) {
        const auto condition = virtualRegister(fn, RegClass::Gpr, Width::B8);
        fn.blocks[0].instructions.push_back(Instruction{
            Opcode::Copy, {condition}, {Operand{Operand::Kind::Immediate, 0, 0}}});
        inst.operands[0] = Operand{Operand::Kind::VReg, condition, 0, 0, 0, 0, Width::B8};
    }
    if (desc.opcode == Opcode::Load) {
        inst.operands[0] = Operand{Operand::Kind::Memory, 0, 0, 0, 0, 0, Width::B32};
    }
    if (desc.opcode == Opcode::Store)
        inst.operands[1].width = Width::B32;
    if (desc.opcode == Opcode::FatLoad) {
        inst.defs = {fn.bundles.at(0).data, fn.bundles.at(0).length};
        inst.operands[0] = Operand{Operand::Kind::Memory, 0, 0, 0, 0, 0, Width::B64};
        inst.bundle = 0;
    }
    if (desc.opcode == Opcode::FatStore || desc.opcode == Opcode::FatMake ||
        desc.opcode == Opcode::FatCopy) {
        if (desc.opcode == Opcode::FatMake) {
            inst.defs = {fn.bundles.at(0).data, fn.bundles.at(0).length};
            const auto source_data = virtualRegister(fn, RegClass::Gpr, Width::B64);
            const auto source_length = virtualRegister(fn, RegClass::Gpr, Width::B64);
            fn.blocks[0].instructions.push_back(Instruction{
                Opcode::Copy, {source_data}, {Operand{Operand::Kind::Immediate, 0, 0}}});
            fn.blocks[0].instructions.push_back(Instruction{
                Opcode::Copy, {source_length}, {Operand{Operand::Kind::Immediate, 0, 0}}});
            inst.operands[0] = Operand{Operand::Kind::VReg, source_data, 0, 0, 0, 0, Width::B64};
            inst.operands[1] = Operand{Operand::Kind::VReg, source_length, 0, 0, 0, 0, Width::B64};
        } else {
            inst.operands[0] =
                Operand{Operand::Kind::VReg, fn.bundles.at(0).data, 0, 0, 0, 0, Width::B64};
            inst.operands[1] =
                Operand{Operand::Kind::VReg, fn.bundles.at(0).length, 0, 0, 0, 0, Width::B64};
        }
        inst.bundle = 0;
    }
    if (desc.opcode == Opcode::FatStore || desc.opcode == Opcode::FatCopy) {
        for (const auto component : {fn.bundles.at(0).data, fn.bundles.at(0).length}) {
            fn.blocks[0].instructions.push_back(
                Instruction{Opcode::Copy, {component}, {Operand{Operand::Kind::Immediate, 0, 0}}});
        }
    }
    if (desc.opcode == Opcode::Call) {
        inst.call = CallDesc{};
        inst.call->symbol = "external";
    }
    fn.blocks[0].instructions.push_back(std::move(inst));
    fn.blocks[0].terminator = Terminator{Terminator::Kind::Return, 0, 0, 0,
                                         Operand{Operand::Kind::VReg, 0, 0, 0, 0, 0, Width::B32}};
    return fn;
}

std::size_t instructionIndex(const Function& fn, Opcode opcode) {
    for (std::size_t index = fn.blocks.at(0).instructions.size(); index-- > 0;) {
        if (fn.blocks.at(0).instructions.at(index).opcode == opcode)
            return index;
    }
    fail("instruction not found");
}

void descriptorTests() {
    std::set<unsigned> ids;
    std::size_t descriptors = 0;
    std::size_t invalidForms = 0;
    std::size_t validForms = 0;
    for (std::uint32_t raw = 0; raw <= static_cast<std::uint32_t>(Opcode::Trap); ++raw) {
        const auto opcode = static_cast<Opcode>(raw);
        const auto& desc = descriptor(opcode);
        if (desc.opcode != opcode || desc.test_id < 100 || !ids.insert(desc.test_id).second) {
            fail("descriptor table has a duplicate or invalid test ID");
        }
        if (opcode == Opcode::Shl || opcode == Opcode::Sar || opcode == Opcode::Shr) {
            if (desc.tied != 1 || !desc.early_clobber)
                fail("shift descriptor lacks tied/early-clobber metadata");
        }
        if (opcode == Opcode::Mul && (desc.fixed_uses != 6 || desc.fixed_defs != 6))
            fail("multiply descriptor lacks RAX/RDX fixed constraints");
        if (opcode == Opcode::Idiv || opcode == Opcode::Div) {
            if (desc.fixed_uses != 6 || desc.fixed_defs != 6)
                fail("divide descriptor lacks RAX/RDX fixed constraints");
        }
        ++descriptors;
        if (opcode >= Opcode::Jmp)
            continue; // Control descriptors are exercised by the CFG tests.
        Function fn = validInstruction(desc);
        try {
            verify(fn);
            ++validForms;
        } catch (const std::runtime_error& error) {
            fail(std::string("descriptor rejected its valid form: ") + desc.name + ": " +
                 error.what() + "\n" + text(Program{{fn}}));
        }
        const auto index = instructionIndex(fn, opcode);
        const auto& inst = fn.blocks[0].instructions.at(index);
        for (std::uint32_t position = 0; position < desc.uses; ++position) {
            const auto original = inst.operands[position];
            for (unsigned kind = 0; kind < 6; ++kind) {
                const unsigned kind_form = 1U << kind;
                if ((desc.forms & (kind_form << (position * 6U))) == 0) {
                    fn.blocks[0].instructions[index].operands[position].kind =
                        static_cast<Operand::Kind>(kind);
                    try {
                        verify(fn);
                    } catch (const std::runtime_error&) {
                        ++invalidForms;
                        continue;
                    }
                    fail("descriptor accepted an invalid operand form: " + std::string(desc.name));
                }
                auto operand = original;
                operand.kind = static_cast<Operand::Kind>(kind);
                if (kind == static_cast<unsigned>(Operand::Kind::VReg) &&
                    opcode != Opcode::FatMake && opcode != Opcode::FatStore &&
                    opcode != Opcode::FatCopy && opcode != Opcode::Cvtsi2ss &&
                    opcode != Opcode::Cvtsi2sd && opcode != Opcode::Cvttss2si &&
                    opcode != Opcode::Cvttsd2si && opcode != Opcode::Cvtss2sd &&
                    opcode != Opcode::Cvtsd2ss && opcode != Opcode::Fselect) {
                    operand.reg = 0;
                    operand.width = fn.vregs.at(operand.reg).width;
                } else if (kind == static_cast<unsigned>(Operand::Kind::Memory)) {
                    operand.base = 0;
                    operand.width =
                        opcode == Opcode::FatLoad || opcode == Opcode::FatStore ? Width::B64
                        : inst.width != Width::None                             ? inst.width
                                                    : fn.vregs.at(inst.defs.at(0)).width;
                } else if (kind == static_cast<unsigned>(Operand::Kind::FrameAddress)) {
                    operand.frame = 0;
                } else if (kind == static_cast<unsigned>(Operand::Kind::BlockRef)) {
                    operand.reg = 0;
                }
                fn.blocks[0].instructions[index].operands[position] = operand;
                try {
                    verify(fn);
                    ++validForms;
                } catch (const std::runtime_error& error) {
                    fail(std::string("descriptor rejected its valid form: ") + desc.name +
                         " operand " + std::to_string(position) + ": " + error.what());
                }
            }
            fn.blocks[0].instructions[index].operands[position] = original;
        }
    }
    const std::string inventory = descriptorText();
    if (inventory.find("early_clobber") == std::string::npos ||
        inventory.find("legalizer") == std::string::npos ||
        inventory.find("resources") == std::string::npos ||
        inventory.find("test_id") == std::string::npos)
        fail("incomplete descriptor inventory");
    if (descriptors != static_cast<std::size_t>(Opcode::Trap) + 1 || invalidForms == 0 ||
        validForms < descriptors) {
        fail("incomplete descriptor coverage");
    }
    std::cout << "descriptor tests passed (" << descriptors << " opcodes, " << validForms
              << " legal forms, " << invalidForms << " illegal forms)\n";
}

void verifierTests() {
    {
        Function fn = validInstruction(descriptor(Opcode::Add));
        fn.blocks[0].instructions[instructionIndex(fn, Opcode::Add)].operands[1].kind =
            Operand::Kind::Symbol;
        expectError(fn, "illegal operand form");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Add));
        fn.blocks[0].instructions.push_back(Instruction{
            Opcode::Movzx, {0}, {Operand{Operand::Kind::VReg, 1, 0, 0, 0, 0, Width::B32}}});
        expectError(fn, "multiple definitions");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Cmp));
        fn.blocks[0].instructions[instructionIndex(fn, Opcode::Cmp)].width = Width::None;
        expectError(fn, "arithmetic has no width");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Load));
        fn.blocks[0].instructions[instructionIndex(fn, Opcode::Load)].operands[0] =
            Operand{Operand::Kind::Memory, 0, 0, 0, 0, 0, Width::B64};
        expectError(fn, "memory width disagrees");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Jmp));
        expectError(fn, "control opcode must be a block terminator");
    }
    {
        Function fn = emptyFunction();
        fn.blocks.resize(2);
        fn.blocks[1].id = 1;
        fn.blocks[0].terminator = Terminator{Terminator::Kind::Jump, 1};
        fn.blocks[1].terminator = Terminator{Terminator::Kind::Return};
        fn.blocks[0].successors = {1};
        fn.blocks[1].predecessors = {0};
        verify(fn);
        fn.blocks[0].successors = {};
        expectError(fn, "successors disagree");
    }
    {
        Function fn = emptyFunction();
        fn.blocks.resize(3);
        for (unsigned id = 0; id < 3; ++id)
            fn.blocks[id].id = id;
        fn.blocks[0].terminator = Terminator{Terminator::Kind::Jump, 1};
        fn.blocks[1].terminator = Terminator{Terminator::Kind::Jump, 2};
        fn.blocks[0].successors = {1};
        fn.blocks[1].successors = {2};
        fn.blocks[1].predecessors = {0};
        fn.blocks[2].predecessors = {1};
        virtualRegister(fn, RegClass::Gpr, Width::B32);
        virtualRegister(fn, RegClass::Gpr, Width::B32);
        virtualRegister(fn, RegClass::Gpr, Width::B32);
        fn.blocks[1].instructions.push_back(Instruction{
            Opcode::Movzx, {2}, {Operand{Operand::Kind::VReg, 1, 0, 0, 0, 0, Width::B32}}});
        fn.blocks[2].instructions.push_back(
            Instruction{Opcode::Copy, {1}, {Operand{Operand::Kind::Immediate, 0, 0}}});
        expectError(fn, "not dominated by its definition");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::FatCopy));
        const auto index = instructionIndex(fn, Opcode::FatCopy);
        fn.blocks[0].instructions[index].operands[1] =
            Operand{Operand::Kind::VReg, 1, 0, 0, 0, 0, Width::B32};
        expectError(fn, "combines different bundles");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Add));
        fn.blocks[0].terminator.value = Operand{Operand::Kind::Memory, 0, 0, 0, 0, 0, Width::B32};
        expectError(fn, "return has an unsupported operand");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Store));
        fn.blocks[0].instructions[instructionIndex(fn, Opcode::Store)].operands[1].width =
            Width::B64;
        expectError(fn, "memory width disagrees");
    }
    {
        Function fn = emptyFunction();
        virtualRegister(fn);
        fn.blocks[0].terminator = Terminator{Terminator::Kind::Branch,        0,       0, 0,
                                             Operand{Operand::Kind::VReg, 0}, Cond::Ne};
        fn.blocks[0].successors = {0, 0};
        fn.blocks[0].predecessors = {0, 0};
        expectError(fn, "terminator value is not dominated");
    }
    {
        Function fn = emptyFunction();
        virtualRegister(fn);
        fn.blocks[0].instructions.push_back(Instruction{
            Opcode::Add,
            {0},
            {Operand{Operand::Kind::VReg, 0}, Operand{Operand::Kind::Immediate, 0, 1}}});
        fn.blocks[0].terminator =
            Terminator{Terminator::Kind::Return, 0, 0, 0, Operand{Operand::Kind::VReg, 0}};
        verify(fn);
    }
    {
        Function fn = emptyFunction();
        virtualRegister(fn);
        fn.blocks[0].instructions.push_back(
            Instruction{Opcode::Movzx, {0}, {Operand{Operand::Kind::VReg, 0}}});
        fn.blocks[0].terminator =
            Terminator{Terminator::Kind::Return, 0, 0, 0, Operand{Operand::Kind::VReg, 0}};
        expectError(fn, "not dominated by its definition");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Trunc));
        const auto index = instructionIndex(fn, Opcode::Trunc);
        fn.vregs[0].width = Width::B16;
        fn.blocks[0].instructions[index].operands[0] =
            Operand{Operand::Kind::VReg, 0, 0, 0, 0, 0, Width::B16};
        expectError(fn, "truncation destination is not narrower");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::Trunc));
        fn.vregs[1].width = Width::B16;
        verify(fn);
    }
    {
        Function fn = validInstruction(descriptor(Opcode::FatMake));
        const auto undefined = virtualRegister(fn, RegClass::Gpr, Width::B64);
        fn.blocks[0].instructions[instructionIndex(fn, Opcode::FatMake)].operands[0] =
            Operand{Operand::Kind::VReg, undefined};
        expectError(fn, "use of undefined virtual register");
    }
    {
        Function fn = validInstruction(descriptor(Opcode::FatLoad));
        fn.bundles[0].data = fn.bundles[0].length;
        expectError(fn, "aliases its components");
    }
}

namespace typed_tests {
using namespace langc::typed_ssa;
using Function = langc::typed_ssa::Function;
using Instruction = langc::typed_ssa::Instruction;
using Opcode = langc::typed_ssa::Opcode;
using Terminator = langc::typed_ssa::Terminator;
using Program = langc::typed_ssa::Program;

TypePtr integer(Type::Kind kind) {
    return scalar(kind);
}
std::uint32_t value(Function& fn, const TypePtr& ty) {
    const auto id = static_cast<std::uint32_t>(fn.values.size());
    fn.values.push_back(ty);
    return id;
}
std::uint32_t constant(Function& fn, Type::Kind kind, std::int64_t bits) {
    const auto id = value(fn, integer(kind));
    Instruction inst;
    inst.opcode = Opcode::Iconst;
    inst.results = {id};
    inst.type = integer(kind);
    inst.immediate = static_cast<std::uint64_t>(bits);
    fn.blocks[0].instructions.push_back(std::move(inst));
    return id;
}

void fatSelectorTest() {
    Function source;
    source.name = "fat_reference";
    const auto element = scalar(Type::Kind::U8);
    const auto data_type = pointer(element, false);
    const auto reference_type = fat_reference(element, false);
    source.result = scalar(Type::Kind::Usize);
    source.signature = function_type({}, *source.result);
    source.blocks.resize(1);
    source.blocks[0].id = 0;
    const auto data = value(source, data_type);
    Instruction pointer_constant;
    pointer_constant.opcode = Opcode::Nullconst;
    pointer_constant.results = {data};
    pointer_constant.type = data_type;
    pointer_constant.immediate = 0x1000;
    source.blocks[0].instructions.push_back(std::move(pointer_constant));
    const auto length = constant(source, Type::Kind::Usize, 37);
    FatCarrier first_carrier;
    first_carrier.id = 0;
    first_carrier.data = data;
    first_carrier.length = length;
    first_carrier.element = element;
    source.fat_carriers.push_back(std::move(first_carrier));
    const auto reference = value(source, reference_type);
    Instruction make;
    make.opcode = Opcode::FatrefMake;
    make.results = {reference};
    make.operands = {data, length};
    make.type = reference_type;
    make.carrier = 0;
    source.blocks[0].instructions.push_back(std::move(make));
    const auto slot_type = pointer(reference_type, true);
    const auto slot = value(source, slot_type);
    Instruction slot_instruction;
    slot_instruction.opcode = Opcode::StackAddr;
    slot_instruction.results = {slot};
    slot_instruction.type = slot_type;
    slot_instruction.allocation = 0;
    source.blocks[0].instructions.push_back(std::move(slot_instruction));
    Instruction store;
    store.opcode = Opcode::FatrefStore;
    store.operands = {slot, data, length};
    store.type = slot_type;
    store.carrier = 0;
    store.source_carrier = 0;
    store.destination_carrier = 0;
    store.copy_transfer = true;
    store.effects = Effect::WriteMemory;
    source.blocks[0].instructions.push_back(std::move(store));
    const auto loaded = value(source, reference_type);
    Instruction load;
    load.opcode = Opcode::FatrefLoad;
    load.results = {loaded};
    load.operands = {slot};
    load.type = reference_type;
    load.carrier = 0;
    load.effects = Effect::ReadMemory;
    source.blocks[0].instructions.push_back(std::move(load));
    const auto projected_length = value(source, source.result);
    Instruction project;
    project.opcode = Opcode::FatrefLength;
    project.results = {projected_length};
    project.operands = {loaded};
    project.type = source.result;
    project.carrier = 0;
    source.blocks[0].instructions.push_back(std::move(project));
    Terminator ret;
    ret.kind = TerminatorKind::Ret;
    ret.value = projected_length;
    source.blocks[0].terminator = ret;
    try {
        const Program program{{source}};
        verify(program);
        const auto machine = backend::select(program);
        machine::verify(machine);
        const auto assembly = backend::emitAssembly(machine, false);
        if (machine.functions.at(0).frame.at(0).size != 16 ||
            assembly.find("qword ptr [rdx+8]") == std::string::npos ||
            assembly.find("lea ") == std::string::npos) {
            fail("fat-reference lowering omitted the aligned pair");
        }
    } catch (const std::runtime_error& error) {
        fail(std::string("fat-reference lowering failed: ") + error.what());
    }
}

void fatPhiSelectorTest() {
    Function source;
    source.name = "fat_phi";
    source.result = scalar(Type::Kind::Usize);
    source.signature = function_type({}, *source.result);
    source.blocks.resize(3);
    for (unsigned id = 0; id < 3; ++id)
        source.blocks[id].id = id;
    const auto element = scalar(Type::Kind::U8);
    const auto data_type = pointer(element, false);
    const auto data_phi = value(source, data_type);
    const auto length_phi = value(source, source.result);
    FatCarrier carrier;
    carrier.id = 0;
    carrier.data = data_phi;
    carrier.length = length_phi;
    carrier.element = element;
    carrier.phi_data = data_phi;
    carrier.phi_length = length_phi;
    source.fat_carriers.push_back(std::move(carrier));
    std::vector<std::uint32_t> data;
    std::vector<std::uint32_t> length;
    for (const unsigned predecessor : {0U, 1U}) {
        const auto pointer = value(source, data_type);
        Instruction pointer_constant;
        pointer_constant.opcode = Opcode::Nullconst;
        pointer_constant.results = {pointer};
        pointer_constant.type = data_type;
        source.blocks[predecessor].instructions.push_back(std::move(pointer_constant));
        const auto size = value(source, source.result);
        Instruction size_constant;
        size_constant.opcode = Opcode::Iconst;
        size_constant.results = {size};
        size_constant.type = source.result;
        size_constant.immediate = predecessor == 0 ? 37 : 41;
        source.blocks[predecessor].instructions.push_back(std::move(size_constant));
        data.push_back(pointer);
        length.push_back(size);
        Terminator jump;
        jump.kind = TerminatorKind::Br;
        jump.target = 2;
        source.blocks[predecessor].terminator = jump;
    }
    Phi pair_data;
    pair_data.dest = data_phi;
    pair_data.type = data_type;
    pair_data.incoming = {{0, data[0]}, {1, data[1]}};
    pair_data.carrier = 0;
    Phi pair_length;
    pair_length.dest = length_phi;
    pair_length.type = source.result;
    pair_length.incoming = {{0, length[0]}, {1, length[1]}};
    pair_length.carrier = 0;
    source.blocks[2].phis = {std::move(pair_data), std::move(pair_length)};
    Terminator ret;
    ret.kind = TerminatorKind::Ret;
    ret.value = length_phi;
    source.blocks[2].terminator = ret;
    try {
        const Program program{{source}};
        verify(program);
        const auto machine = backend::select(program);
        machine::verify(machine);
        const auto& function = machine.functions.at(0);
        const auto loads = std::count_if(function.blocks[2].instructions.begin(),
                                         function.blocks[2].instructions.end(),
                                         [](const langc::machine::Instruction& inst) {
                                             return inst.opcode == langc::machine::Opcode::FatLoad;
                                         });
        if (loads != 1)
            fail("fat phi did not load exactly one logical pair");
    } catch (const std::runtime_error& error) {
        fail(std::string("fat-phi lowering failed: ") + error.what());
    }
}

void checkedDivisionTests() {
    for (const auto kind : {Type::Kind::U8, Type::Kind::I32, Type::Kind::U32, Type::Kind::U64}) {
        for (const auto op :
             {Opcode::SdivChecked, Opcode::SremChecked, Opcode::UdivChecked, Opcode::UremChecked}) {
            if ((op == Opcode::SdivChecked || op == Opcode::SremChecked) && kind != Type::Kind::I32)
                continue;
            if ((op == Opcode::UdivChecked || op == Opcode::UremChecked) && kind == Type::Kind::I32)
                continue;
            Function source;
            source.name = "division";
            source.result = scalar(kind);
            source.signature = function_type({}, *source.result);
            source.blocks.resize(3);
            for (unsigned id = 0; id < 3; ++id)
                source.blocks[id].id = id;
            const auto lhs = constant(source, kind, 12);
            const auto rhs = constant(source, kind, 3);
            const auto result = value(source, scalar(kind));
            const auto guard = value(source, scalar(Type::Kind::Bool));
            Instruction inst;
            inst.opcode = op;
            inst.results = {result, guard};
            inst.operands = {lhs, rhs};
            inst.type = scalar(kind);
            inst.effects = Effect::MayTrap;
            inst.may_trap = true;
            inst.guard = 0;
            source.guards.push_back(Guard{0, GuardKind::DivisionByZero, guard, 0, 1});
            source.blocks[0].instructions.push_back(std::move(inst));
            Terminator branch;
            branch.kind = TerminatorKind::CondBr;
            branch.condition = guard;
            branch.true_target = 1;
            branch.false_target = 2;
            source.blocks[0].terminator = branch;
            Terminator ret;
            ret.kind = TerminatorKind::Ret;
            ret.value = result;
            source.blocks[1].terminator = ret;
            Terminator trap;
            trap.kind = TerminatorKind::Trap;
            trap.trap_kind = GuardKind::DivisionByZero;
            source.blocks[2].terminator = trap;
            try {
                const Program program{{source}};
                verify(program);
                const auto machine = backend::select(program);
                machine::verify(machine);
                const auto assembly = backend::emitAssembly(machine, false);
                const bool signed_div = op == Opcode::SdivChecked || op == Opcode::SremChecked;
                const std::string divide = signed_div                ? "idiv"
                                           : kind == Type::Kind::U64 ? "div rcx"
                                                                     : "div ecx";
                const std::string zero_high =
                    kind == Type::Kind::U64 ? "xor rdx, rdx" : "xor edx, edx";
                if (assembly.find(divide) == std::string::npos ||
                    assembly.find("langc_rt_trap") == std::string::npos ||
                    (!signed_div && assembly.find(zero_high + "\n  div") == std::string::npos) ||
                    (kind == Type::Kind::U8 &&
                     assembly.find("mov byte ptr") == std::string::npos)) {
                    fail("division lowering omitted an operation, high-dividend initialization, or "
                         "trap");
                }
            } catch (const std::runtime_error& error) {
                fail(std::string("division lowering failed: ") + error.what());
            }
        }
    }
}

void checkedArithmeticTests() {
    for (const auto kind : {Type::Kind::U8, Type::Kind::U32, Type::Kind::U64}) {
        for (const auto op : {Opcode::UaddChecked, Opcode::UsubChecked, Opcode::UmulChecked}) {
            Function source;
            source.name = "checked_unsigned_arithmetic";
            source.result = scalar(kind);
            source.signature = function_type({}, *source.result);
            source.blocks.resize(3);
            for (unsigned id = 0; id < 3; ++id)
                source.blocks[id].id = id;
            const auto lhs = constant(source, kind, 12);
            const auto rhs = constant(source, kind, 3);
            const auto result = value(source, source.result);
            const auto guard = value(source, scalar(Type::Kind::Bool));
            Instruction inst;
            inst.opcode = op;
            inst.results = {result, guard};
            inst.operands = {lhs, rhs};
            inst.type = source.result;
            inst.effects = Effect::MayTrap;
            inst.may_trap = true;
            inst.guard = 0;
            source.guards.push_back(Guard{0, GuardKind::Overflow, guard, 0, 1});
            source.blocks[0].instructions.push_back(std::move(inst));
            Terminator branch;
            branch.kind = TerminatorKind::CondBr;
            branch.condition = guard;
            branch.true_target = 1;
            branch.false_target = 2;
            source.blocks[0].terminator = branch;
            Terminator ret;
            ret.kind = TerminatorKind::Ret;
            ret.value = result;
            source.blocks[1].terminator = ret;
            Terminator trap;
            trap.kind = TerminatorKind::Trap;
            trap.trap_kind = GuardKind::Overflow;
            source.blocks[2].terminator = trap;
            try {
                const Program program{{source}};
                verify(program);
                const auto machine = backend::select(program);
                machine::verify(machine);
                const auto assembly = backend::emitAssembly(machine, false);
                const auto condition =
                    std::find_if(machine.functions.at(0).blocks.at(0).instructions.begin(),
                                 machine.functions.at(0).blocks.at(0).instructions.end(),
                                 [](const langc::machine::Instruction& instruction) {
                                     return instruction.opcode == langc::machine::Opcode::Setcc;
                                 });
                if (condition == machine.functions.at(0).blocks.at(0).instructions.end())
                    fail("checked unsigned arithmetic omitted its validity flag");
                if (op == Opcode::UmulChecked) {
                    const auto multiply =
                        std::find_if(machine.functions.at(0).blocks.at(0).instructions.begin(),
                                     machine.functions.at(0).blocks.at(0).instructions.end(),
                                     [](const langc::machine::Instruction& instruction) {
                                         return instruction.opcode == langc::machine::Opcode::Mul;
                                     });
                    if (multiply == machine.functions.at(0).blocks.at(0).instructions.end() ||
                        machine.functions.at(0).vregs.at(multiply->defs.at(0)).width !=
                            (kind == Type::Kind::U64 ? Width::B64 : Width::B32) ||
                        condition->condition != Cond::E ||
                        assembly.find(kind == Type::Kind::U64 ? "mul rcx" : "mul ecx") ==
                            std::string::npos ||
                        (kind != Type::Kind::U64 &&
                         assembly.find("mul rcx") != std::string::npos) ||
                        (kind == Type::Kind::U8 &&
                         assembly.find("mov byte ptr") == std::string::npos))
                        fail("unsigned multiply used the wrong product width or overflow "
                             "predicate\n" +
                             assembly);
                } else if (condition->condition != Cond::Ae ||
                           assembly.find("cmovae") == std::string::npos ||
                           assembly.find("cmovb") != std::string::npos) {
                    fail("unsigned add/sub validity predicate is inverted");
                }
            } catch (const std::runtime_error& error) {
                fail(std::string("checked-unsigned-arithmetic lowering failed: ") + error.what());
            }
        }
    }
}

std::uint32_t floatingConstant(Function& fn, Type::Kind kind, double number) {
    const auto id = value(fn, scalar(kind));
    Instruction inst;
    inst.opcode = Opcode::Fconst;
    inst.results = {id};
    inst.type = scalar(kind);
    if (kind == Type::Kind::F32) {
        const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(number));
        inst.immediate = bits;
    } else {
        inst.immediate = static_cast<std::uint64_t>(std::bit_cast<std::uint64_t>(number));
    }
    fn.blocks[0].instructions.push_back(std::move(inst));
    return id;
}

void floatingSelectorTest() {
    Function source;
    source.name = "floating";
    source.result = scalar(Type::Kind::F64);
    source.signature = function_type({}, *source.result);
    source.blocks.resize(1);
    const auto lhs = floatingConstant(source, Type::Kind::F64, 1.0);
    const auto rhs = floatingConstant(source, Type::Kind::F64, 2.0);
    const auto add = value(source, source.result);
    const auto mul = value(source, source.result);
    const auto div = value(source, source.result);
    const auto equal = value(source, scalar(Type::Kind::Bool));
    const auto selected = value(source, source.result);
    const auto integer = constant(source, Type::Kind::I32, 7);
    const auto unsigned_integer = constant(source, Type::Kind::U32, 9);
    const auto from_i32 = value(source, source.result);
    const auto from_u32 = value(source, scalar(Type::Kind::F32));
    const auto widened = value(source, source.result);
    const auto narrowed = value(source, scalar(Type::Kind::F32));
    const auto result = value(source, source.result);
    const auto instruction = [](Opcode opcode, std::vector<std::uint32_t> results,
                                  std::vector<std::uint32_t> operands, TypePtr type) {
        Instruction built;
        built.opcode = opcode;
        built.results = std::move(results);
        built.operands = std::move(operands);
        built.type = std::move(type);
        return built;
    };
    for (auto inst : {instruction(Opcode::Fadd, {add}, {lhs, rhs}, source.result),
                      instruction(Opcode::Fmul, {mul}, {lhs, rhs}, source.result),
                      instruction(Opcode::Fdiv, {div}, {lhs, rhs}, source.result),
                      instruction(Opcode::Fcmp, {equal}, {add, mul}, scalar(Type::Kind::Bool)),
                      instruction(Opcode::Select, {selected}, {equal, add, mul}, source.result),
                      instruction(Opcode::Sitofp, {from_i32}, {integer}, source.result),
                      instruction(Opcode::Uitofp, {from_u32}, {unsigned_integer},
                                  scalar(Type::Kind::F32)),
                      instruction(Opcode::Fpext, {widened}, {from_u32}, source.result),
                      instruction(Opcode::Fptrunc, {narrowed}, {from_i32},
                                  scalar(Type::Kind::F32)),
                      instruction(Opcode::Fadd, {result}, {selected, from_i32}, source.result)}) {
        if (inst.opcode == Opcode::Fcmp)
            inst.predicate = Predicate::Oeq;
        source.blocks[0].instructions.push_back(std::move(inst));
    }
    Terminator ret;
    ret.kind = TerminatorKind::Ret;
    ret.value = result;
    source.blocks[0].terminator = ret;
    try {
        const Program program{{source}};
        verify(program);
        const auto machine = backend::select(program);
        try {
            machine::verify(machine);
        } catch (const std::runtime_error& error) {
            fail(std::string("floating machine verification failed: ") + error.what() + "\n" +
                 text(machine));
        }
        const auto assembly = backend::emitAssembly(machine, false);
        for (const auto* mnemonic : {"addsd", "mulsd", "divsd", "ucomisd", "cvtsi2sd",
                                       "cvtsi2ss", "cvtss2sd", "cvtsd2ss", "movss",
                                       "movsd xmm0, xmm1"}) {
            if (assembly.find(mnemonic) == std::string::npos)
                fail(std::string("floating lowering omitted ") + mnemonic);
        }
    } catch (const std::runtime_error& error) {
        fail(std::string("floating lowering failed: ") + error.what());
    }
}

void checkedFloatConversionTest() {
    Function source;
    source.name = "float_to_integer";
    source.result = scalar(Type::Kind::U32);
    source.signature = function_type({}, *source.result);
    source.blocks.resize(3);
    for (std::uint32_t id = 0; id < 3; ++id)
        source.blocks[id].id = id;
    const auto number = floatingConstant(source, Type::Kind::F64, 3.0);
    const auto result = value(source, source.result);
    const auto valid = value(source, scalar(Type::Kind::Bool));
    Instruction conversion;
    conversion.opcode = Opcode::FptouiChecked;
    conversion.results = {result, valid};
    conversion.operands = {number};
    conversion.type = source.result;
    conversion.effects = Effect::MayTrap;
    conversion.may_trap = true;
    conversion.guard = 0;
    source.blocks[0].instructions.push_back(std::move(conversion));
    source.guards.push_back(Guard{0, GuardKind::InvalidCast, valid, 0, 1});
    Terminator branch;
    branch.kind = TerminatorKind::CondBr;
    branch.condition = valid;
    branch.true_target = 1;
    branch.false_target = 2;
    source.blocks[0].terminator = branch;
    Terminator ret;
    ret.kind = TerminatorKind::Ret;
    ret.value = result;
    source.blocks[1].terminator = ret;
    Terminator trap;
    trap.kind = TerminatorKind::Trap;
    trap.trap_kind = GuardKind::InvalidCast;
    source.blocks[2].terminator = trap;
    try {
        const Program program{{source}};
        verify(program);
        const auto machine = backend::select(program);
        machine::verify(machine);
        const auto assembly = backend::emitAssembly(machine, false);
        if (assembly.find("cvttsd2si") == std::string::npos ||
            assembly.find("ucomisd") == std::string::npos ||
            assembly.find("langc_rt_trap") == std::string::npos)
            fail("checked floating conversion omitted conversion, range check, or trap");
    } catch (const std::runtime_error& error) {
        fail(std::string("checked floating conversion failed: ") + error.what());
    }
}

void boolNotTest() {
    Function source;
    source.name = "bool_not";
    source.result = scalar(Type::Kind::Bool);
    source.signature = function_type({}, *source.result);
    source.blocks.resize(1);
    const auto input = value(source, source.result);
    Instruction constant;
    constant.opcode = Opcode::Bconst;
    constant.results = {input};
    constant.type = source.result;
    constant.immediate = 1;
    source.blocks[0].instructions.push_back(std::move(constant));
    const auto result = value(source, source.result);
    Instruction operation;
    operation.opcode = Opcode::BoolNot;
    operation.results = {result};
    operation.operands = {input};
    operation.type = source.result;
    source.blocks[0].instructions.push_back(std::move(operation));
    Terminator ret;
    ret.kind = TerminatorKind::Ret;
    ret.value = result;
    source.blocks[0].terminator = ret;
    try {
        const Program program{{source}};
        verify(program);
        const auto machine = backend::select(program);
        machine::verify(machine);
        const auto assembly = backend::emitAssembly(machine, false);
        if (assembly.find("xor al, cl") == std::string::npos ||
            assembly.find("not al") != std::string::npos)
            fail("boolean negation was not normalized with xor");
    } catch (const std::runtime_error& error) {
        fail(std::string("boolean-negation lowering failed: ") + error.what());
    }
}

void selectorTests() {
    for (const auto kind : {Type::Kind::U8, Type::Kind::I32, Type::Kind::U32, Type::Kind::Usize}) {
        Function source;
        source.name = "shift_" + std::to_string(static_cast<unsigned>(kind));
        source.result = scalar(kind);
        source.signature = function_type({}, *source.result);
        source.blocks.resize(3);
        for (unsigned id = 0; id < 3; ++id)
            source.blocks[id].id = id;
        const auto lhs = constant(source, kind, 1);
        const auto count = constant(source, Type::Kind::U32, 3);
        const auto result = value(source, scalar(kind));
        const auto guard = value(source, scalar(Type::Kind::Bool));
        Instruction inst;
        inst.opcode = Opcode::ShlCheckedCount;
        inst.results = {result, guard};
        inst.operands = {lhs, count};
        inst.type = scalar(kind);
        inst.effects = Effect::MayTrap;
        inst.may_trap = true;
        inst.guard = 0;
        source.guards.push_back(Guard{0, GuardKind::InvalidShift, guard, 0, 1});
        source.blocks[0].instructions.push_back(std::move(inst));
        Terminator branch;
        branch.kind = TerminatorKind::CondBr;
        branch.condition = guard;
        branch.true_target = 1;
        branch.false_target = 2;
        source.blocks[0].terminator = branch;
        Terminator ret;
        ret.kind = TerminatorKind::Ret;
        ret.value = result;
        source.blocks[1].terminator = ret;
        Terminator trap;
        trap.kind = TerminatorKind::Trap;
        trap.trap_kind = GuardKind::InvalidShift;
        source.blocks[2].terminator = trap;
        try {
            const Program program{{source}};
            verify(program);
            const auto machine = backend::select(program);
            machine::verify(machine);
            const auto assembly = backend::emitAssembly(machine, false);
            if (assembly.find("shl") == std::string::npos ||
                assembly.find("langc_rt_trap") == std::string::npos ||
                assembly.find("mov rcx, qword ptr") != std::string::npos) {
                fail("shift lowering omitted an operation/trap or widened its count");
            }
        } catch (const std::runtime_error& error) {
            fail(std::string("shift lowering failed: ") + error.what());
        }
    }
}

} // namespace typed_tests

} // namespace

int main(int argc, char** argv) {
    try {
        descriptorTests();
        verifierTests();
        typed_tests::boolNotTest();
        typed_tests::floatingSelectorTest();
        typed_tests::checkedFloatConversionTest();
        typed_tests::selectorTests();
        typed_tests::checkedDivisionTests();
        typed_tests::checkedArithmeticTests();
        typed_tests::fatSelectorTest();
        typed_tests::fatPhiSelectorTest();
        if (argc == 3 && std::string(argv[1]) == "--inventory") {
            std::ofstream output(argv[2]);
            if (!output)
                fail("could not write descriptor inventory");
            output << descriptorText();
        }
        std::cout << "machine IR tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "machine IR test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
