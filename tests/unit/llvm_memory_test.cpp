#include "langc/llvm/llvm_ir.h"
#include "langc/ssa/opt.h"
#include "langc/ssa/ssa.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>

namespace {

using langc::sema::TypeKind;
using langc::ssa::SsaAggregate;
using langc::ssa::SsaBlock;
using langc::ssa::SsaField;
using langc::ssa::SsaFunction;
using langc::ssa::SsaInst;
using langc::ssa::SsaProgram;
using langc::ssa::SsaSlot;
using langc::ssa::SsaTerminator;
using langc::ssa::SsaValueClass;

// Parameter order mirrors the IR fields; positions are named at every call site.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeAlloca(const std::uint32_t dest, const std::uint32_t slot) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Alloca;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.slot = slot;
    return inst;
}

// Parameter order mirrors the IR fields; positions are named at every call site.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeConstant(const std::uint32_t dest, const std::int32_t value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstInt;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.integer = value;
    return inst;
}

// Parameter order mirrors the IR fields; positions are named at every call site.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeConstBool(const std::uint32_t dest, const bool value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstBool;
    inst.dest = dest;
    inst.type = TypeKind::Bool;
    inst.boolean = value;
    return inst;
}

// Parameter order mirrors the IR fields; positions are named at every call site.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeStore(const std::uint32_t slot, const std::uint32_t address, const std::uint32_t value,
                  const std::uint32_t offset, const std::uint32_t width) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Store;
    inst.type = TypeKind::Unit;
    inst.slot = slot;
    inst.address = address;
    inst.lhs = value;
    inst.offset = offset;
    inst.width = width;
    return inst;
}

// Parameter order mirrors the IR fields; positions are named at every call site.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeLoad(const std::uint32_t dest, const std::uint32_t slot, const std::uint32_t address,
                 const std::uint32_t offset, const std::uint32_t width) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::Load;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.slot = slot;
    inst.address = address;
    inst.offset = offset;
    inst.width = width;
    return inst;
}

