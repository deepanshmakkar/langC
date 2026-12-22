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
TypePtr f64 = scalar(Type::Kind::F64);

std::uint32_t value(Function& function, TypePtr type) {
    const auto id = static_cast<std::uint32_t>(function.values.size());
    function.values.push_back(std::move(type));
    return id;
}

Function declaration(const std::string& name, std::vector<Type> parameters, Type result) {
    Function function;
    function.name = name;
    function.signature = function_type(std::move(parameters), std::move(result));
    return function;
}

Function add_function() {
    auto function = declaration("add", {*i32, *i32}, *i32);
    const auto lhs = value(function, i32);
    const auto rhs = value(function, i32);
    function.parameters = {{lhs, 0}, {rhs, 1}};
    function.result = i32;
    function.blocks.resize(1);
    Instruction add;
    add.opcode = Opcode::IaddWrap;
    add.type = i32;
    const auto result = value(function, i32);
    add.results = {result};
    add.operands = {lhs, rhs};
    function.blocks[0].instructions.push_back(std::move(add));
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = result;
    return function;
}

Function float_identity() {
    auto function = declaration("float_identity", {*f64}, *f64);
    const auto argument = value(function, f64);
    function.parameters = {{argument, 0}};
    function.result = f64;
    function.blocks.resize(1);
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = argument;
    return function;
}

Function stack_sum() {
    auto function = declaration("stack_sum", std::vector<Type>(10, *i32), *i32);
    auto total = value(function, i32);
    for (std::size_t index = 0; index < 10; ++index) {
        const auto argument = value(function, i32);
        function.parameters.push_back({argument, static_cast<std::uint32_t>(index)});
    }
    function.result = i32;
    function.blocks.resize(1);
    Instruction zero;
    zero.opcode = Opcode::Iconst;
    zero.type = i32;
    zero.results = {total};
    function.blocks[0].instructions.push_back(zero);
    for (const auto& parameter : function.parameters) {
        const auto next = value(function, i32);
        Instruction add;
        add.opcode = Opcode::IaddWrap;
        add.type = i32;
        add.results = {next};
        add.operands = {total, parameter.value};
        function.blocks[0].instructions.push_back(std::move(add));
        total = next;
    }
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = total;
    return function;
}

void call(Function& function, const std::string& name, const Function& callee,
          const std::vector<std::uint32_t>& arguments, std::uint32_t result) {
    Instruction instruction;
    instruction.opcode = Opcode::CallDirect;
    instruction.type = callee.signature->result;
    instruction.callee = name;
    instruction.operands = arguments;
    if (result != kNoValue)
        instruction.results = {result};
    instruction.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    instruction.may_trap = true;
    function.blocks[0].instructions.push_back(std::move(instruction));
}

void call_aggregate(Function& function, const std::string& name, const TypePtr& result,
                    const std::vector<std::uint32_t>& arguments, std::uint32_t destination) {
    Instruction instruction;
    instruction.opcode = Opcode::CallDirect;
    instruction.type = result;
    instruction.callee = name;
    instruction.operands = arguments;
    instruction.sret = destination;
    instruction.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    instruction.may_trap = true;
    function.blocks[0].instructions.push_back(std::move(instruction));
}

Function make_pair(const TypePtr& pair) {
    auto function = declaration("make_pair", {*i32, *i32}, *pair);
    const auto lhs = value(function, i32);
    const auto rhs = value(function, i32);
    function.parameters = {{lhs, 0}, {rhs, 1}};
    function.result = pair;
    const auto local = value(function, langc::typed_ssa::pointer(pair, true));
    function.blocks.resize(1);
    Instruction address;
    address.opcode = Opcode::StackAddr;
    address.type = function.values[local];
    address.allocation = 0;
    address.results = {local};
    function.blocks[0].instructions.push_back(address);
    Instruction make;
    make.opcode = Opcode::AggregateMake;
    make.type = pair;
    make.effects = Effect::WriteMemory;
    make.operands = {local, lhs, rhs};
    function.blocks[0].instructions.push_back(make);
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    return function;
}

