#pragma once

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/token.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace langc::frontend {

class Parser final {
  public:
    Parser(const std::vector<Token>& tokens, std::string file, DiagnosticSink& diagnostics);

    [[nodiscard]] Program parse();

  private:
    [[nodiscard]] const Token& current() const noexcept;
    [[nodiscard]] const Token& previous() const noexcept;
    [[nodiscard]] bool at(TokenKind kind) const noexcept;
    [[nodiscard]] bool atEnd() const noexcept;
    bool match(TokenKind kind) noexcept;
    const Token& advance() noexcept;
    bool expect(TokenKind kind, std::string_view expected);

    [[nodiscard]] bool enterNesting();
    void leaveNesting() noexcept;
    void error(std::string_view code, const Token& token, std::string message);
    void unsupported(const Token& token, std::string_view what);
    [[nodiscard]] std::string describe(const Token& token) const;

    void skipToSemicolon();
    void skipBalancedItem();
    void skipBalanced(TokenKind open, TokenKind close);
    void skipAttribute();
    void skipStatement();
    void synchronizeTopLevel();
    void synchronizeStatement();

    std::vector<std::string> parsePath();
    bool parseModuleHeader();
    bool parseUse();
    [[nodiscard]] std::vector<std::string> parseAttributes();
    std::unique_ptr<Function> parseFunction(bool is_public, bool is_extern = false,
                                            bool is_c_abi = false, bool is_unsafe = false,
                                            bool is_declaration = false, bool is_test = false);
    [[nodiscard]] std::vector<std::unique_ptr<Function>> parseExtern();
    std::unique_ptr<Const> parseConst(bool is_public);
    AggregateDecl parseAggregate(bool is_public);
    std::unique_ptr<Parameter> parseParameter();
    Type parseType(bool allow_unit, std::string_view unit_error = "unit parameters");
    std::unique_ptr<Block> parseBlock();
    std::unique_ptr<Stmt> parseLet();
    std::unique_ptr<Stmt> parseReturn();
    std::unique_ptr<Expr> parseExpression();
    std::unique_ptr<Expr> parseEquality();
    std::unique_ptr<Expr> parseRelational();
    std::unique_ptr<Expr> parseAdditive();
    std::unique_ptr<Expr> parseMultiplicative();
    std::unique_ptr<Expr> parseUnary();
    std::unique_ptr<Expr> parsePostfix();
    std::unique_ptr<Expr> parsePrimary();
    std::unique_ptr<Expr> parseIf();
    std::unique_ptr<Expr> parseWhile();
    std::unique_ptr<Expr> parseFor();
    std::unique_ptr<Expr> parseMatch();
    Pattern parsePattern();

    const std::vector<Token>& tokens_;
    std::string file_;
    DiagnosticSink& diagnostics_;
    std::size_t position_ = 0;
    int nesting_ = 0;
    bool aborted_ = false;
    bool nesting_reported_ = false;
    bool allow_struct_literals_ = true;
    std::vector<std::string> module_path_;
    std::vector<Use> uses_;
};

} // namespace langc::frontend
