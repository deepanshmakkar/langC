#pragma once

#include "langc/mir/mir.h"

#include <cstdint>
#include <string>
#include <vector>

namespace langc::ssa {

constexpr std::uint32_t kNoValue = mir::kNoValue;

struct SsaPhi {
    std::uint32_t dest = kNoValue;
    sema::TypeKind type = sema::TypeKind::Unit;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> incoming;
};

// M10b: value classes. Addresses are frame tokens produced only by Alloca; everything else is
// Scalar.
enum class SsaValueClass : std::uint8_t { Scalar, Address };

// M10b: the spec's full effect bit set (03 §2.3), not an MVP subset.
enum class SsaEffect : std::uint8_t {
    None = 0,
    ReadMemory = 1,
    WriteMemory = 2,
    Allocate = 4,
    Free = 8,
    MayTrap = 16,
    NoReturn = 32,
    UnknownExternal = 64,
};

// A bit set is a mask, not an enumerator: combined values are intentionally outside the
// enumerator list, so the analyzer's "cast out of range" rule does not apply.
[[nodiscard]] constexpr SsaEffect operator|(SsaEffect lhs, SsaEffect rhs) {
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    return static_cast<SsaEffect>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
}

[[nodiscard]] constexpr bool hasEffect(SsaEffect set, SsaEffect bit) {
    return (static_cast<std::uint8_t>(set) & static_cast<std::uint8_t>(bit)) != 0;
}

// M10b: canonical, unpadded aggregate layout. Field offsets are derived from the field widths.
struct SsaField {
    std::uint64_t offset = 0;
    std::uint64_t byte_size = 0;
    sema::TypeKind type = sema::TypeKind::I32;
};

struct SsaAggregate {
    std::uint32_t id = 0;
    std::uint64_t byte_size = 0;
    std::uint64_t alignment = 1;
    std::vector<SsaField> fields;
};

struct SsaSlot {
    std::uint32_t id = 0;
    std::uint64_t byte_size = 0;
    std::uint64_t alignment = 1;
    sema::TypeKind element = sema::TypeKind::I32; // I32/Bool for scalar slots
    std::uint32_t aggregate = kNoValue;           // layout index for aggregate slots
};

struct SsaInst {
    enum class Kind : std::uint8_t {
        ConstInt,
        ConstFloat,
        ConstBool,
        Unary,
        Binary,
        Call,
        Cast,
        Alloca,
        Load,
        Store
    };
    Kind kind = Kind::ConstInt;
    std::uint32_t dest = kNoValue;
    sema::TypeKind type = sema::TypeKind::Unit;
    std::int64_t integer = 0;
    double floating = 0;
    bool boolean = false;
    sema::HirExpr::UnaryOp unary_op = sema::HirExpr::UnaryOp::Negate;
    sema::HirExpr::BinaryOp binary_op = sema::HirExpr::BinaryOp::Add;
    std::uint32_t lhs = kNoValue; // also the stored value for Store
    std::uint32_t rhs = kNoValue;
    std::string callee;
    std::size_t function_index = 0;
    std::vector<std::uint32_t> arguments;
    sema::TypeKind cast_source = sema::TypeKind::Error;
    sema::TypeKind cast_target = sema::TypeKind::Error;
    SsaEffect effects = SsaEffect::None; // set only through effectsFor()
    std::uint32_t slot = kNoValue;       // Alloca: slot id
    std::uint32_t address = kNoValue;    // Load/Store: address value
    std::uint64_t offset = 0;            // Load/Store: constant offset
    std::uint64_t width = 0;             // Load/Store: access width
};

struct SsaTerminator {
    enum class Kind : std::uint8_t { None, Return, Jump, Branch, Unreachable };
    Kind kind = Kind::None;
    bool has_value = false;
    std::uint32_t value = kNoValue;
    std::uint32_t target = kNoValue;
    std::uint32_t condition = kNoValue;
    std::uint32_t true_target = kNoValue;
    std::uint32_t false_target = kNoValue;
};

struct SsaBlock {
    std::uint32_t id = 0;
    std::vector<SsaPhi> phis;
    std::vector<SsaInst> instructions;
    SsaTerminator terminator;
    std::vector<std::uint32_t> predecessors;
};

struct SsaFunctionEffects {
    std::uint32_t function = kNoValue;
    SsaEffect effects = SsaEffect::None;
};

struct SsaFunction {
    std::string name;
    std::vector<std::uint32_t> parameters;
    sema::TypeKind result = sema::TypeKind::Unit;
    std::vector<sema::TypeKind> values;
    std::vector<SsaValueClass> value_class; // parallel to values
    std::vector<SsaBlock> blocks;
    std::uint32_t entry = 0;
    std::vector<SsaSlot> slots;
    std::vector<SsaAggregate> aggregates;
    bool is_extern = false;
    bool is_c_abi = false;
    bool is_unsafe = false;
    bool is_declaration = false;
    std::string link_name;
};

struct SsaProgram {
    std::vector<SsaFunction> functions;
    std::vector<SsaFunctionEffects> call_effects;
};

[[nodiscard]] SsaProgram build(const mir::MirProgram& program);
void verify(const SsaProgram& program);

// M10b factories: the only sanctioned way to grow the parallel arrays or derive effects.
[[nodiscard]] std::uint32_t newValue(SsaFunction& function, sema::TypeKind type,
                                     SsaValueClass value_class);
[[nodiscard]] SsaEffect effectsFor(const SsaProgram& program, const SsaInst& inst);

} // namespace langc::ssa
