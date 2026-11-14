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

struct SsaInst {
    enum class Kind : std::uint8_t { ConstInt, ConstBool, Unary, Binary, Call, Cast };
    Kind kind = Kind::ConstInt;
    std::uint32_t dest = kNoValue;
    sema::TypeKind type = sema::TypeKind::Unit;
    std::int32_t integer = 0;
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

struct SsaFunction {
    std::string name;
    std::vector<std::uint32_t> parameters;
    sema::TypeKind result = sema::TypeKind::Unit;
    std::vector<sema::TypeKind> values;
    std::vector<SsaBlock> blocks;
    std::uint32_t entry = 0;
};

struct SsaProgram {
    std::vector<SsaFunction> functions;
};

[[nodiscard]] SsaProgram build(const mir::MirProgram& program);
void verify(const SsaProgram& program);

} // namespace langc::ssa
