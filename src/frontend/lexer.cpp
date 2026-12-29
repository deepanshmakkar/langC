#include "langc/frontend/lexer.h"

#include "langc/frontend/limits.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace langc::frontend {
namespace {

bool isWhitespace(const char value) noexcept {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

std::size_t utf8ScalarLength(const unsigned char lead) noexcept {
    if (lead < 0x80U) {
        return 1;
    }
    if (lead >= 0xC2U && lead <= 0xDFU) {
        return 2;
    }
    if (lead >= 0xE0U && lead <= 0xEFU) {
        return 3;
    }
    if (lead >= 0xF0U && lead <= 0xF4U) {
        return 4;
    }
    return 1;
}

bool isIntegerSuffix(const std::string_view suffix) noexcept {
    return suffix == "i8" || suffix == "i16" || suffix == "i32" || suffix == "i64" ||
           suffix == "isize" || suffix == "u8" || suffix == "u16" || suffix == "u32" ||
           suffix == "u64" || suffix == "usize";
}

bool isFloatSuffix(const std::string_view suffix) noexcept {
    return suffix == "f32" || suffix == "f64";
}

TokenKind keywordKind(const std::string_view text) noexcept {
    if (text == "module") {
        return TokenKind::KwModule;
    }
    if (text == "use") {
        return TokenKind::KwUse;
    }
    if (text == "as") {
        return TokenKind::KwAs;
    }
    if (text == "pub") {
        return TokenKind::KwPub;
    }
    if (text == "extern") {
        return TokenKind::KwExtern;
    }
    if (text == "unsafe") {
        return TokenKind::KwUnsafe;
    }
    if (text == "fn") {
        return TokenKind::KwFn;
    }
    if (text == "struct") {
        return TokenKind::KwStruct;
    }
    if (text == "enum") {
        return TokenKind::KwEnum;
    }
    if (text == "trait") {
        return TokenKind::KwTrait;
    }
    if (text == "impl") {
        return TokenKind::KwImpl;
    }
    if (text == "const") {
        return TokenKind::KwConst;
    }
    if (text == "let") {
        return TokenKind::KwLet;
    }
    if (text == "var") {
        return TokenKind::KwVar;
    }
    if (text == "mut") {
        return TokenKind::KwMut;
    }
    if (text == "self") {
        return TokenKind::KwSelf;
    }
    if (text == "return") {
        return TokenKind::KwReturn;
    }
    if (text == "break") {
        return TokenKind::KwBreak;
    }
    if (text == "continue") {
        return TokenKind::KwContinue;
    }
    if (text == "while") {
        return TokenKind::KwWhile;
    }
    if (text == "for") {
        return TokenKind::KwFor;
    }
    if (text == "if") {
        return TokenKind::KwIf;
    }
    if (text == "else") {
        return TokenKind::KwElse;
    }
    if (text == "match") {
        return TokenKind::KwMatch;
    }
    if (text == "loop") {
        return TokenKind::KwLoop;
    }
    if (text == "move") {
        return TokenKind::KwMove;
    }
    if (text == "true") {
        return TokenKind::KwTrue;
    }
    if (text == "false") {
        return TokenKind::KwFalse;
    }
    if (text == "null") {
        return TokenKind::KwNull;
    }
    if (text == "Self") {
        return TokenKind::KwSelfType;
    }
    return TokenKind::Identifier;
}

} // namespace

Lexer::Lexer(const SourceFile& source, DiagnosticSink& diagnostics)
    : source_(source), diagnostics_(diagnostics), text_(source.text()) {}

char Lexer::peek(const std::size_t offset) const noexcept {
    if (position_ + offset >= text_.size()) {
        return '\0';
    }
    return text_[position_ + offset];
}

bool Lexer::atEnd(const std::size_t offset) const noexcept {
    return position_ + offset >= text_.size();
}

void Lexer::advance(const std::size_t count) noexcept {
    position_ = std::min(position_ + count, text_.size());
}

bool Lexer::isIdentifierStart(const char value) noexcept {
    const auto byte = static_cast<unsigned char>(value);
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_';
}

bool Lexer::isIdentifierContinue(const char value) noexcept {
    return isIdentifierStart(value) || isDecimalDigit(value);
}

bool Lexer::isDecimalDigit(const char value) noexcept {
    return value >= '0' && value <= '9';
}

bool Lexer::isHexDigit(const char value) noexcept {
    const auto byte = static_cast<unsigned char>(value);
    return isDecimalDigit(value) || (byte >= 'a' && byte <= 'f') || (byte >= 'A' && byte <= 'F');
}

bool Lexer::isBinaryDigit(const char value) noexcept {
    return value == '0' || value == '1';
}

bool Lexer::emit(const TokenKind kind, const std::size_t start) {
    if (token_count_ >= kMaxTokens) {
        error("E0704", start, position_, "token count exceeds the 1,000,000 token limit");
        stopped_ = true;
        return false;
    }
    const Span span{static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(position_)};
    result_.tokens.push_back(Token{kind, span, text_.substr(start, position_ - start)});
    ++token_count_;
    return true;
}

void Lexer::error(std::string code, const std::size_t start, const std::size_t end,
                  std::string message) {
    Diagnostic diagnostic;
    diagnostic.file = source_.path();
    diagnostic.severity = Severity::error;
    diagnostic.code = std::move(code);
    diagnostic.message = std::move(message);
    diagnostic.primary =
        Span{static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(std::max(start, end))};
    diagnostics_.add(std::move(diagnostic));
}

void Lexer::scanTrivia() {
    while (!atEnd()) {
        const std::size_t start = position_;
        const char value = peek();
        if (isWhitespace(value)) {
            while (!atEnd() && isWhitespace(peek())) {
                advance();
            }
            result_.trivia.push_back(
                Trivia{TriviaKind::whitespace, Span{static_cast<std::uint32_t>(start),
                                                    static_cast<std::uint32_t>(position_)}});
            continue;
        }
        if (value == '/' && peek(1) == '/') {
            scanLineComment();
            continue;
        }
        if (value == '/' && peek(1) == '*') {
            scanBlockComment();
            continue;
        }
        break;
    }
}

bool Lexer::scanLineComment() {
    const std::size_t start = position_;
    advance(2);
    while (!atEnd() && peek() != '\n') {
        advance();
    }
    result_.trivia.push_back(
        Trivia{TriviaKind::line_comment,
               Span{static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(position_)}});
    return true;
}

bool Lexer::scanBlockComment() {
    const std::size_t start = position_;
    advance(2);
    while (!atEnd()) {
        if (peek() == '*' && peek(1) == '/') {
            advance(2);
            result_.trivia.push_back(
                Trivia{TriviaKind::block_comment, Span{static_cast<std::uint32_t>(start),
                                                       static_cast<std::uint32_t>(position_)}});
            return true;
        }
        advance();
    }
    error("E0102", start, text_.size(), "unterminated block comment");
    return true;
}

bool Lexer::scanIdentifier() {
    const std::size_t start = position_;
    advance();
    while (!atEnd() && isIdentifierContinue(peek())) {
        advance();
    }
    const std::string_view word = text_.substr(start, position_ - start);
    const TokenKind kind = keywordKind(word);
    (void)emit(kind, start);
    return true;
}

bool Lexer::scanNumber() {
    const std::size_t start = position_;
    bool valid = true;
    bool is_float = false;

    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'b')) {
        const char base = peek(1);
        advance(2);
        bool previous_digit = false;
        std::size_t digit_count = 0;
        while (!atEnd()) {
            const char value = peek();
            const bool digit = base == 'x' ? isHexDigit(value) : isBinaryDigit(value);
            if (digit) {
                previous_digit = true;
                ++digit_count;
                advance();
                continue;
            }
            if (value == '_') {
                if (!previous_digit) {
                    valid = false;
                }
                previous_digit = false;
                advance();
                continue;
            }
            break;
        }
        if (!previous_digit || digit_count == 0) {
            valid = false;
        }
        if (base == 'b' && isDecimalDigit(peek())) {
            valid = false;
        }
        if (isIdentifierStart(peek())) {
            const std::size_t suffix_start = position_;
            while (!atEnd() && isIdentifierContinue(peek())) {
                advance();
            }
            const std::string_view suffix = text_.substr(suffix_start, position_ - suffix_start);
            if (!isIntegerSuffix(suffix)) {
                valid = false;
            }
        }
        if (!valid) {
            while (!atEnd() && (isIdentifierContinue(peek()) || peek() == '_')) {
                advance();
            }
            error("E0002", start, position_, "invalid numeric literal");
            return true;
        }
        (void)emit(TokenKind::Integer, start);
        return true;
    }

    bool previous_digit = false;
    std::size_t digit_count = 0;
    while (!atEnd()) {
        const char value = peek();
        if (isDecimalDigit(value)) {
            previous_digit = true;
            ++digit_count;
            advance();
            continue;
        }
        if (value == '_') {
            if (!previous_digit) {
                valid = false;
            }
            previous_digit = false;
            advance();
            continue;
        }
        break;
    }
    if (!previous_digit || digit_count == 0) {
        valid = false;
    }

    bool has_fraction = false;
    if (peek() == '.' && isDecimalDigit(peek(1))) {
        has_fraction = true;
        advance();
        bool fraction_digit = false;
        bool fraction_previous_digit = false;
        while (!atEnd()) {
            const char value = peek();
            if (isDecimalDigit(value)) {
                fraction_digit = true;
                fraction_previous_digit = true;
                advance();
                continue;
            }
            if (value == '_') {
                if (!fraction_previous_digit) {
                    valid = false;
                }
                fraction_previous_digit = false;
                advance();
                continue;
            }
            break;
        }
        if (!fraction_digit || !fraction_previous_digit) {
            valid = false;
        }
    }

    bool has_exponent = false;
    if (peek() == 'e' || peek() == 'E') {
        has_exponent = true;
        advance();
        if (peek() == '+' || peek() == '-') {
            advance();
        }
        bool exponent_digit = false;
        bool exponent_previous_digit = false;
        while (!atEnd()) {
            const char value = peek();
            if (isDecimalDigit(value)) {
                exponent_digit = true;
                exponent_previous_digit = true;
                advance();
                continue;
            }
            if (value == '_') {
                if (!exponent_previous_digit) {
                    valid = false;
                }
                exponent_previous_digit = false;
                advance();
                continue;
            }
            break;
        }
        if (!exponent_digit || !exponent_previous_digit) {
            valid = false;
        }
    }

    std::string_view suffix;
    if (isIdentifierStart(peek())) {
        const std::size_t suffix_start = position_;
        while (!atEnd() && isIdentifierContinue(peek())) {
            advance();
        }
        suffix = text_.substr(suffix_start, position_ - suffix_start);
        if (isFloatSuffix(suffix)) {
            is_float = true;
        } else if (!isIntegerSuffix(suffix)) {
            valid = false;
        }
    }
    if (has_fraction || has_exponent) {
        is_float = true;
        if (!suffix.empty() && isIntegerSuffix(suffix)) {
            valid = false;
        }
    }
    if (!valid) {
        while (!atEnd() && (isIdentifierContinue(peek()) || peek() == '_')) {
            advance();
        }
        error("E0002", start, position_, "invalid numeric literal");
        return true;
    }
    (void)emit(is_float ? TokenKind::Float : TokenKind::Integer, start);
    return true;
}