Function forward_pair(const TypePtr& pair) {
    auto unit = langc::typed_ssa::scalar(Type::Kind::Unit);
    auto function = declaration("forward_pair", {}, *unit);
    function.result = unit;
    function.signature = function_type({*pair}, *unit);
    const auto argument = value(function, pair);
    function.parameters = {{argument, 0}};
    function.blocks.resize(1);
    Instruction call_instruction;
    call_instruction.opcode = Opcode::CallDirect;
    call_instruction.type = function.result;
    call_instruction.callee = "ignore_pair";
    call_instruction.operands = {argument};
    call_instruction.effects =
        Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    call_instruction.may_trap = true;
    function.blocks[0].instructions.push_back(call_instruction);
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    return function;
}

Function ignore_pair(const TypePtr& pair) {
    auto function =
        declaration("ignore_pair", {*pair}, *langc::typed_ssa::scalar(Type::Kind::Unit));
    const auto argument = value(function, pair);
    function.parameters = {{argument, 0}};
    function.result = langc::typed_ssa::scalar(Type::Kind::Unit);
    function.blocks.resize(1);
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    return function;
}

Function entry(const TypePtr& pair) {
    Function function;
    function.name = "main";
    function.signature = function_type({}, *i32);
    function.result = i32;
    function.blocks.resize(1);
    const auto two = value(function, i32);
    const auto three = value(function, i32);
    const auto sum = value(function, i32);
    Instruction two_constant;
    two_constant.opcode = Opcode::Iconst;
    two_constant.type = i32;
    two_constant.results = {two};
    two_constant.immediate = 2;
    function.blocks[0].instructions.push_back(two_constant);
    Instruction three_constant;
    three_constant.opcode = Opcode::Iconst;
    three_constant.type = i32;
    three_constant.results = {three};
    three_constant.immediate = 3;
    function.blocks[0].instructions.push_back(three_constant);

    Program signatures;
    signatures.functions = {add_function(), make_pair(pair), forward_pair(pair), ignore_pair(pair)};
    signatures.functions.push_back(stack_sum());
    signatures.functions.push_back(float_identity());
    signatures.externals = {declaration("probe",
                                        {*i32, *f64, *i32, *f64, *i32, *f64, *i32, *f64, *i32, *f64,
                                         *i32, *f64, *f64, *f64, *i32, *f64, *i32, *f64},
                                        *i32)};
    signatures.externals.push_back(declaration("float_to_int", {*f64}, *i32));

    call(function, "add", signatures.functions[0], {two, three}, sum);
    const auto target = value(function, function_type({*i32, *i32}, *i32));
    Instruction function_address;
    function_address.opcode = Opcode::FnAddr;
    function_address.type = function.values[target];
    function_address.results = {target};
    function_address.callee = "add";
    function.blocks[0].instructions.push_back(function_address);
    const auto indirect_result = value(function, i32);
    Instruction indirect;
    indirect.opcode = Opcode::CallIndirect;
    indirect.type = i32;
    indirect.results = {indirect_result};
    indirect.operands = {target, two, three};
    indirect.effects = Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap;
    indirect.may_trap = true;
    function.blocks[0].instructions.push_back(indirect);
    const auto combined = value(function, i32);
    Instruction combine;
    combine.opcode = Opcode::IaddWrap;
    combine.type = i32;
    combine.results = {combined};
    combine.operands = {sum, indirect_result};
    function.blocks[0].instructions.push_back(combine);
    std::vector<std::uint32_t> probe_arguments;
    const std::vector<TypePtr> probe_parameter_types{i32, f64, i32, f64, i32, f64, i32, f64, i32,
                                                     f64, i32, f64, f64, f64, i32, f64, i32, f64};
    for (std::size_t index = 0; index < probe_parameter_types.size(); ++index) {
        const bool is_integer = probe_parameter_types[index]->kind == Type::Kind::I32;
        const auto argument = value(function, probe_parameter_types[index]);
        Instruction constant;
        constant.opcode = is_integer ? Opcode::Iconst : Opcode::Fconst;
        constant.type = probe_parameter_types[index];
        constant.results = {argument};
        constant.immediate = is_integer ? index / 2 : 0;
        if (!is_integer) {
            const std::uint64_t floating_index = index < 12 ? index / 2 : (index - 10);
            const auto bits =
                UINT64_C(0x3fe0000000000000) +
                static_cast<std::uint64_t>(floating_index) * UINT64_C(0x0008000000000000);
            constant.immediate = bits;
        }
        function.blocks[0].instructions.push_back(std::move(constant));
        probe_arguments.push_back(argument);
    }
    const auto probe_result = value(function, i32);
    call(function, "probe", signatures.externals[0], probe_arguments, probe_result);

    std::vector<std::uint32_t> stack_arguments;
    for (std::uint32_t index = 0; index < 10; ++index) {
        const auto argument = value(function, i32);
        Instruction constant;
        constant.opcode = Opcode::Iconst;
        constant.type = i32;
        constant.results = {argument};
        constant.immediate = index;
        function.blocks[0].instructions.push_back(std::move(constant));
        stack_arguments.push_back(argument);
    }
    const auto stack_result = value(function, i32);
    call(function, "stack_sum", signatures.functions[4], stack_arguments, stack_result);

    const auto float_constant = value(function, f64);
    Instruction floating;
    floating.opcode = Opcode::Fconst;
    floating.type = f64;
    floating.results = {float_constant};
    floating.immediate = UINT64_C(0x400921fb54442d18); // pi
    function.blocks[0].instructions.push_back(floating);
    const auto float_result = value(function, f64);
    call(function, "float_identity", signatures.functions[5], {float_constant}, float_result);
    const auto converted = value(function, i32);
    call(function, "float_to_int", signatures.externals[1], {float_result}, converted);
    const auto pair_result = value(function, i32);
    const auto pair_address = value(function, langc::typed_ssa::pointer(pair, true));
    Instruction pair_stack;
    pair_stack.opcode = Opcode::StackAddr;
    pair_stack.type = function.values[pair_address];
    pair_stack.allocation = 0;
    pair_stack.results = {pair_address};
    function.blocks[0].instructions.push_back(pair_stack);
    call_aggregate(function, "make_pair", pair, {two, three}, pair_address);
    const auto aggregate_entry = declaration("call_native_aggregate", {}, *i32);
    call(function, "call_native_aggregate", aggregate_entry, {}, pair_result);

    const auto total1 = value(function, i32);
    const auto total2 = value(function, i32);
    const auto total3 = value(function, i32);
    const auto final = value(function, i32);
    const std::vector<std::pair<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>> sums{
        {{probe_result, probe_result}, total1},
        {{total1, stack_result}, total2},
        {{total2, converted}, total3}};
    for (const auto& addition : sums) {
        Instruction add;
        add.opcode = Opcode::IaddWrap;
        add.type = i32;
        add.results = {addition.second};
        add.operands = {addition.first.first, addition.first.second};
        function.blocks[0].instructions.push_back(std::move(add));
    }
    Instruction aggregate_add;
    aggregate_add.opcode = Opcode::IaddWrap;
    aggregate_add.type = i32;
    aggregate_add.results = {final};
    aggregate_add.operands = {total3, pair_result};
    function.blocks[0].instructions.push_back(aggregate_add);
    function.blocks[0].terminator.kind = TerminatorKind::Ret;
    function.blocks[0].terminator.value = final;
    return function;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: langc_native_call_test <assembly>\n";
        return 2;
    }
    const auto pair = langc::typed_ssa::aggregate("pair", {*i32, *i32});
    Program program;
    program.functions = {add_function(),     float_identity(),  stack_sum(), make_pair(pair),
                         forward_pair(pair), ignore_pair(pair), entry(pair)};
    program.externals = {declaration("probe",
                                     {*i32, *f64, *i32, *f64, *i32, *f64, *i32, *f64, *i32, *f64,
                                      *i32, *f64, *f64, *f64, *i32, *f64, *i32, *f64},
                                     *i32),
                         declaration("float_to_int", {*f64}, *i32),
                         declaration("call_native_aggregate", {}, *i32)};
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
        return output ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
