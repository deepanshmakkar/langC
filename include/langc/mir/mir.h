#pragma once

#include "langc/frontend/source.h"
#include "langc/sema/hir.h"

#include <cstdint>
#include <string>
#include <vector>

namespace langc::mir {

constexpr std::uint32_t kNoValue = 0xffffffffU;

struct MirLocal {
    std::uint32_t id = kNoValue;
    sema::TypeKind type = sema::TypeKind::Error;
    std::string name;
    bool parameter = false;
    bool needs_drop = false;
    bool mutable_binding = true;
    // M6 reference/fat-reference and fixed-array carrier metadata. A fat
    // reference is one logical local; its two descriptor words are not
    // separate MIR locals.
    bool reference = false;
    bool mutable_reference = false;
    bool fat_reference = false;
    bool array = false;
    std::uint64_t array_length = 0;
};

// M5 keeps whole-local moves and rejectable projections in the same place form,
// so partial moves are diagnosed instead of being lost during lowering.
struct MirProjection {
    enum class Kind : std::uint8_t {
        Field,
        ConstantIndex,
        DynamicIndex,
        DerefSharedRef,
        DerefMutableRef,
        DerefRawPointer,
    };
    Kind kind = Kind::Field;
    std::uint32_t field_index = 0;
    std::uint64_t constant_index = 0;
    std::uint32_t dynamic_index = kNoValue;
};

struct MirPlace {
    enum class Root : std::uint8_t { Local, Global, Static };
    Root root = Root::Local;
    std::uint32_t local = kNoValue;
    std::uint32_t global = kNoValue;
    std::uint32_t static_item = kNoValue;
    std::vector<MirProjection> projections;
};

struct MirInst {
    enum class Kind : std::uint8_t {
        ConstInt,
        ConstFloat,
        ConstBool,
        Unary,
        Binary,
        Call,
        Copy,
        Cast,
        Move,
        StorageLive,
        StorageDead,
        Drop,
        DropIfInitialized,
        BorrowShared,
        BorrowMutable,
        // M6 bounds guard; the proof id is metadata for the later typed SSA verifier.
        BoundsCheck,
    };
    Kind kind = Kind::ConstInt;
    std::uint32_t dest = kNoValue;
    sema::TypeKind type = sema::TypeKind::Unit;
    std::int64_t integer = 0;
    double floating = 0;
    bool boolean = false;
    sema::HirExpr::UnaryOp unary_op = sema::HirExpr::UnaryOp::Negate;
    sema::HirExpr::BinaryOp binary_op = sema::HirExpr::BinaryOp::Add;
    std::uint32_t lhs = kNoValue;
    std::uint32_t rhs = kNoValue;
    std::string callee;
    std::size_t function_index = 0;
    std::vector<std::uint32_t> arguments;
    sema::TypeKind cast_source = sema::TypeKind::Error;
    sema::TypeKind cast_target = sema::TypeKind::Error;
    MirPlace source_place;
    MirPlace dest_place;
    bool reborrow = false;
    bool declaration = false;
    bool slice_coercion = false;
    std::uint64_t slice_length = 0;
    std::uint32_t bounds_index = kNoValue;
    std::uint32_t bounds_length = kNoValue;
    std::uint32_t bounds_proof = kNoValue;
    frontend::Span span;
};

struct MirTerminator {
    enum class Kind : std::uint8_t { None, Return, Jump, Branch, Unreachable };
    Kind kind = Kind::None;
    bool has_value = false;
    std::uint32_t value = kNoValue;
    std::uint32_t target = kNoValue;
    std::uint32_t condition = kNoValue;
    std::uint32_t true_target = kNoValue;
    std::uint32_t false_target = kNoValue;
    frontend::Span span;
};

struct MirBlock {
    std::uint32_t id = 0;
    std::vector<MirInst> instructions;
    MirTerminator terminator;
    std::vector<std::uint32_t> predecessors;
};

enum class ReturnLifetime : std::uint8_t { None, Static, Parameter };

struct MirFunction {
    std::string name;
    std::string file;
    std::vector<std::uint32_t> parameters;
    sema::TypeKind result = sema::TypeKind::Unit;
    // M6 return contract for reference results.
    bool result_is_reference = false;
    bool result_mutable_reference = false;
    bool result_fat_reference = false;
    ReturnLifetime return_lifetime = ReturnLifetime::None;
    std::uint32_t return_lifetime_parameter = kNoValue;
    std::vector<MirLocal> locals;
    std::vector<MirBlock> blocks;
    std::uint32_t entry = 0;
    bool drops_elaborated = false;
    frontend::Span span;
    bool is_extern = false;
    bool is_c_abi = false;
    bool is_unsafe = false;
    bool is_declaration = false;
    std::string link_name;
};

struct MirProgram {
    std::vector<MirFunction> functions;
};

[[nodiscard]] MirProgram lower(const sema::HirProgram& program);
void verifyInitialization(const MirProgram& program);

} // namespace langc::mir
