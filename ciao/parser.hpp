#pragma once
// Recursive-descent parser for the toy SQL subset (day 2 grammar).
// The parser is used by implementation B (full tree) and by the CLI to validate queries.
#include "lexer.hpp"
#include <memory>
#include <string>
#include <vector>

namespace ciao {

struct Node {
    std::string kind;              // Statement, Select, Insert, ..., Literal, Ident, Keyword, Op
    std::string text;             // terminal text (empty for nonterminals)
    size_t begin = 0;             // first char offset covered
    size_t end = 0;               // one past last char offset covered
    TokType tokType = TokType::Eof;
    bool value = false;           // true iff this node is one of the six closed value forms
    std::vector<std::unique_ptr<Node>> children;
};

struct ParseResult {
    bool ok = false;
    std::string error;
    size_t errorPos = 0;
    std::unique_ptr<Node> root;
};

// Parse a token stream produced by lex().
ParseResult parse(const std::vector<Token>& tokens);

// Helper: is the given token type a value token?
bool isValueToken(TokType type);

} // namespace ciao