bool Lexer::consumeEscape(const std::size_t literal_start, const bool allow_single_quote) {
    advance();
    if (atEnd()) {
        error("E0102", literal_start, position_, "unterminated literal");
        return false;
    }
    const char value = peek();
    if (value == '\\' || value == '"' || value == 'n' || value == 'r' || value == 't' ||
        value == '0' || (allow_single_quote && value == '\'')) {
        advance();
        return true;
    }
    if (value == 'u') {
        advance();
        if (peek() != '{') {
            error("E0003", position_ > 0 ? position_ - 1 : position_, position_,
                  "invalid Unicode escape");
            return false;
        }
        advance();
        std::uint32_t scalar = 0;
        int count = 0;
        bool overflow = false;
        while (!atEnd() && peek() != '}') {
            if (!isHexDigit(peek())) {
                error("E0003", literal_start, position_, "invalid Unicode escape");
                while (!atEnd() && peek() != '}' && peek() != '\n') {
                    advance();
                }
                if (peek() == '}') {
                    advance();
                }
                return false;
            }
            if (count < 6) {
                const char digit = peek();
                std::uint32_t value_digit = 0;
                if (digit >= '0' && digit <= '9') {
                    value_digit = static_cast<std::uint32_t>(digit - '0');
                } else if (digit >= 'a' && digit <= 'f') {
                    value_digit = static_cast<std::uint32_t>(digit - 'a' + 10);
                } else {
                    value_digit = static_cast<std::uint32_t>(digit - 'A' + 10);
                }
                scalar = (scalar << 4U) | value_digit;
            } else {
                overflow = true;
            }
            ++count;
            advance();
        }
        if (peek() != '}') {
            error("E0003", literal_start, position_, "invalid Unicode escape");
            return false;
        }
        advance();
        if (count == 0 || overflow || scalar > 0x10FFFFU ||
            (scalar >= 0xD800U && scalar <= 0xDFFFU)) {
            error("E0003", literal_start, position_, "invalid Unicode scalar value");
            return false;
        }
        return true;
    }
    error("E0003", position_ > 0 ? position_ - 1 : position_, position_, "invalid escape sequence");
    advance();
    return false;
}

