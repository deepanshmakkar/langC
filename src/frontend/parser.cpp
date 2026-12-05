#include "langc/frontend/parser.h"

#include "langc/frontend/limits.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace langc::frontend {
namespace {

std::unique_ptr<Expr> makeExpr(const Expr::Kind kind, const Span span) {
    auto expression = std::make_unique<Expr>();
    expression->kind = kind;
    expression->span = span;
    return expression;
}

std::unique_ptr<Expr> makeError(const Span span) {
    return makeExpr(Expr::Kind::Error, span);
}

[[nodiscard]] bool isBlockLike(const Expr& expression) {
    switch (expression.kind) {
    case Expr::Kind::If:
    case Expr::Kind::While:
    case Expr::Kind::For:
    case Expr::Kind::Block:
    case Expr::Kind::Unsafe:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] bool isReservedName(const std::string_view name) {
    constexpr std::string_view names[] = {
        "Self", "unit", "never", "bool", "i8",    "i16",   "i32",    "i64",
        "u8",   "u16",  "u32",   "u64",  "isize", "usize", "f32",    "f64",
        "char", "str",  "Copy",  "Drop", "Fn",    "FnMut", "FnOnce",
    };
    for (const std::string_view reserved : names) {
        if (name == reserved) {
            return true;
        }
    }
    return false;
}

} // namespace

Parser::Parser(const std::vector<Token>& tokens, std::string file, DiagnosticSink& diagnostics)
    : tokens_(tokens), file_(std::move(file)), diagnostics_(diagnostics) {}

const Token& Parser::current() const noexcept {
    if (position_ >= tokens_.size()) {
        return tokens_.back();
    }
    return tokens_[position_];
}

const Token& Parser::previous() const noexcept {
    if (position_ == 0) {
        return tokens_.front();
    }
    return tokens_[position_ - 1];
}

bool Parser::at(const TokenKind kind) const noexcept {
    return current().kind == kind;
}

bool Parser::atEnd() const noexcept {
    return current().kind == TokenKind::EndOfFile;
}

bool Parser::match(const TokenKind kind) noexcept {
    if (!at(kind)) {
        return false;
    }
    if (!atEnd()) {
        ++position_;
    }
    return true;
}

const Token& Parser::advance() noexcept {
    const Token& token = current();
    if (!atEnd()) {
        ++position_;
    }
    return token;
}

bool Parser::expect(const TokenKind kind, const std::string_view expected) {
    if (aborted_) {
        return false;
    }
    if (match(kind)) {
        return true;
    }
    error("E0101", current(), "expected " + std::string(expected));
    return false;
}

bool Parser::enterNesting() {
    if (nesting_ >= kMaxParserNesting) {
        if (!nesting_reported_) {
            error("E0103", current(), "parser nesting limited to 512 levels");
            nesting_reported_ = true;
        }
        aborted_ = true;
        return false;
    }
    ++nesting_;
    return true;
}

void Parser::leaveNesting() noexcept {
    if (nesting_ > 0) {
        --nesting_;
    }
}

void Parser::error(const std::string_view code, const Token& token, std::string message) {
    if (aborted_) {
        return;
    }
    Diagnostic diagnostic;
    diagnostic.file = file_;
    diagnostic.severity = Severity::error;
    diagnostic.code = std::string(code);
    diagnostic.message = std::move(message);
    diagnostic.primary = token.span;
    diagnostics_.add(std::move(diagnostic));
}

void Parser::unsupported(const Token& token, const std::string_view what) {
    error("E0701", token, "unsupported in this MVP: " + std::string(what));
}

std::string Parser::describe(const Token& token) const {
    if (token.kind == TokenKind::EndOfFile) {
        return "end of file";
    }
    if (!token.text.empty()) {
        return "`" + std::string(token.text) + "`";
    }
    return std::string(tokenKindName(token.kind));
}

void Parser::skipToSemicolon() {
    int braces = 0;
    while (!atEnd()) {
        if (at(TokenKind::LBrace)) {
            ++braces;
            advance();
            continue;
        }
        if (at(TokenKind::RBrace)) {
            if (braces > 0) {
                --braces;
                advance();
                continue;
            }
            return;
        }
        if (at(TokenKind::Semicolon) && braces == 0) {
            advance();
            return;
        }
        advance();
    }
}

void Parser::skipBalancedItem() {
    int braces = 0;
    while (!atEnd()) {
        if (at(TokenKind::LBrace)) {
            ++braces;
            advance();
            continue;
        }
        if (at(TokenKind::RBrace)) {
            if (braces > 0) {
                --braces;
                advance();
                if (braces == 0) {
                    return;
                }
                continue;
            }
            advance();
            return;
        }
        if (at(TokenKind::Semicolon) && braces == 0) {
            advance();
            return;
        }
        advance();
    }
}

void Parser::skipBalanced(const TokenKind open, const TokenKind close) {
    int depth = 0;
    while (!atEnd()) {
        if (at(open)) {
            ++depth;
            advance();
            continue;
        }
        if (at(close)) {
            advance();
            if (depth == 0) {
                return;
            }
            --depth;
            if (depth == 0) {
                return;
            }
            continue;
        }
        advance();
    }
}

void Parser::skipAttribute() {
    if (!at(TokenKind::Hash)) {
        return;
    }
    advance();
    if (at(TokenKind::LBracket)) {
        skipBalanced(TokenKind::LBracket, TokenKind::RBracket);
    }
}

void Parser::skipStatement() {
    if (at(TokenKind::KwWhile)) {
        advance();
        int braces = 0;
        while (!atEnd()) {
            if (at(TokenKind::LBrace)) {
                ++braces;
                advance();
                continue;
            }
            if (at(TokenKind::RBrace)) {
                if (braces > 0) {
                    --braces;
                    advance();
                    if (braces == 0) {
                        return;
                    }
                    continue;
                }
                return;
            }
            if (at(TokenKind::Semicolon) && braces == 0) {
                advance();
                return;
            }
            advance();
        }
        return;
    }
    skipToSemicolon();
}

void Parser::synchronizeTopLevel() {
    int braces = 0;
    while (!atEnd()) {
        if (braces == 0 && at(TokenKind::KwFn)) {
            return;
        }
        if (at(TokenKind::LBrace)) {
            ++braces;
            advance();
            continue;
        }
        if (at(TokenKind::RBrace)) {
            if (braces > 0) {
                --braces;
            }
            advance();
            continue;
        }
        advance();
    }
}

void Parser::synchronizeStatement() {
    int braces = 0;
    while (!atEnd()) {
        if (at(TokenKind::RBrace)) {
            if (braces == 0) {
                return;
            }
            --braces;
            advance();
            continue;
        }
        if (at(TokenKind::LBrace)) {
            ++braces;
            advance();
            continue;
        }
        if (at(TokenKind::Semicolon) && braces == 0) {
            advance();
            return;
        }
        advance();
    }
}

std::vector<std::string> Parser::parsePath() {
    std::vector<std::string> path;
    if (!at(TokenKind::Identifier)) {
        return path;
    }
    path.emplace_back(current().text);
    advance();
    while (at(TokenKind::ColonColon)) {
        advance();
        if (!at(TokenKind::Identifier)) {
            error("E0101", current(), "expected a path segment");
            break;
        }
        path.emplace_back(current().text);
        advance();
    }
    return path;
}

bool Parser::parseModuleHeader() {
    if (!at(TokenKind::KwModule)) {
        return false;
    }
    advance();
    std::vector<std::string> path = parsePath();
    if (path.empty()) {
        error("E0101", current(), "expected a module path");
        skipToSemicolon();
        return true;
    }
    for (const std::string& segment : path) {
        if (isReservedName(segment)) {
            error("E0101", current(), "reserved name cannot be a module segment");
        }
    }
    module_path_ = std::move(path);
    expect(TokenKind::Semicolon, "';'");
    return true;
}

bool Parser::parseUse() {
    if (!at(TokenKind::KwUse)) {
        return false;
    }
    const Token start = current();
    advance();
    Use use;
    use.path = parsePath();
    if (use.path.size() < 2) {
        error("E0201", start, "`use` must name a module path and one item");
        skipToSemicolon();
        return true;
    }
    if (match(TokenKind::KwAs)) {
        if (!at(TokenKind::Identifier)) {
            error("E0101", current(), "expected an import alias");
        } else {
            if (isReservedName(current().text)) {
                error("E0101", current(), "reserved name cannot be an import alias");
            }
            use.alias = std::string(current().text);
            advance();
        }
    }
    use.span = Span{start.span.byte_start, previous().span.byte_end};
    expect(TokenKind::Semicolon, "';'");
    uses_.push_back(std::move(use));
    return true;
}

Program Parser::parse() {
    Program program;
    parseModuleHeader();
    bool seen_item = false;
    while (!atEnd() && !aborted_) {
        if (at(TokenKind::KwUse)) {
            if (seen_item) {
                error("E0101", current(), "`use` declarations must appear before items");
                break;
            }
            parseUse();
            continue;
        }
        seen_item = true;
        std::vector<std::string> attributes;
        if (at(TokenKind::Hash)) {
            attributes = parseAttributes();
            if (aborted_) {
                continue;
            }
        }
        const bool is_test_attribute =
            std::find(attributes.begin(), attributes.end(), "test") != attributes.end();
        if (at(TokenKind::KwPub)) {
            advance();
            const bool unsafe_fn = match(TokenKind::KwUnsafe);
            if (at(TokenKind::KwFn)) {
                auto function = parseFunction(true, false, false, unsafe_fn, false, is_test_attribute);
                if (function != nullptr) {
                    program.functions.push_back(std::move(*function));
                }
                continue;
            }
            if (!unsafe_fn && at(TokenKind::KwConst)) {
                auto constant = parseConst(true);
                if (constant != nullptr) {
                    program.constants.push_back(std::move(*constant));
                }
                continue;
            }
            unsupported(current(), "this public item");
            skipBalancedItem();
            continue;
        }
        if (at(TokenKind::KwUnsafe)) {
            advance();
            if (at(TokenKind::KwFn)) {
                auto function = parseFunction(false, false, false, true, false, is_test_attribute);
                if (function != nullptr) {
                    program.functions.push_back(std::move(*function));
                }
                continue;
            }
            unsupported(current(), "this unsafe item");
            skipBalancedItem();
            continue;
        }
        if (at(TokenKind::KwExtern)) {
            if (is_test_attribute) {
                unsupported(current(), "`#[test]` on an extern function");
                skipBalancedItem();
                continue;
            }
            auto functions = parseExtern();
            for (auto& function : functions) {
                program.functions.push_back(std::move(*function));
            }
            continue;
        }
        if (at(TokenKind::KwFn)) {
            auto function = parseFunction(false, false, false, false, false, is_test_attribute);
            if (function != nullptr) {
                program.functions.push_back(std::move(*function));
            }
            continue;
        }
        if (at(TokenKind::KwConst)) {
            auto constant = parseConst(false);
            if (constant != nullptr) {
                program.constants.push_back(std::move(*constant));
            }
            continue;
        }
        if (!attributes.empty()) {
            unsupported(current(), "attribute on this item");
            skipBalancedItem();
            continue;
        }
        if (at(TokenKind::Hash)) {
            unsupported(current(), "attributes");
            skipAttribute();
            skipBalancedItem();
            continue;
        }
        if (at(TokenKind::KwStruct) || at(TokenKind::KwEnum) || at(TokenKind::KwTrait) ||
            at(TokenKind::KwImpl)) {
            unsupported(current(), "this top-level item");
            skipBalancedItem();
            continue;
        }
        if (at(TokenKind::KwModule) || at(TokenKind::KwUse)) {
            unsupported(current(), "this top-level item");
            skipToSemicolon();
            continue;
        }
        error("E0101", current(), "expected a function definition");
        advance();
        synchronizeTopLevel();
    }
    program.module_path = module_path_;
    program.uses = uses_;
    program.file = file_;
    return program;
}

std::unique_ptr<Const> Parser::parseConst(const bool is_public) {
    const Token start = current();
    advance();
    if (!at(TokenKind::Identifier)) {
        error("E0101", current(), "expected a constant name");
        skipToSemicolon();
        return nullptr;
    }
    const std::string name(current().text);
    advance();
    expect(TokenKind::Colon, "':'");
    const Type type = parseType(false);
    expect(TokenKind::Assign, "'='");
    auto value = parseExpression();
    expect(TokenKind::Semicolon, "';'");
    auto constant = std::make_unique<Const>();
    constant->name = name;
    constant->type = type;
    constant->value = std::move(value);
    constant->span = Span{start.span.byte_start, previous().span.byte_end};
    constant->is_public = is_public;
    return constant;
}

std::vector<std::string> Parser::parseAttributes() {
    std::vector<std::string> attributes;
    while (at(TokenKind::Hash)) {
        const Token start = advance();
        if (!expect(TokenKind::LBracket, "'['")) {
            return attributes;
        }
        std::string name;
        if (at(TokenKind::Identifier)) {
            name = std::string(current().text);
            advance();
        }
        if (!expect(TokenKind::RBracket, "']'")) {
            return attributes;
        }
        if (name != "test") {
            error("E0701", start, "unsupported attribute `" + name + "`");
            attributes.push_back(std::move(name));
            continue;
        }
        attributes.push_back(std::move(name));
    }
    return attributes;
}

std::vector<std::unique_ptr<Function>> Parser::parseExtern() {
    advance();
    if (!at(TokenKind::String)) {
        unsupported(current(), "extern without a C ABI string");
        skipBalancedItem();
        return {};
    }
    const Token abi = advance();
    const std::string_view text = abi.text;
    if (text.size() < 2 || text.substr(1, text.size() - 2) != "C") {
        unsupported(abi, "non-C extern ABI");
        skipBalancedItem();
        return {};
    }
    std::vector<std::unique_ptr<Function>> functions;
    if (match(TokenKind::LBrace)) {
        while (!atEnd() && !at(TokenKind::RBrace) && !aborted_) {
            const bool is_public = match(TokenKind::KwPub);
            const bool is_unsafe = match(TokenKind::KwUnsafe);
            if (!at(TokenKind::KwFn)) {
                error("E0101", current(), "expected `fn` in an extern block");
                skipToSemicolon();
                continue;
            }
            auto function = parseFunction(is_public, true, true, is_unsafe, true);
            if (function != nullptr) {
                functions.push_back(std::move(function));
            }
        }
        expect(TokenKind::RBrace, "'}'");
        return functions;
    }
    const bool is_public = match(TokenKind::KwPub);
    const bool is_unsafe = match(TokenKind::KwUnsafe);
    if (!at(TokenKind::KwFn)) {
        error("E0101", current(), "expected `fn` after `extern \"C\"`");
        skipToSemicolon();
        return functions;
    }
    auto function = parseFunction(is_public, true, true, is_unsafe, true);
    if (function != nullptr) {
        functions.push_back(std::move(function));
    }
    return functions;
}

std::unique_ptr<Function> Parser::parseFunction(const bool is_public, const bool is_extern,
                                                const bool is_c_abi, const bool is_unsafe,
                                                const bool is_declaration, const bool is_test) {
    const Token function_token = current();
    advance();
    if (!at(TokenKind::Identifier)) {
        error("E0101", current(), "expected a function name");
        synchronizeTopLevel();
        return nullptr;
    }
    std::string name(current().text);
    if (isReservedName(name)) {
        error("E0101", current(), "reserved name `" + name + "` cannot be declared");
        skipBalancedItem();
        return nullptr;
    }
    advance();
    if (at(TokenKind::Lt)) {
        unsupported(current(), "generic functions");
        skipBalancedItem();
        return nullptr;
    }
    if (!expect(TokenKind::LParen, "'('")) {
        synchronizeTopLevel();
        return nullptr;
    }

    std::vector<Parameter> parameters;
    if (!at(TokenKind::RParen)) {
        while (!atEnd() && !aborted_) {
            auto parameter = parseParameter();
            if (parameter != nullptr) {
                parameters.push_back(std::move(*parameter));
            }
            if (match(TokenKind::Comma)) {
                if (at(TokenKind::RParen)) {
                    break;
                }
                continue;
            }
            break;
        }
    }
    if (!expect(TokenKind::RParen, "')'")) {
        synchronizeTopLevel();
        return nullptr;
    }

    Type result;
    if (match(TokenKind::Arrow)) {
        result = parseType(true);
    } else {
        unsupported(current(), "functions without an explicit result type");
        result.kind = Type::Kind::Error;
        result.span = current().span;
    }

    if (is_declaration) {
        if (!expect(TokenKind::Semicolon, "';'")) {
            synchronizeTopLevel();
            return nullptr;
        }
        auto function = std::make_unique<Function>();
        function->name = name;
        function->parameters = std::move(parameters);
        function->result = result;
        function->span = Span{function_token.span.byte_start, previous().span.byte_end};
        function->file = file_;
        function->is_public = is_public;
        function->is_extern = is_extern;
        function->is_c_abi = is_c_abi;
        function->is_unsafe = is_unsafe;
        function->is_declaration = true;
        function->is_test = is_test;
        function->link_name = name;
        return function;
    }

    auto body = parseBlock();
    const Span span{function_token.span.byte_start, body->span.byte_end};
    auto function = std::make_unique<Function>();
    function->name = std::move(name);
    function->parameters = std::move(parameters);
    function->result = result;
    function->body = std::move(*body);
    function->span = span;
    function->file = file_;
    function->is_public = is_public;
    function->is_extern = is_extern;
    function->is_c_abi = is_c_abi;
    function->is_unsafe = is_unsafe;
    function->is_test = is_test;
    function->link_name = name;
    return function;
}

std::unique_ptr<Parameter> Parser::parseParameter() {
    const Token start = current();
    if (at(TokenKind::KwMut)) {
        unsupported(current(), "mutable parameters");
        advance();
    }
    if (!at(TokenKind::Identifier)) {
        error("E0101", current(), "expected a parameter name");
        return nullptr;
    }
    std::string name(current().text);
    const bool reserved = isReservedName(name);
    advance();
    if (!expect(TokenKind::Colon, "':'")) {
        return nullptr;
    }
    Type type = parseType(false);
    if (reserved) {
        error("E0101", start, "reserved name `" + name + "` cannot be declared");
        return nullptr;
    }
    return std::make_unique<Parameter>(
        Parameter{std::move(name), type, Span{start.span.byte_start, previous().span.byte_end}});
}

Type Parser::parseType(const bool allow_unit, const std::string_view unit_error) {
    while (at(TokenKind::Amp) || at(TokenKind::Star) || at(TokenKind::KwMut)) {
        unsupported(current(), "reference or pointer types");
        advance();
    }
    const Token token = current();
    if (at(TokenKind::Identifier)) {
        advance();
        const std::string_view name = token.text;
        if (name == "i8") {
            return Type{Type::Kind::I8, token.span};
        }
        if (name == "i16") {
            return Type{Type::Kind::I16, token.span};
        }
        if (name == "i32") {
            return Type{Type::Kind::I32, token.span};
        }
        if (name == "i64") {
            return Type{Type::Kind::I64, token.span};
        }
        if (name == "u8") {
            return Type{Type::Kind::U8, token.span};
        }
        if (name == "u16") {
            return Type{Type::Kind::U16, token.span};
        }
        if (name == "u32") {
            return Type{Type::Kind::U32, token.span};
        }
        if (name == "u64") {
            return Type{Type::Kind::U64, token.span};
        }
        if (name == "isize") {
            return Type{Type::Kind::Isize, token.span};
        }
        if (name == "usize") {
            return Type{Type::Kind::Usize, token.span};
        }
        if (name == "f32") {
            return Type{Type::Kind::F32, token.span};
        }
        if (name == "f64") {
            return Type{Type::Kind::F64, token.span};
        }
        if (name == "bool") {
            return Type{Type::Kind::Bool, token.span};
        }
        if (name == "unit") {
            if (!allow_unit) {
                unsupported(token, unit_error);
                return Type{Type::Kind::Error, token.span};
            }
            return Type{Type::Kind::Unit, token.span};
        }
        unsupported(token, "type `" + std::string(name) + "`");
        return Type{Type::Kind::Error, token.span};
    }
    if (at(TokenKind::LParen)) {
        advance();
        if (at(TokenKind::RParen)) {
            advance();
            if (allow_unit) {
                return Type{Type::Kind::Unit,
                            Span{token.span.byte_start, previous().span.byte_end}};
            }
            unsupported(token, unit_error);
            return Type{Type::Kind::Error, token.span};
        }
        unsupported(token, "tuple types");
        skipBalanced(TokenKind::LParen, TokenKind::RParen);
        return Type{Type::Kind::Error, token.span};
    }
    if (at(TokenKind::LBracket)) {
        unsupported(token, "array or slice types");
        skipBalanced(TokenKind::LBracket, TokenKind::RBracket);
        return Type{Type::Kind::Error, token.span};
    }
    if (at(TokenKind::Bang)) {
        unsupported(token, "never type");
        advance();
        return Type{Type::Kind::Error, token.span};
    }
    if (at(TokenKind::KwSelfType) || at(TokenKind::KwSelf)) {
        unsupported(token, "Self types");
        advance();
        return Type{Type::Kind::Error, token.span};
    }
    error("E0101", token, "expected a type");
    return Type{Type::Kind::Error, token.span};
}

std::unique_ptr<Expr> Parser::parseWhile() {
    const Token start = current();
    if (!enterNesting()) {
        return makeError(start.span);
    }
    advance();
    const bool previous_struct_setting = allow_struct_literals_;
    allow_struct_literals_ = false;
    auto condition = parseExpression();
    allow_struct_literals_ = previous_struct_setting;
    if (aborted_) {
        leaveNesting();
        return makeError(start.span);
    }
    auto body = parseBlock();
    if (aborted_) {
        leaveNesting();
        return makeError(start.span);
    }
    auto expression =
        makeExpr(Expr::Kind::While, Span{start.span.byte_start, previous().span.byte_end});
    expression->condition = std::move(condition);
    expression->while_body = std::move(body);
    leaveNesting();
    return expression;
}

std::unique_ptr<Expr> Parser::parseFor() {
    const Token start = current();
    if (!enterNesting()) {
        return makeError(start.span);
    }
    advance(); // for
    if (!expect(TokenKind::LParen, "'('")) {
        leaveNesting();
        return makeError(start.span);
    }
    // init statement (optional)
    std::unique_ptr<Stmt> init_stmt;
    if (!at(TokenKind::Semicolon)) {
        if (at(TokenKind::KwLet)) {
            init_stmt = parseLet();
        } else {
            auto expression = parseExpression();
            if (aborted_) { leaveNesting(); return makeError(start.span); }
            if (at(TokenKind::Assign)) {
                if (expression->kind != Expr::Kind::Name) {
                    unsupported(current(), "assignments to non-variables");
                    skipToSemicolon();
                    leaveNesting();
                    return makeError(start.span);
                }
                advance();
                auto rhs = parseExpression();
                if (aborted_) { leaveNesting(); return makeError(start.span); }
                if (!expect(TokenKind::Semicolon, "';'")) {
                    synchronizeStatement();
                    leaveNesting();
                    return makeError(start.span);
                }
                auto stmt = std::make_unique<Stmt>();
                stmt->kind = Stmt::Kind::Assign;
                stmt->span = Span{expression->span.byte_start, previous().span.byte_end};
                stmt->name = expression->text;
                stmt->expr = std::move(rhs);
                init_stmt = std::move(stmt);
            } else {
                if (!expect(TokenKind::Semicolon, "';'")) {
                    synchronizeStatement();
                    leaveNesting();
                    return makeError(start.span);
                }
                auto stmt = std::make_unique<Stmt>();
                stmt->kind = Stmt::Kind::ExprStmt;
                stmt->span = expression->span;
                stmt->expr = std::move(expression);
                init_stmt = std::move(stmt);
            }
        }
    } else {
        advance(); // consume ';'
    }
    // condition
    auto condition = parseExpression();
    if (aborted_) { leaveNesting(); return makeError(start.span); }
    if (!expect(TokenKind::Semicolon, "';'")) {
        synchronizeStatement();
        leaveNesting();
        return makeError(start.span);
    }
    // step statement (optional, expression or assignment)
    std::unique_ptr<Stmt> step_stmt;
    if (!at(TokenKind::RParen)) {
        auto expression = parseExpression();
        if (aborted_) { leaveNesting(); return makeError(start.span); }
        if (at(TokenKind::Assign)) {
            if (expression->kind != Expr::Kind::Name) {
                unsupported(current(), "assignments to non-variables");
                skipToSemicolon();
                leaveNesting();
                return makeError(start.span);
            }
            advance();
            auto rhs = parseExpression();
            if (aborted_) { leaveNesting(); return makeError(start.span); }
            auto stmt = std::make_unique<Stmt>();
            stmt->kind = Stmt::Kind::Assign;
            stmt->span = Span{expression->span.byte_start, previous().span.byte_end};
            stmt->name = expression->text;
            stmt->expr = std::move(rhs);
            step_stmt = std::move(stmt);
        } else {
            auto stmt = std::make_unique<Stmt>();
            stmt->kind = Stmt::Kind::ExprStmt;
            stmt->span = expression->span;
            stmt->expr = std::move(expression);
            step_stmt = std::move(stmt);
        }
    }
    if (!expect(TokenKind::RParen, "')'")) {
        leaveNesting();
        return makeError(start.span);
    }
    auto body = parseBlock();
    if (aborted_) { leaveNesting(); return makeError(start.span); }
    auto expression = makeExpr(Expr::Kind::For, Span{start.span.byte_start, previous().span.byte_end});
    expression->condition = std::move(condition);
    expression->for_body = std::move(body);
    expression->for_init = std::move(init_stmt);
    expression->for_step = std::move(step_stmt);
    leaveNesting();
    return expression;
}

std::unique_ptr<Block> Parser::parseBlock() {
    const Token open = current();
    if (!expect(TokenKind::LBrace, "'{'")) {
        return std::make_unique<Block>(Block{open.span, {}, nullptr});
    }
    Block block;
    block.span.byte_start = open.span.byte_start;
    while (!at(TokenKind::RBrace) && !atEnd() && !aborted_) {
        if (at(TokenKind::KwLet)) {
            auto statement = parseLet();
            if (statement != nullptr) {
                block.statements.push_back(std::move(*statement));
            }
            continue;
        }
        if (at(TokenKind::KwReturn)) {
            auto statement = parseReturn();
            if (statement != nullptr) {
                block.statements.push_back(std::move(*statement));
            }
            continue;
        }
        if (at(TokenKind::KwBreak)) {
            advance();
            if (!expect(TokenKind::Semicolon, "';'")) { synchronizeStatement(); continue; }
            Stmt statement;
            statement.kind = Stmt::Kind::Break;
            statement.span = previous().span;
            block.statements.push_back(std::move(statement));
            continue;
        }
        if (at(TokenKind::KwContinue)) {
            advance();
            if (!expect(TokenKind::Semicolon, "';'")) { synchronizeStatement(); continue; }
            Stmt statement;
            statement.kind = Stmt::Kind::Continue;
            statement.span = previous().span;
            block.statements.push_back(std::move(statement));
            continue;
        }
        if (at(TokenKind::KwVar)) {
            unsupported(current(), "this statement");
            skipStatement();
            continue;
        }
        if (at(TokenKind::KwFor)) {
            auto expression = parseFor();
            if (expression != nullptr) {
                Stmt statement;
                statement.kind = Stmt::Kind::ExprStmt;
                statement.span = expression->span;
                statement.expr = std::move(expression);
                block.statements.push_back(std::move(statement));
            }
            continue;
        }
        if (at(TokenKind::KwWhile)) {
            auto expression = parseWhile();
            if (expression != nullptr) {
                Stmt statement;
                statement.kind = Stmt::Kind::ExprStmt;
                statement.span = expression->span;
                statement.expr = std::move(expression);
                block.statements.push_back(std::move(statement));
            }
            continue;
        }
        if (at(TokenKind::Semicolon)) {
            error("E0101", current(), "expected a statement");
            advance();
            continue;
        }

        auto expression = parseExpression();
        if (aborted_) {
            break;
        }
        if (at(TokenKind::Assign)) {
            if (expression->kind != Expr::Kind::Name) {
                unsupported(current(), "assignments to non-variables");
                skipToSemicolon();
                continue;
            }
            advance();
            auto rhs = parseExpression();
            if (aborted_) {
                break;
            }
            if (!expect(TokenKind::Semicolon, "';'")) {
                synchronizeStatement();
                continue;
            }
            Stmt statement;
            statement.kind = Stmt::Kind::Assign;
            statement.span = Span{expression->span.byte_start, previous().span.byte_end};
            statement.name = expression->text;
            statement.expr = std::move(rhs);
            block.statements.push_back(std::move(statement));
            continue;
        }
        if (at(TokenKind::Semicolon)) {
            if (expression->kind != Expr::Kind::Call && expression->kind != Expr::Kind::If &&
                expression->kind != Expr::Kind::While && expression->kind != Expr::Kind::For &&
                expression->kind != Expr::Kind::Error) {
                unsupported(Token{TokenKind::Semicolon, expression->span, {}},
                            "non-call expression statements");
            }
            const Span span = expression->span;
            advance();
            Stmt statement;
            statement.kind = Stmt::Kind::ExprStmt;
            statement.span = span;
            statement.expr = std::move(expression);
            block.statements.push_back(std::move(statement));
            continue;
        }
        if (at(TokenKind::RBrace)) {
            block.tail = std::move(expression);
            break;
        }
        if (isBlockLike(*expression)) {
            // A block-like expression is a complete statement without `;`.
            Stmt statement;
            statement.kind = Stmt::Kind::ExprStmt;
            statement.span = expression->span;
            statement.expr = std::move(expression);
            block.statements.push_back(std::move(statement));
            continue;
        }
        error("E0101", current(), "expected `;` or `}`");
        synchronizeStatement();
    }

    if (at(TokenKind::RBrace)) {
        advance();
    } else if (!aborted_) {
        error("E0101", current(), "expected `}`");
    }
    block.span.byte_end = previous().span.byte_end;
    return std::make_unique<Block>(std::move(block));
}

std::unique_ptr<Stmt> Parser::parseLet() {
    const Token start = current();
    advance();
    bool is_mutable = false;
    if (at(TokenKind::KwMut)) {
        is_mutable = true;
        advance();
    }
    if (!at(TokenKind::Identifier)) {
        error("E0101", current(), "expected a binding name");
        synchronizeStatement();
        return nullptr;
    }
    const Token name_token = current();
    std::string name(name_token.text);
    if (name == "_") {
        unsupported(name_token, "wildcard bindings");
    }
    const bool reserved = isReservedName(name);
    advance();

    Type type;
    bool has_type = false;
    if (match(TokenKind::Colon)) {
        type = parseType(false, "unit locals");
        has_type = true;
    }
    if (!expect(TokenKind::Assign, "'='")) {
        synchronizeStatement();
        return nullptr;
    }
    auto expression = parseExpression();
    if (reserved) {
        error("E0101", name_token, "reserved name `" + name + "` cannot be declared");
        synchronizeStatement();
        return nullptr;
    }
    if (aborted_) {
        return nullptr;
    }
    if (!expect(TokenKind::Semicolon, "';'")) {
        synchronizeStatement();
        return nullptr;
    }
    Stmt statement;
    statement.kind = Stmt::Kind::Let;
    statement.span = Span{start.span.byte_start, previous().span.byte_end};
    statement.name = std::move(name);
    statement.type = type;
    statement.has_type = has_type;
    statement.mutable_binding = is_mutable;
    statement.expr = std::move(expression);
    return std::make_unique<Stmt>(std::move(statement));
}

std::unique_ptr<Stmt> Parser::parseReturn() {
    const Token start = current();
    advance();
    std::unique_ptr<Expr> expression;
    if (!at(TokenKind::Semicolon)) {
        expression = parseExpression();
    }
    if (aborted_) {
        return nullptr;
    }
    if (!expect(TokenKind::Semicolon, "';'")) {
        synchronizeStatement();
        return nullptr;
    }
    Stmt statement;
    statement.kind = Stmt::Kind::Return;
    statement.span = Span{start.span.byte_start, previous().span.byte_end};
    statement.expr = std::move(expression);
    return std::make_unique<Stmt>(std::move(statement));
}

std::unique_ptr<Expr> Parser::parseExpression() {
    if (aborted_) {
        return makeError(current().span);
    }
    auto expression = parseEquality();
    while (!aborted_ && (at(TokenKind::AmpAmp) || at(TokenKind::PipePipe))) {
        const Token op = advance();
        auto right = parseEquality();
        auto binary = makeExpr(Expr::Kind::Binary, Span{expression->span.byte_start, right->span.byte_end});
        binary->binary_op = op.kind == TokenKind::AmpAmp ? Expr::BinaryOp::LogicalAnd : Expr::BinaryOp::LogicalOr;
binary->lhs = std::move(expression);
binary->rhs = std::move(right);
        expression = std::move(binary);
    }
    return expression;
}

std::unique_ptr<Expr> Parser::parseEquality() {
    auto left = parseRelational();
    bool seen = false;
    while (!aborted_ && (at(TokenKind::EqEq) || at(TokenKind::NotEq))) {
        const Token op = advance();
        if (seen) {
            error("E0101", op, "comparison operators are non-associative");
        }
        auto right = parseRelational();
        auto expression =
            makeExpr(Expr::Kind::Binary, Span{left->span.byte_start, right->span.byte_end});
        expression->binary_op =
            op.kind == TokenKind::EqEq ? Expr::BinaryOp::Equal : Expr::BinaryOp::NotEqual;
        expression->lhs = std::move(left);
        expression->rhs = std::move(right);
        left = std::move(expression);
        seen = true;
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseRelational() {
    auto left = parseAdditive();
    while (!aborted_ && (at(TokenKind::Shl) || at(TokenKind::Shr))) {
        const Token op = advance();
        auto right = parseAdditive();
        auto expression =
            makeExpr(Expr::Kind::Binary, Span{left->span.byte_start, right->span.byte_end});
        expression->binary_op =
            op.kind == TokenKind::Shl ? Expr::BinaryOp::Shl : Expr::BinaryOp::Shr;
        expression->lhs = std::move(left);
        expression->rhs = std::move(right);
        left = std::move(expression);
    }
    bool seen = false;
    while (!aborted_ &&
           (at(TokenKind::Lt) || at(TokenKind::Le) || at(TokenKind::Gt) || at(TokenKind::Ge))) {
        const Token op = advance();
        if (seen) {
            error("E0101", op, "comparison operators are non-associative");
        }
        auto right = parseAdditive();
        auto expression =
            makeExpr(Expr::Kind::Binary, Span{left->span.byte_start, right->span.byte_end});
        switch (op.kind) {
        case TokenKind::Lt:
            expression->binary_op = Expr::BinaryOp::Less;
            break;
        case TokenKind::Le:
            expression->binary_op = Expr::BinaryOp::LessEqual;
            break;
        case TokenKind::Gt:
            expression->binary_op = Expr::BinaryOp::Greater;
            break;
        default:
            expression->binary_op = Expr::BinaryOp::GreaterEqual;
            break;
        }
        expression->lhs = std::move(left);
        expression->rhs = std::move(right);
        left = std::move(expression);
        seen = true;
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseAdditive() {
    auto left = parseMultiplicative();
    while (!aborted_ && (at(TokenKind::Plus) || at(TokenKind::Minus) || at(TokenKind::Amp) ||
                         at(TokenKind::Pipe) || at(TokenKind::Caret))) {
        const Token op = advance();
        auto right = parseMultiplicative();
        auto expression =
            makeExpr(Expr::Kind::Binary, Span{left->span.byte_start, right->span.byte_end});
        switch (op.kind) {
        case TokenKind::Plus:
            expression->binary_op = Expr::BinaryOp::Add;
            break;
        case TokenKind::Minus:
            expression->binary_op = Expr::BinaryOp::Subtract;
            break;
        case TokenKind::Amp:
            expression->binary_op = Expr::BinaryOp::BitAnd;
            break;
        case TokenKind::Pipe:
            expression->binary_op = Expr::BinaryOp::BitOr;
            break;
        default:
            expression->binary_op = Expr::BinaryOp::BitXor;
            break;
        }
        expression->lhs = std::move(left);
        expression->rhs = std::move(right);
        left = std::move(expression);
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseMultiplicative() {
    auto left = parseUnary();
    while (!aborted_ && (at(TokenKind::Star) || at(TokenKind::Slash) || at(TokenKind::Percent))) {
        const Token op = advance();
        auto right = parseUnary();
        auto expression =
            makeExpr(Expr::Kind::Binary, Span{left->span.byte_start, right->span.byte_end});
        if (op.kind == TokenKind::Star) {
            expression->binary_op = Expr::BinaryOp::Multiply;
        } else if (op.kind == TokenKind::Slash) {
            expression->binary_op = Expr::BinaryOp::Divide;
        } else {
            expression->binary_op = Expr::BinaryOp::Remainder;
        }
        expression->lhs = std::move(left);
        expression->rhs = std::move(right);
        left = std::move(expression);
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseUnary() {
    struct Pending {
        Expr::UnaryOp op = Expr::UnaryOp::Unsupported;
        std::uint32_t start = 0;
    };
    std::vector<Pending> pending;
    while (!aborted_ && (at(TokenKind::Minus) || at(TokenKind::Bang) || at(TokenKind::Tilde) ||
                         at(TokenKind::Amp) || at(TokenKind::Star))) {
        const Token op = advance();
        if (op.kind == TokenKind::Minus) {
            pending.push_back(Pending{Expr::UnaryOp::Negate, op.span.byte_start});
        } else if (op.kind == TokenKind::Bang) {
            pending.push_back(Pending{Expr::UnaryOp::BoolNot, op.span.byte_start});
        } else if (op.kind == TokenKind::Tilde) {
            pending.push_back(Pending{Expr::UnaryOp::BitNot, op.span.byte_start});
        } else {
            unsupported(op, "this unary operator");
            pending.push_back(Pending{Expr::UnaryOp::Unsupported, op.span.byte_start});
        }
    }
    auto expression = parsePostfix();
    for (auto iterator = pending.rbegin(); iterator != pending.rend(); ++iterator) {
        auto node = makeExpr(Expr::Kind::Unary, Span{iterator->start, expression->span.byte_end});
        node->unary_op = iterator->op;
        node->operand = std::move(expression);
        expression = std::move(node);
    }
    return expression;
}

std::unique_ptr<Expr> Parser::parsePostfix() {
    auto expression = parsePrimary();
    if (aborted_) {
        return expression;
    }
    while (!aborted_) {
        if (at(TokenKind::KwAs)) {
            advance();
            Type target = parseType(false);
            auto cast =
                makeExpr(Expr::Kind::Cast, Span{expression->span.byte_start, target.span.byte_end});
            cast->cast_type = target;
            cast->operand = std::move(expression);
            expression = std::move(cast);
            continue;
        }
        if (at(TokenKind::LParen)) {
            const Token open = current();
            if (!enterNesting()) {
                return makeError(Span{expression->span.byte_start, open.span.byte_end});
            }
            advance();
            std::vector<std::unique_ptr<Expr>> arguments;
            if (!at(TokenKind::RParen)) {
                while (!atEnd() && !aborted_) {
                    auto argument = parseExpression();
                    arguments.push_back(std::move(argument));
                    if (match(TokenKind::Comma)) {
                        if (at(TokenKind::RParen)) {
                            break;
                        }
                        continue;
                    }
                    break;
                }
            }
            if (aborted_) {
                leaveNesting();
                return makeError(Span{expression->span.byte_start, previous().span.byte_end});
            }
            if (!expect(TokenKind::RParen, "')'")) {
                leaveNesting();
                return makeError(Span{expression->span.byte_start, previous().span.byte_end});
            }
            leaveNesting();
            if (expression->kind == Expr::Kind::Name) {
                auto call = makeExpr(Expr::Kind::Call,
                                     Span{expression->span.byte_start, previous().span.byte_end});
                call->callee = expression->text;
                call->arguments = std::move(arguments);
                expression = std::move(call);
            } else {
                unsupported(open, "indirect calls");
                expression = makeError(Span{expression->span.byte_start, previous().span.byte_end});
            }
            continue;
        }
        if (at(TokenKind::LBracket)) {
            const std::uint32_t start = expression->span.byte_start;
            unsupported(current(), "index expressions");
            skipBalanced(TokenKind::LBracket, TokenKind::RBracket);
            expression = makeError(Span{start, previous().span.byte_end});
            continue;
        }
        if (at(TokenKind::ColonColon)) {
            const std::uint32_t start = expression->span.byte_start;
            unsupported(current(), "path expressions");
            while (at(TokenKind::ColonColon)) {
                advance();
                if (at(TokenKind::Identifier)) {
                    advance();
                } else {
                    break;
                }
            }
            if (at(TokenKind::LParen)) {
                skipBalanced(TokenKind::LParen, TokenKind::RParen);
            }
            expression = makeError(Span{start, previous().span.byte_end});
            continue;
        }
        if (at(TokenKind::LBrace) && expression->kind == Expr::Kind::Name &&
            allow_struct_literals_) {
            const std::uint32_t start = expression->span.byte_start;
            unsupported(current(), "struct literals");
            skipBalanced(TokenKind::LBrace, TokenKind::RBrace);
            expression = makeError(Span{start, previous().span.byte_end});
            continue;
        }
        if (at(TokenKind::Dot)) {
            const std::uint32_t start = expression->span.byte_start;
            unsupported(current(), "field access");
            advance();
            if (at(TokenKind::Identifier) || at(TokenKind::Integer)) {
                advance();
            }
            expression = makeError(Span{start, previous().span.byte_end});
            continue;
        }
        if (at(TokenKind::KwAs)) {
            const std::uint32_t start = expression->span.byte_start;
            unsupported(current(), "casts");
            advance();
            (void)parseType(false, "unit in this position");
            expression = makeError(Span{start, previous().span.byte_end});
            continue;
        }
        break;
    }
    return expression;
}

std::unique_ptr<Expr> Parser::parsePrimary() {
    if (aborted_) {
        return makeError(current().span);
    }
    const Token token = current();
    switch (token.kind) {
    case TokenKind::Integer: {
        advance();
        auto expression = makeExpr(Expr::Kind::Integer, token.span);
        expression->text = std::string(token.text);
        return expression;
    }
    case TokenKind::KwTrue:
    case TokenKind::KwFalse: {
        advance();
        auto expression = makeExpr(Expr::Kind::Bool, token.span);
        expression->bool_value = token.kind == TokenKind::KwTrue;
        return expression;
    }
    case TokenKind::Identifier: {
        advance();
        if (token.text == "_") {
            error("E0101", token, "wildcard is not an expression");
            return makeError(token.span);
        }
        auto expression = makeExpr(Expr::Kind::Name, token.span);
        expression->text = std::string(token.text);
        while (at(TokenKind::ColonColon)) {
            advance();
            if (!at(TokenKind::Identifier)) {
                error("E0101", current(), "expected a path segment");
                break;
            }
            expression->text += "::";
            expression->text += current().text;
            expression->span.byte_end = current().span.byte_end;
            advance();
        }
        return expression;
    }
    case TokenKind::LParen: {
        advance();
        if (at(TokenKind::RParen)) {
            advance();
            return makeExpr(Expr::Kind::Unit,
                            Span{token.span.byte_start, previous().span.byte_end});
        }
        if (!enterNesting()) {
            return makeError(token.span);
        }
        auto expression = parseExpression();
        if (aborted_) {
            leaveNesting();
            return makeError(Span{token.span.byte_start, previous().span.byte_end});
        }
        if (at(TokenKind::Comma)) {
            unsupported(current(), "tuple expressions");
            int depth = 0;
            while (!atEnd()) {
                if (at(TokenKind::LParen)) {
                    ++depth;
                    advance();
                    continue;
                }
                if (at(TokenKind::RParen)) {
                    advance();
                    if (depth == 0) {
                        break;
                    }
                    --depth;
                    continue;
                }
                advance();
            }
            leaveNesting();
            return makeError(Span{token.span.byte_start, previous().span.byte_end});
        }
        if (!expect(TokenKind::RParen, "')'")) {
            leaveNesting();
            return makeError(Span{token.span.byte_start, previous().span.byte_end});
        }
        leaveNesting();
        return expression;
    }
    case TokenKind::LBracket: {
        unsupported(token, "array literals");
        skipBalanced(TokenKind::LBracket, TokenKind::RBracket);
        return makeError(Span{token.span.byte_start, previous().span.byte_end});
    }
    case TokenKind::LBrace: {
        if (!enterNesting()) {
            return makeError(token.span);
        }
        auto block = parseBlock();
        leaveNesting();
        auto expression =
            makeExpr(Expr::Kind::Block, Span{block->span.byte_start, block->span.byte_end});
        expression->block = std::move(block);
        return expression;
    }
    case TokenKind::KwIf:
        return parseIf();
    case TokenKind::KwUnsafe: {
        advance();
        if (!at(TokenKind::LBrace)) {
            error("E0101", current(), "expected `{` after `unsafe`");
            return makeError(Span{token.span.byte_start, previous().span.byte_end});
        }
        if (!enterNesting()) {
            return makeError(token.span);
        }
        auto block = parseBlock();
        leaveNesting();
        auto expression =
            makeExpr(Expr::Kind::Unsafe, Span{block->span.byte_start, block->span.byte_end});
        expression->block = std::move(block);
        return expression;
    }
    case TokenKind::Float: {
        advance();
        auto expression = makeExpr(Expr::Kind::Float, token.span);
        expression->text = std::string(token.text);
        return expression;
    }
    case TokenKind::Char:
        unsupported(token, "character literals");
        advance();
        return makeError(token.span);
    case TokenKind::String:
        unsupported(token, "string literals");
        advance();
        return makeError(token.span);
    case TokenKind::KwNull:
        unsupported(token, "null literals");
        advance();
        return makeError(token.span);
    case TokenKind::KwSelf:
        unsupported(token, "self expressions");
        advance();
        return makeError(token.span);
    case TokenKind::KwSelfType:
        unsupported(token, "Self expressions");
        advance();
        return makeError(token.span);
    case TokenKind::KwMatch:
    case TokenKind::KwLoop:
    case TokenKind::KwWhile:
    case TokenKind::KwMove:
    case TokenKind::KwBreak:
    case TokenKind::KwContinue:
    case TokenKind::KwReturn:
    case TokenKind::KwLet:
    case TokenKind::KwVar:
    case TokenKind::KwElse:
    case TokenKind::KwAs:
    case TokenKind::KwFn:
        unsupported(token, "this expression");
        advance();
        if (at(TokenKind::LBrace)) {
            skipBalanced(TokenKind::LBrace, TokenKind::RBrace);
        }
        return makeError(token.span);
    default:
        error("E0101", token, "expected an expression");
        return makeError(token.span);
    }
}

std::unique_ptr<Expr> Parser::parseIf() {
    const Token start = current();
    if (!enterNesting()) {
        return makeError(start.span);
    }
    advance();
    const bool previous_struct_setting = allow_struct_literals_;
    allow_struct_literals_ = false;
    auto condition = parseExpression();
    allow_struct_literals_ = previous_struct_setting;
    if (aborted_) {
        leaveNesting();
        return makeError(start.span);
    }
    auto then_block = parseBlock();
    if (aborted_) {
        leaveNesting();
        return makeError(start.span);
    }
    std::unique_ptr<Block> else_block;
    if (match(TokenKind::KwElse)) {
        if (at(TokenKind::KwIf)) {
            unsupported(current(), "else-if branches");
            skipBalancedItem();
            while (at(TokenKind::KwElse)) {
                advance();
                if (at(TokenKind::KwIf)) {
                    advance();
                    skipBalancedItem();
                    continue;
                }
                if (at(TokenKind::LBrace)) {
                    skipBalanced(TokenKind::LBrace, TokenKind::RBrace);
                }
                break;
            }
        } else {
            else_block = parseBlock();
        }
    }
    auto expression =
        makeExpr(Expr::Kind::If, Span{start.span.byte_start, previous().span.byte_end});
    expression->condition = std::move(condition);
    expression->then_block = std::move(then_block);
    expression->else_block = std::move(else_block);
    leaveNesting();
    return expression;
}

} // namespace langc::frontend
