#pragma once

#include "langc/frontend/source.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace langc::frontend {

inline constexpr std::uint32_t kNoAggregate = 0xFFFFFFFFU;

struct Type {
    enum class Kind : std::uint8_t {
        I8,
        I16,
        I32,
        I64,
        U8,
        U16,
        U32,
        U64,
        Isize,
        Usize,
        F32,
        F64,
        Bool,
        Unit,
        // A declared `struct`/`enum` name; sema resolves it against `Program::aggregates`.
        Named,
        // Fixed array `[T; N]` (`is_slice` records the deferred `[T]` form).
        Array,
        Error
    };
    Type() = default;
    Type(const Kind kind_value, const Span span_value) noexcept
        : kind(kind_value), span(span_value) {}
    Type(const Kind kind_value, const Span span_value, std::string name_value) noexcept
        : kind(kind_value), span(span_value), name(std::move(name_value)) {}

    Kind kind = Kind::Error;
    Span span;
    // Name of the declared aggregate for `Named`; sema fills the resolved type id.
    std::string name;
    std::uint32_t type_id = kNoAggregate;
    // Element type and length for `Array`.
    std::shared_ptr<Type> element;
    std::uint64_t array_length = 0;
    bool is_slice = false;
};

struct Expr;
struct Block;
struct Stmt;

struct FieldInit {
    std::string name;
    std::unique_ptr<Expr> value;
    Span span;
};

// M18 pattern subset: wildcard, `bool`/integer literals, and one enum variant with an
// optional payload binding. Anything richer stays unsupported.
struct Pattern {
    enum class Kind : std::uint8_t { Wildcard, BoolLiteral, IntegerLiteral, Variant };
    Kind kind = Kind::Wildcard;
    bool bool_value = false;
    std::string integer_text;
    std::string variant;
    std::uint32_t variant_index = kNoAggregate;
    std::string binding;
    bool has_binding = false;
    Span span;
};

struct MatchArm {
    Pattern pattern;
    std::unique_ptr<Expr> value;
    Span span;
};

struct Stmt {
    enum class Kind : std::uint8_t { Let, Assign, Return, ExprStmt, Break, Continue, Error };
    Kind kind = Kind::Error;
    Span span;
    std::string name;
    Type type;
    bool has_type = false;
    bool mutable_binding = false;
    std::unique_ptr<Expr> expr;
    // Assignment target when it is a field place such as `point.x`.
    std::unique_ptr<Expr> place;
};

struct Block {
    Span span;
    std::vector<Stmt> statements;
    std::unique_ptr<Expr> tail;
};

struct Expr {
    Expr() = default;
    Expr(const Expr&) = delete;
    Expr& operator=(const Expr&) = delete;
    Expr(Expr&&) noexcept = default;
    Expr& operator=(Expr&&) noexcept = default;
    ~Expr();

    enum class Kind : std::uint8_t {
        Integer,
        Float,
        Bool,
        Name,
        Unit,
        Unary,
        Binary,
        Call,
        If,
        While,
        For,
        Block,
        Cast,
        Unsafe,
        StructLiteral,
        Field,
        Match,
        ArrayLiteral,
        Index,
        Error,
    };
    enum class UnaryOp : std::uint8_t { Negate, BoolNot, BitNot, Unsupported };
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
        BitAnd,
        BitOr,
        BitXor,
        Shl,
        Shr,
        LogicalAnd,
        LogicalOr,
    };

    Kind kind = Kind::Error;
    Span span;
    std::string text;
    std::string suffix;
    bool bool_value = false;
    UnaryOp unary_op = UnaryOp::Unsupported;
    BinaryOp binary_op = BinaryOp::Add;
    std::unique_ptr<Expr> operand;
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
    std::string callee;
    std::vector<std::unique_ptr<Expr>> arguments;
    std::unique_ptr<Expr> condition;
    std::unique_ptr<Block> then_block;
    std::unique_ptr<Block> else_block;
    std::unique_ptr<Block> while_body;
    std::unique_ptr<Stmt> for_init;
    std::unique_ptr<Stmt> for_step;
    std::unique_ptr<Block> for_body;
    std::unique_ptr<Expr> else_if;
    std::unique_ptr<Block> block;
    Type cast_type;
    // Aggregate construction, field access and `match`. Enum variants reuse `Name`/`Call`
    // with a `Enum::Variant` path resolved by sema.
    std::string aggregate_name;
    std::uint32_t type_id = kNoAggregate;
    std::vector<FieldInit> field_inits;
    std::unique_ptr<Expr> base;
    std::string field_name;
    std::unique_ptr<Expr> scrutinee;
    std::vector<MatchArm> match_arms;
    // Array literal elements (list form) or the repeated value plus count (repeat form).
    std::vector<std::unique_ptr<Expr>> elements;
    std::unique_ptr<Expr> repeat_value;
    bool is_repeat = false;
    std::uint64_t repeat_count = 0;
    // Index expression for `Index` (base reuses `base`).
    std::unique_ptr<Expr> index;
};

struct Parameter {
    std::string name;
    Type type;
    Span span;
};

struct Use {
    std::vector<std::string> path;
    std::string alias;
    Span span;
};

struct Function {
    std::string name;
    std::vector<Parameter> parameters;
    Type result;
    Block body;
    Span span;
    std::string file;
    std::string module_path;
    bool is_public = false;
    bool is_extern = false;
    bool is_c_abi = false;
    bool is_unsafe = false;
    bool is_declaration = false;
    bool is_test = false;
    std::string link_name;
};

struct Const {
    std::string name;
    Type type;
    std::unique_ptr<Expr> value;
    Span span;
    bool is_public = false;
    std::string file;
    std::string module_path;
};

struct FieldDecl {
    std::string name;
    Type type;
    bool has_type = true;
    Span span;
};

// A struct declaration lists fields in order; an enum lists variants in order, where a
// variant may carry one payload type (`has_type`).
struct AggregateDecl {
    enum class Kind : std::uint8_t { Struct, Enum };
    Kind kind = Kind::Struct;
    std::string name;
    std::vector<FieldDecl> fields;
    std::uint32_t type_id = kNoAggregate;
    Span span;
    bool is_public = false;
    std::string module_path;
};

struct Program {
    std::vector<std::string> module_path;
    std::vector<Use> uses;
    std::vector<Function> functions;
    std::vector<Const> constants;
    std::vector<AggregateDecl> aggregates;
    std::unordered_map<std::string, std::uint32_t> aggregate_ids;
    std::string root_module;
    std::string file;
};

} // namespace langc::frontend