std::size_t Lexer::findClosingQuote() const noexcept {
    std::size_t position = position_;
    while (position < text_.size() && text_[position] != '\n') {
        if (text_[position] == '\\') {
            position += 2;
            continue;
        }
        if (text_[position] == '\'') {
            return position;
        }
        ++position;
    }
    return std::string_view::npos;
}

void Lexer::skipToClosing(const char quote) {
    while (!atEnd() && peek() != '\n') {
        if (peek() == '\\') {
            advance();
            if (!atEnd() && peek() != '\n') {
                advance();
            }
            continue;
        }
        if (peek() == quote) {
            advance();
            return;
        }
        advance();
    }
}

bool Lexer::scanString() {
    const std::size_t start = position_;
    advance();
    while (!atEnd()) {
        const char value = peek();
        if (value == '"') {
            advance();
            (void)emit(TokenKind::String, start);
            return true;
        }
        if (value == '\n') {
            error("E0102", start, position_, "unterminated string literal");
            return true;
        }
        if (value == '\\') {
            if (!consumeEscape(start, false)) {
                skipToClosing('"');
                return true;
            }
            continue;
        }
        advance();
    }
    error("E0102", start, position_, "unterminated string literal");
    return true;
}

bool Lexer::scanCharOrLifetime() {
    const std::size_t start = position_;
    advance();
    if (atEnd() || peek() == '\n') {
        error("E0102", start, position_, "unterminated character literal");
        return true;
    }
    if (peek() == '\'') {
        error("E0003", start, position_ + 1, "character literal must contain one scalar");
        advance();
        return true;
    }
    if (peek() == '\\') {
        if (!consumeEscape(start, true)) {
            skipToClosing('\'');
            return true;
        }
        if (peek() == '\'') {
            advance();
            (void)emit(TokenKind::Char, start);
            return true;
        }
        const std::size_t close = findClosingQuote();
        if (close != std::string_view::npos) {
            error("E0003", start, close + 1, "character literal must contain one scalar");
            position_ = close + 1;
            return true;
        }
        error("E0102", start, position_, "unterminated character literal");
        return true;
    }

    const auto lead = static_cast<unsigned char>(peek());
    const std::size_t length = utf8ScalarLength(lead);
    const bool starts_identifier = isIdentifierStart(peek());
    if (length == 0 || position_ + length > text_.size()) {
        error("E0003", start, position_, "invalid character literal");
        advance();
        return true;
    }
    advance(length);
    if (peek() == '\'') {
        advance();
        (void)emit(TokenKind::Char, start);
        return true;
    }

    const std::size_t close = findClosingQuote();
    if (close != std::string_view::npos) {
        error("E0003", start, close + 1, "character literal must contain one scalar");
        position_ = close + 1;
        return true;
    }
    if (starts_identifier) {
        while (!atEnd() && isIdentifierContinue(peek())) {
            advance();
        }
        (void)emit(TokenKind::Lifetime, start);
        return true;
    }
    error("E0102", start, position_, "unterminated character literal");
    return true;
}

