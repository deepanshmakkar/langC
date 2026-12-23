#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "langc/backend/x86_64.h"

using namespace langc;
using namespace langc::typed_ssa;

namespace {
TypePtr i32 = scalar(Type::Kind::I32);
TypePtr usize = scalar(Type::Kind::Usize);
TypePtr byte = scalar(Type::Kind::U8);
TypePtr fat = fat_reference(byte, false);

std::uint32_t value(Function& function, TypePtr type) {
    const auto id = static_cast<std::uint32_t>(function.values.size());
    function.values.push_back(std::move(type));
    return id;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
FatCarrier carrier(std::uint32_t id, std::uint32_t data, std::uint32_t length) {
    FatCarrier result;
    result.id = id;
    result.data = data;
    result.length = length;
    result.element = byte;
    return result;
}

Function declaration(const std::string& name, std::vector<Type> parameters, Type result) {
    Function function;
    function.name = name;
    function.signature = function_type(std::move(parameters), std::move(result));
    return function;
}

void call(Function& function, const std::string& name, const TypePtr& result,
          const std::vector<std::uint32_t>& arguments, std::uint32_t destination = kNoValue) {
    Instruction instruction;
    instruction.opcode = Opcode::CallDirect;
    instruction.type = result;
    instruction.callee = name;
    instruction.operands = arguments;
    if (destination == kNoValue)
        instruction.results = {value(function, result)};
    else
        instruction.sret = destination;
    instruction.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    instruction.may_trap = true;
    function.blocks[0].instructions.push_back(std::move(instruction));
}

Function make_fat() {
    auto function = declaration("make_fat", {*langc::typed_ssa::pointer(byte, false)}, *fat);
    const auto data = value(function, langc::typed_ssa::pointer(byte, false));
    const auto length = value(function, usize);
    const auto result = value(function, fat);
    function.parameters = {{data, 0}};
    function.result = fat;
    function.fat_carriers.push_back(carrier(0, data, length));
    function.blocks.resize(1);
    Instruction constant;
    constant.opcode = Opcode::Iconst;
    constant.type = usize;
    constant.results = {length};
    constant.immediate = 8;
    function.blocks[0].instructions.push_back(constant);
    Instruction instruction;
    instruction.opcode = Opcode::FatrefMake;
    instruction.type = fat;
    instruction.carrier = 0;
    instruction.results = {result};
    instruction.operands = {data, length};
    function.blocks[0].instructions.push_back(std::move(instruction));
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = kNoValue;
    return function;
}

Function length_fat() {
    auto function = declaration("length_fat", {*fat}, *i32);
    const auto argument = value(function, fat);
    function.parameters = {{argument, 0}};
    function.result = i32;
    function.fat_carriers.push_back(carrier(0, kNoValue, kNoValue));
    function.blocks.resize(1);
    const auto length_result = value(function, usize);
    Instruction instruction;
    instruction.opcode = Opcode::FatrefLength;
    instruction.type = usize;
    instruction.results = {length_result};
    instruction.carrier = 0;
    instruction.operands = {argument};
    function.blocks[0].instructions.push_back(std::move(instruction));
    const auto narrowed = value(function, i32);
    instruction = Instruction{};
    instruction.opcode = Opcode::Trunc;
    instruction.type = i32;
    instruction.results = {narrowed};
    instruction.operands = {length_result};
    function.blocks[0].instructions.push_back(std::move(instruction));
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = narrowed;
    return function;
}

Function entry() {
    Function function = declaration("main", {}, *i32);
    function.result = i32;
    function.blocks.resize(1);
    call(function, "provide", langc::typed_ssa::pointer(byte, false), {});
    const auto data = static_cast<std::uint32_t>(function.values.size() - 1);
    const auto length = value(function, usize);
    Instruction constant;
    constant.opcode = Opcode::Iconst;
    constant.type = usize;
    constant.results = {length};
    constant.immediate = 8;
    function.blocks[0].instructions.push_back(constant);

    const auto local = value(function, langc::typed_ssa::pointer(fat, true));
    Instruction address;
    address.opcode = Opcode::StackAddr;
    address.type = function.values[local];
    address.allocation = 2;
    address.results = {local};
    function.blocks[0].instructions.push_back(address);
    call(function, "make_fat", fat, {data}, local);

    Instruction made;
    made.opcode = Opcode::FatrefMake;
    made.type = fat;
    made.results = {value(function, fat)};
    made.operands = {data, length};
    made.carrier = 0;
    function.blocks[0].instructions.push_back(made);

    Instruction stored;
    stored.opcode = Opcode::FatrefStore;
    stored.type = fat;
    stored.operands = {local, data, length};
    stored.carrier = 0;
    stored.effects = Effect::WriteMemory;
    function.fat_carriers.push_back(carrier(0, data, length));
    function.blocks[0].instructions.push_back(stored);

    Instruction loaded;
    loaded.opcode = Opcode::FatrefLoad;
    loaded.type = fat;
    loaded.effects = Effect::ReadMemory;
    loaded.results = {value(function, fat)};
    loaded.operands = {local};
    loaded.carrier = 0;
    function.blocks[0].instructions.push_back(std::move(loaded));
    const auto descriptor = static_cast<std::uint32_t>(function.values.size() - 1);
    call(function, "length_fat", i32, {descriptor});
    call(function, "verify_fat", i32, {local});

    auto total = value(function, i32);
    constant = Instruction{};
    constant.opcode = Opcode::Iconst;
    constant.type = i32;
    constant.results = {total};
    function.blocks[0].instructions.push_back(constant);
    for (const auto id : {total - 2, total - 1}) {
        const auto next = value(function, i32);
        Instruction add;
        add.opcode = Opcode::IaddWrap;
        add.type = i32;
        add.results = {next};
        add.operands = {total, id};
        function.blocks[0].instructions.push_back(std::move(add));
        total = next;
    }
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = total;
    return function;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    Program program;
    program.functions = {make_fat(), length_fat(), entry()};
    program.externals = {declaration("provide", {}, *langc::typed_ssa::pointer(byte, false)),
                         declaration("verify_fat", {*langc::typed_ssa::pointer(fat, true)}, *i32)};
    try {
        for (const auto& function : program.functions) {
            try {
                typed_ssa::verify(function);
            } catch (const std::exception& error) {
                std::cerr << function.name << ": " << error.what() << '\n';
                throw;
            }
        }
        typed_ssa::verify(program);
        const auto machine = backend::select(program);
        machine::verify(machine);
        std::ofstream output(argv[1]);
        output << backend::emitAssembly(machine, true);
        return output ? 0 : 5;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
