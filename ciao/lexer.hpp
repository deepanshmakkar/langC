#pragma once
// Hand-written SQL lexer. Every token records its half-open character range [begin, end)
// into the original output string, so taint positions are never lost.
#include "tainted_string.hpp"
#include <string>
#include <vector>

namespace ciao {

enum class TokType {
    Whitespace,
    Comment,
    String,
    Int,
    Float,
    Ident,
    Keyword,
    Op,
    LParen,
    RParen,
    Comma,
    Semicolon,
    Invalid,
    Eof
};

struct Token {
    TokType type;
    std::string text;
    size_t begin = 0; // inclusive char offset
    size_t end = 0;   // exclusive char offset
    bool tainted = false;
    bool prefixTainted = false; // only some characters of the token are tainted
    bool suffixTainted = false;
    int taintedCount = 0;
};

bool isKeyword(const std::string& upper);
std::vector<Token> lex(const TaintedString& out);

} // namespace ciao