bool Lexer::scanPunctuation() {
    const std::size_t start = position_;
    const char value = peek();
    switch (value) {
    case '(':
        advance();
        (void)emit(TokenKind::LParen, start);
        return true;
    case ')':
        advance();
        (void)emit(TokenKind::RParen, start);
        return true;
    case '{':
        advance();
        (void)emit(TokenKind::LBrace, start);
        return true;
    case '}':
        advance();
        (void)emit(TokenKind::RBrace, start);
        return true;
    case '[':
        advance();
        (void)emit(TokenKind::LBracket, start);
        return true;
    case ']':
        advance();
        (void)emit(TokenKind::RBracket, start);
        return true;
    case ',':
        advance();
        (void)emit(TokenKind::Comma, start);
        return true;
    case ';':
        advance();
        (void)emit(TokenKind::Semicolon, start);
        return true;
    case ':':
        advance();
        if (peek() == ':') {
            advance();
            (void)emit(TokenKind::ColonColon, start);
        } else {
            (void)emit(TokenKind::Colon, start);
        }
        return true;
    case '.':
        advance();
        (void)emit(TokenKind::Dot, start);
        return true;
    case '=':
        advance();
        if (peek() == '=') {
            advance();
            (void)emit(TokenKind::EqEq, start);
        } else if (peek() == '>') {
            advance();
            (void)emit(TokenKind::FatArrow, start);
        } else {
            (void)emit(TokenKind::Assign, start);
        }
        return true;
    case '!':
        advance();
        if (peek() == '=') {
            advance();
            (void)emit(TokenKind::NotEq, start);
        } else {
            (void)emit(TokenKind::Bang, start);
        }
        return true;
    case '<':
        advance();
        if (peek() == '=') {
            advance();
            (void)emit(TokenKind::Le, start);
        } else if (peek() == '<') {
            advance();
            (void)emit(TokenKind::Shl, start);
        } else {
            (void)emit(TokenKind::Lt, start);
        }
        return true;
    case '>':
        advance();
        if (peek() == '=') {
            advance();
            (void)emit(TokenKind::Ge, start);
        } else if (peek() == '>') {
            advance();
            (void)emit(TokenKind::Shr, start);
        } else {
            (void)emit(TokenKind::Gt, start);
        }
        return true;
    case '+':
        advance();
        (void)emit(TokenKind::Plus, start);
        return true;
    case '-':
        advance();
        if (peek() == '>') {
            advance();
            (void)emit(TokenKind::Arrow, start);
        } else {
            (void)emit(TokenKind::Minus, start);
        }
        return true;
    case '*':
        advance();
        (void)emit(TokenKind::Star, start);
        return true;
    case '/':
        advance();
        (void)emit(TokenKind::Slash, start);
        return true;
    case '%':
        advance();
        (void)emit(TokenKind::Percent, start);
        return true;
    case '~':
        advance();
        (void)emit(TokenKind::Tilde, start);
        return true;
    case '&':
        advance();
        if (peek() == '&') {
            advance();
            (void)emit(TokenKind::AmpAmp, start);
        } else {
            (void)emit(TokenKind::Amp, start);
        }
        return true;
    case '|':
        advance();
        if (peek() == '|') {
            advance();
            (void)emit(TokenKind::PipePipe, start);
        } else {
            (void)emit(TokenKind::Pipe, start);
        }
        return true;
    case '^':
        advance();
        (void)emit(TokenKind::Caret, start);
        return true;
    case '#':
        advance();
        (void)emit(TokenKind::Hash, start);
        return true;
    default:
        return false;
    }
}

LexResult Lexer::run() {
    while (!atEnd() && !stopped_) {
        const char value = peek();
        if (isWhitespace(value) || (value == '/' && (peek(1) == '/' || peek(1) == '*'))) {
            scanTrivia();
            continue;
        }
        if (isIdentifierStart(value)) {
            (void)scanIdentifier();
            continue;
        }
        if (isDecimalDigit(value)) {
            (void)scanNumber();
            continue;
        }
        if (value == '"') {
            (void)scanString();
            continue;
        }
        if (value == '\'') {
            (void)scanCharOrLifetime();
            continue;
        }
        if (scanPunctuation()) {
            continue;
        }
        const std::size_t length = utf8ScalarLength(static_cast<unsigned char>(value));
        const std::size_t safe_length = position_ + length <= text_.size() ? length : 1;
        error("E0001", position_, position_ + safe_length, "invalid character in source");
        advance(safe_length);
    }
    result_.tokens.push_back(
        Token{TokenKind::EndOfFile,
              Span{static_cast<std::uint32_t>(position_), static_cast<std::uint32_t>(position_)},
              {}});
    return result_;
}

} // namespace langc::frontend
