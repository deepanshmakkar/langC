#pragma once

#include "langc/frontend/source.h"

#include <memory>
#include <string>
#include <vector>

namespace langc::frontend {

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
        Error
    };
    Kind kind = Kind::Error;
    Span span;
};

struct Expr;
struct Block;

struct Stmt {
    enum class Kind : std::uint8_t { Let, Assign, Return, ExprStmt, Break, Continue, Error };
    Kind kind = Kind::Error;
    Span span;
    std::string name;
    Type type;
    bool has_type = false;
    bool mutable_binding = false;
    std::unique_ptr<Expr> expr;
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

struct Program {
    std::vector<std::string> module_path;
    std::vector<Use> uses;
    std::vector<Function> functions;
    std::vector<Const> constants;
    std::string file;
};

} // namespace langc::frontend
