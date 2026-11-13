#pragma once

#include "langc/frontend/diagnostic.h"
#include "langc/frontend/source.h"
#include "langc/frontend/token.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace langc::frontend {

struct LexResult {
    std::vector<Token> tokens;
    std::vector<Trivia> trivia;
};

class Lexer final {
  public:
    Lexer(const SourceFile& source, DiagnosticSink& diagnostics);

    [[nodiscard]] LexResult run();

  private:
    [[nodiscard]] char peek(std::size_t offset = 0) const noexcept;
    [[nodiscard]] bool atEnd(std::size_t offset = 0) const noexcept;
    void advance(std::size_t count = 1) noexcept;
    [[nodiscard]] bool emit(TokenKind kind, std::size_t start);
    void error(std::string code, std::size_t start, std::size_t end, std::string message);
    void scanTrivia();
    bool scanLineComment();
    bool scanBlockComment();
    bool scanIdentifier();
    bool scanNumber();
    bool scanString();
    bool scanCharOrLifetime();
    bool scanPunctuation();
    bool consumeEscape(std::size_t literal_start, bool allow_single_quote);
    [[nodiscard]] std::size_t findClosingQuote() const noexcept;
    void skipToClosing(char quote);
    [[nodiscard]] static bool isIdentifierStart(char value) noexcept;
    [[nodiscard]] static bool isIdentifierContinue(char value) noexcept;
    [[nodiscard]] static bool isDecimalDigit(char value) noexcept;
    [[nodiscard]] static bool isHexDigit(char value) noexcept;
    [[nodiscard]] static bool isBinaryDigit(char value) noexcept;

    const SourceFile& source_;
    DiagnosticSink& diagnostics_;
    std::string_view text_;
    std::size_t position_ = 0;
    std::uint32_t token_count_ = 0;
    bool stopped_ = false;
    LexResult result_;
};

} // namespace langc::frontend
