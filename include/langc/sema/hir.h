#pragma once

#include "langc/frontend/source.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace langc::sema {

enum class TypeKind : std::uint8_t { I32, Bool, Unit, Never, Error };

[[nodiscard]] const char* typeName(TypeKind type) noexcept;

struct HirExpr;
struct HirBlock;

struct HirStmt {
    enum class Kind : std::uint8_t { Let, Return, ExprStmt };
    Kind kind = Kind::ExprStmt;
    frontend::Span span;
    std::size_t local = 0;
    TypeKind type = TypeKind::Unit;
    std::unique_ptr<HirExpr> expr;
};

struct HirBlock {
    frontend::Span span;
    std::vector<HirStmt> statements;
    std::unique_ptr<HirExpr> tail;
    TypeKind type = TypeKind::Unit;
};

struct HirExpr {
    HirExpr() = default;
    HirExpr(const HirExpr&) = delete;
    HirExpr& operator=(const HirExpr&) = delete;
    HirExpr(HirExpr&&) noexcept = default;
    HirExpr& operator=(HirExpr&&) noexcept = default;
    ~HirExpr();

    enum class Kind : std::uint8_t {
        Integer,
        Bool,
        Unit,
        Local,
        Unary,
        Binary,
        Call,
        If,
        Block,
        Cast,
    };
    enum class UnaryOp : std::uint8_t { Negate };
    enum class BinaryOp : std::uint8_t {
        Add,
        Subtract,
        Multiply,
        Divide,
        Remainder,
        Equal,
        NotEqual,
        Less,
        LessEqual,
        Greater,
        GreaterEqual,
    };

    Kind kind = Kind::Unit;
    TypeKind type = TypeKind::Unit;
    frontend::Span span;
    std::int32_t integer = 0;
    bool bool_value = false;
    std::size_t local = 0;
    UnaryOp unary_op = UnaryOp::Negate;
    BinaryOp binary_op = BinaryOp::Add;
    std::unique_ptr<HirExpr> operand;
    std::unique_ptr<HirExpr> lhs;
    std::unique_ptr<HirExpr> rhs;
    std::string callee;
    std::size_t function_index = 0;
    std::vector<std::unique_ptr<HirExpr>> arguments;
    std::unique_ptr<HirExpr> condition;
    std::unique_ptr<HirBlock> then_block;
    std::unique_ptr<HirBlock> else_block;
    std::unique_ptr<HirBlock> block;
    TypeKind cast_target = TypeKind::Error;
};

struct HirParameter {
    std::string name;
    TypeKind type = TypeKind::I32;
    frontend::Span span;
};

struct HirFunction {
    std::string name;
    std::string file;
    std::vector<HirParameter> parameters;
    TypeKind result = TypeKind::Unit;
    HirBlock body;
    std::size_t local_count = 0;
    frontend::Span span;
};

struct HirProgram {
    std::vector<HirFunction> functions;
};

} // namespace langc::sema
