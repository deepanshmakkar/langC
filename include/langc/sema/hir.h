#pragma once

#include "langc/frontend/source.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace langc::sema {

enum class TypeKind : std::uint8_t {
    I8,
    I16,
    I32,
    I64,
    Isize,
    U8,
    U16,
    U32,
    U64,
    Usize,
    F32,
    F64,
    Bool,
    Unit,
    Never,
    Error
};

inline constexpr std::uint32_t kNoTypeId = 0xFFFFFFFFU;

[[nodiscard]] const char* typeName(TypeKind type) noexcept;

struct HirExpr;
struct HirBlock;

struct HirStmt {
    enum class Kind : std::uint8_t { Let, Assign, Return, ExprStmt, Break, Continue };
    Kind kind = Kind::ExprStmt;
    frontend::Span span;
    std::size_t local = 0;
    TypeKind type = TypeKind::Unit;
    bool mutable_binding = false;
    std::string name;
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
        Float,
        Bool,
        Unit,
        Local,
        Unary,
        Binary,
        Call,
        If,
        While,
        For,
        Block,
        Cast,
        // Runtime trap with no value (array bounds); lowers to an unreachable terminator.
        Trap,
    };
    enum class UnaryOp : std::uint8_t { Negate, BoolNot, BitNot };
    enum class BinaryOp : std::uint8_t {
        Add,
        Subtract,
        Multiply,
        Divide,
        Remainder,
        BitAnd,
        BitOr,
        BitXor,
        Shl,
        Shr,
        LogicalAnd,
        LogicalOr,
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
    std::int64_t integer = 0;
    double floating = 0;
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
    std::unique_ptr<HirBlock> while_body;
    std::unique_ptr<HirStmt> for_init;
    std::unique_ptr<HirStmt> for_step;
    std::unique_ptr<HirBlock> for_body;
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
    bool is_extern = false;
    bool is_c_abi = false;
    bool is_unsafe = false;
    bool is_declaration = false;
    bool is_test = false;
    std::string link_name;
};

struct HirProgram {
    std::vector<HirFunction> functions;
};

} // namespace langc::sema
