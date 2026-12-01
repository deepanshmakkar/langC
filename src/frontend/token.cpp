#include "langc/frontend/token.h"

namespace langc::frontend {

std::string_view tokenKindName(const TokenKind kind) noexcept {
    switch (kind) {
    case TokenKind::EndOfFile:
        return "end of file";
    case TokenKind::Identifier:
        return "identifier";
    case TokenKind::Lifetime:
        return "lifetime";
    case TokenKind::Integer:
        return "integer literal";
    case TokenKind::Float:
        return "float literal";
    case TokenKind::Char:
        return "character literal";
    case TokenKind::String:
        return "string literal";
    case TokenKind::KwModule:
        return "module";
    case TokenKind::KwUse:
        return "use";
    case TokenKind::KwAs:
        return "as";
    case TokenKind::KwPub:
        return "pub";
    case TokenKind::KwExtern:
        return "extern";
    case TokenKind::KwUnsafe:
        return "unsafe";
    case TokenKind::KwFn:
        return "fn";
    case TokenKind::KwStruct:
        return "struct";
    case TokenKind::KwEnum:
        return "enum";
    case TokenKind::KwTrait:
        return "trait";
    case TokenKind::KwImpl:
        return "impl";
    case TokenKind::KwConst:
        return "const";
    case TokenKind::KwLet:
        return "let";
    case TokenKind::KwVar:
        return "var";
    case TokenKind::KwMut:
        return "mut";
    case TokenKind::KwSelf:
        return "self";
    case TokenKind::KwReturn:
        return "return";
    case TokenKind::KwBreak:
        return "break";
    case TokenKind::KwContinue:
        return "continue";
    case TokenKind::KwWhile:
        return "while";
    case TokenKind::KwFor:
        return "for";
    case TokenKind::KwIf:
        return "if";
    case TokenKind::KwElse:
        return "else";
    case TokenKind::KwMatch:
        return "match";
    case TokenKind::KwLoop:
        return "loop";
    case TokenKind::KwMove:
        return "move";
    case TokenKind::KwTrue:
        return "true";
    case TokenKind::KwFalse:
        return "false";
    case TokenKind::KwNull:
        return "null";
    case TokenKind::KwSelfType:
        return "Self";
    case TokenKind::LParen:
        return "(";
    case TokenKind::RParen:
        return ")";
    case TokenKind::LBrace:
        return "{";
    case TokenKind::RBrace:
        return "}";
    case TokenKind::LBracket:
        return "[";
    case TokenKind::RBracket:
        return "]";
    case TokenKind::Comma:
        return ",";
    case TokenKind::Semicolon:
        return ";";
    case TokenKind::Colon:
        return ":";
    case TokenKind::ColonColon:
        return "::";
    case TokenKind::Dot:
        return ".";
    case TokenKind::Arrow:
        return "->";
    case TokenKind::FatArrow:
        return "=>";
    case TokenKind::Assign:
        return "=";
    case TokenKind::EqEq:
        return "==";
    case TokenKind::NotEq:
        return "!=";
    case TokenKind::Lt:
        return "<";
    case TokenKind::Le:
        return "<=";
    case TokenKind::Gt:
        return ">";
    case TokenKind::Ge:
        return ">=";
    case TokenKind::Plus:
        return "+";
    case TokenKind::Minus:
        return "-";
    case TokenKind::Star:
        return "*";
    case TokenKind::Slash:
        return "/";
    case TokenKind::Percent:
        return "%";
    case TokenKind::Bang:
        return "!";
    case TokenKind::Tilde:
        return "~";
    case TokenKind::Amp:
        return "&";
    case TokenKind::AmpAmp:
        return "&&";
    case TokenKind::Pipe:
        return "|";
    case TokenKind::PipePipe:
        return "||";
    case TokenKind::Caret:
        return "^";
    case TokenKind::Shl:
        return "<<";
    case TokenKind::Shr:
        return ">>";
    case TokenKind::Hash:
        return "#";
    }
    return "unknown";
}

bool isKeyword(const TokenKind kind) noexcept {
    return kind >= TokenKind::KwModule && kind <= TokenKind::KwSelfType;
}

} // namespace langc::frontend