// One function that writes both fields of an aggregate slot and reads one of them. The scalar
// slot is deliberately never written: the memory form must still be defined (zeroinit).
SsaProgram memory_program() {
    SsaProgram program;
    program.functions.emplace_back();
    SsaFunction& fn = program.functions.back();
    fn.name = "memory";
    fn.result = TypeKind::I32;
    fn.values.resize(15, TypeKind::I32);
    fn.value_class.assign(15, SsaValueClass::Scalar);
    fn.value_class[6] = SsaValueClass::Address;
    fn.value_class[7] = SsaValueClass::Address;
    fn.values[8] = TypeKind::Bool;
    fn.values[9] = TypeKind::Bool;
    fn.values[10] = TypeKind::Bool;
    fn.values[11] = TypeKind::Bool;
    fn.value_class[0] = SsaValueClass::Address;
    fn.value_class[1] = SsaValueClass::Address;
    fn.value_class[14] = SsaValueClass::Address;

    SsaSlot scalar;
    scalar.id = 0;
    scalar.byte_size = 4;
    scalar.alignment = 4;
    scalar.element = TypeKind::I32;
    fn.slots.push_back(scalar);

    SsaField low;
    low.offset = 0;
    low.byte_size = 4;
    low.type = TypeKind::I32;
    SsaField high;
    high.offset = 4;
    high.byte_size = 4;
    high.type = TypeKind::I32;
    SsaAggregate aggregate;
    aggregate.id = 0;
    aggregate.byte_size = 8;
    aggregate.alignment = 4;
    aggregate.fields = {low, high};
    fn.aggregates.push_back(aggregate);

    SsaSlot pair;
    pair.id = 1;
    pair.byte_size = 8;
    pair.alignment = 4;
    pair.aggregate = 0;
    fn.slots.push_back(pair);

    // Bool slots and mixed fields are typed by their element, not by the slot width.
    SsaSlot flag;
    flag.id = 2;
    flag.byte_size = 1;
    flag.alignment = 1;
    flag.element = TypeKind::Bool;
    fn.slots.push_back(flag);

    SsaField number;
    number.offset = 0;
    number.byte_size = 4;
    number.type = TypeKind::I32;
    SsaField truth;
    truth.offset = 4;
    truth.byte_size = 1;
    truth.type = TypeKind::Bool;
    SsaAggregate mixed;
    mixed.id = 1;
    mixed.byte_size = 8;
    mixed.alignment = 4;
    mixed.fields = {number, truth};
    fn.aggregates.push_back(mixed);

    SsaSlot holder;
    holder.id = 3;
    holder.byte_size = 8;
    holder.alignment = 4;
    holder.aggregate = 1;
    fn.slots.push_back(holder);

    // Slot 4 is allocated but never written: only zero-initialization makes its load defined.
    SsaSlot unwritten;
    unwritten.id = 4;
    unwritten.byte_size = 4;
    unwritten.alignment = 4;
    unwritten.element = TypeKind::I32;
    fn.slots.push_back(unwritten);

    fn.blocks.resize(1);
    SsaBlock& block = fn.blocks[0];
    block.id = 0;
    block.instructions.push_back(makeAlloca(0, 0));
    block.instructions.push_back(makeAlloca(1, 1));
    block.instructions.push_back(makeConstant(2, 7));
    block.instructions.push_back(makeStore(0, 0, 2, 0, 4));
    block.instructions.push_back(makeConstant(3, 9));
    block.instructions.push_back(makeStore(1, 1, 2, 0, 4));
    block.instructions.push_back(makeStore(1, 1, 3, 4, 4));
    block.instructions.push_back(makeLoad(4, 1, 1, 4, 4));
    block.instructions.push_back(makeAlloca(14, 4));
    block.instructions.push_back(makeAlloca(6, 2));
    block.instructions.push_back(makeAlloca(7, 3));
    block.instructions.push_back(makeConstBool(8, true));
    block.instructions.push_back(makeStore(2, 6, 8, 0, 1));
    block.instructions.push_back(makeStore(3, 7, 2, 0, 4));
    block.instructions.push_back(makeConstBool(9, false));
    block.instructions.push_back(makeStore(3, 7, 9, 4, 1));
    SsaInst flag_load = makeLoad(10, 2, 6, 0, 1);
    flag_load.type = TypeKind::Bool;
    block.instructions.push_back(flag_load);
    SsaInst field_load = makeLoad(11, 3, 7, 4, 1);
    field_load.type = TypeKind::Bool;
    block.instructions.push_back(field_load);
    // Slot 4 is never written, so the returned sum only stays 9 when every slot is
    // zero-initialized: 9 (aggregate field) + 0 (unwritten slot).
    block.instructions.push_back(makeLoad(12, 4, 14, 0, 4));
    block.instructions.push_back(makeConstant(5, 11));
    SsaInst sum;
    sum.kind = SsaInst::Kind::Binary;
    sum.dest = 13;
    sum.type = TypeKind::I32;
    sum.binary_op = langc::sema::HirExpr::BinaryOp::Add;
    sum.lhs = 4;
    sum.rhs = 12;
    block.instructions.push_back(sum);
    block.terminator.kind = SsaTerminator::Kind::Return;
    block.terminator.has_value = true;
    block.terminator.value = 13;
    fn.entry = 0;
    return program;
}

std::size_t count(const std::string& text, const std::string& needle) {
    std::size_t total = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size())) {
        ++total;
    }
    return total;
}

} // namespace

int main(int argc, char** argv) {
    SsaProgram program = memory_program();
    // Declarations are part of the IR contract: the fixture must stamp them like the builder.
    for (SsaFunction& fn : program.functions) {
        for (SsaBlock& block : fn.blocks) {
            for (SsaInst& inst : block.instructions) {
                inst.effects = langc::ssa::effectsFor(program, inst);
            }
        }
    }
    langc::ssa::verify(program);
    if (argc > 2) {
        const std::string level = argv[2];
        const langc::ssa::opt::Level chosen = level == "O0"   ? langc::ssa::opt::Level::O0
                                              : level == "O1" ? langc::ssa::opt::Level::O1
                                                              : langc::ssa::opt::Level::O2;
        langc::ssa::opt::optimize(program, {chosen, true, false, nullptr});
        langc::ssa::verify(program);
    }
    const std::string text = langc::llvm_ir::emit(program);

    // These pins describe the unoptimized lowering; optimization legally removes slots.
    if (argc <= 2) {
        // Every slot is zero-initialized once, so an unwritten slot is not undef.
        assert(count(text, "zeroinitializer") == 5);
        // A Bool slot allocates a byte but stores an i1; a mixed aggregate keeps field types.
        assert(text.find("alloca i1") != std::string::npos);
        assert(text.find("alloca { i32, i1 }") != std::string::npos);
        // Each aggregate store needs its own temporary name.
        assert(text.find("%g0 = getelementptr") != std::string::npos);
        assert(text.find("%g1 = getelementptr") != std::string::npos);
    }

    if (argc > 1) {
        std::ofstream out(argv[1]);
        out << text;
        out.close();
        assert(out.good() || !out.fail());
    }
    return 0;
}
