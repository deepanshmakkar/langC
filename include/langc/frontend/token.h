#pragma once

#include "langc/frontend/source.h"

#include <cstdint>
#include <string_view>

namespace langc::frontend {

enum class TokenKind : std::uint8_t {
    EndOfFile,
    Identifier,
    Lifetime,
    Integer,
    Float,
    Char,
    String,

    KwModule,
    KwUse,
    KwAs,
    KwPub,
    KwExtern,
    KwUnsafe,
    KwFn,
    KwStruct,
    KwEnum,
    KwTrait,
    KwImpl,
    KwConst,
    KwLet,
    KwVar,
    KwMut,
    KwSelf,
    KwReturn,
    KwBreak,
    KwContinue,
    KwWhile,
    KwFor,
    KwIf,
    KwElse,
    KwMatch,
    KwLoop,
    KwMove,
    KwTrue,
    KwFalse,
    KwNull,
    KwSelfType,

    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Comma,
    Semicolon,
    Colon,
    ColonColon,
    Dot,
    Arrow,
    FatArrow,
    Assign,
    EqEq,
    NotEq,
    Lt,
    Le,
    Gt,
    Ge,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Bang,
    Tilde,
    Amp,
    AmpAmp,
    Pipe,
    PipePipe,
    Caret,
    Shl,
    Shr,
    Hash,
};

enum class TriviaKind : std::uint8_t { whitespace, line_comment, block_comment };

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    Span span;
    std::string_view text;
};

struct Trivia {
    TriviaKind kind = TriviaKind::whitespace;
    Span span;
};

[[nodiscard]] std::string_view tokenKindName(TokenKind kind) noexcept;
[[nodiscard]] bool isKeyword(TokenKind kind) noexcept;

} // namespace langc::frontend
