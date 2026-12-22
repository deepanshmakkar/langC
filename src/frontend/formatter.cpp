#include "langc/frontend/formatter.h"

#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"

#include <algorithm>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace langc::frontend {
namespace {

struct Item {
    enum class Kind : std::uint8_t { token, comment } kind = Kind::token;
    TokenKind token_kind = TokenKind::EndOfFile;
    std::string text;
    std::size_t byte_start = 0;
    std::uint32_t line = 1;
    bool trailing = false;
    std::string trailing_comment;
};

std::string_view tokenText(const TokenKind kind) {
    switch (kind) {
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
    case TokenKind::KwConst:
        return "const";
    case TokenKind::KwLet:
        return "let";
    case TokenKind::KwReturn:
        return "return";
    case TokenKind::KwTrue:
        return "true";
    case TokenKind::KwFalse:
        return "false";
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
    default:
        return {};
    }
}

bool binaryOperator(const TokenKind kind) {
    switch (kind) {
    case TokenKind::Plus:
    case TokenKind::Minus:
    case TokenKind::Star:
    case TokenKind::Slash:
    case TokenKind::Percent:
    case TokenKind::EqEq:
    case TokenKind::NotEq:
    case TokenKind::Lt:
    case TokenKind::Le:
    case TokenKind::Gt:
    case TokenKind::Ge:
    case TokenKind::Amp:
    case TokenKind::AmpAmp:
    case TokenKind::Pipe:
    case TokenKind::PipePipe:
    case TokenKind::Caret:
    case TokenKind::Shl:
    case TokenKind::Shr:
    case TokenKind::Assign:
        return true;
    default:
        return false;
    }
}

bool wordLike(const TokenKind kind) {
    if (kind >= TokenKind::KwModule && kind <= TokenKind::KwSelfType) {
        return true;
    }
    switch (kind) {
    case TokenKind::Identifier:
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::Char:
    case TokenKind::String:
        return true;
    default:
        return false;
    }
}

bool topLevelStart(const TokenKind kind) {
    return kind == TokenKind::KwModule || kind == TokenKind::KwUse || kind == TokenKind::KwConst ||
           kind == TokenKind::KwFn || kind == TokenKind::Hash;
}

class Renderer {
  public:
    explicit Renderer(const SourceFile& source) {
        (void)source;
    }

    void add(const Item& item) {
        items_.push_back(item);
    }

    std::string run() {
        std::stable_sort(items_.begin(), items_.end(), [](const Item& left, const Item& right) {
            return left.byte_start < right.byte_start;
        });
        std::string output;
        std::string line;
        std::size_t column = 0;
        int indent = 0;
        bool top_level_done = false;
        const auto finish = [&]() {
            if (line.empty()) {
                return;
            }
            while (!line.empty() && line.back() == ' ') {
                line.pop_back();
            }
            output += line;
            output += '\n';
            line.clear();
            column = 0;
        };
        const auto start = [&](const bool blank) {
            if (!line.empty()) {
                finish();
            }
            if (blank && !output.empty() && output.back() != '\n') {
                output += '\n';
            } else if (blank && !output.empty() && output.size() >= 2 &&
                       output[output.size() - 2] != '\n') {
                output += '\n';
            }
            line.assign(static_cast<std::size_t>(indent) * 4, ' ');
            column = static_cast<std::size_t>(indent) * 4;
        };
        const auto append = [&](const std::string& text) {
            line += text;
            column += text.size();
        };
        const auto separate = [&]() {
            if (!line.empty() && line.back() != ' ') {
                append(" ");
            }
        };
        TokenKind previous = TokenKind::EndOfFile;
        for (const Item& item : items_) {
            if (item.kind == Item::Kind::comment) {
                if (item.trailing) {
                    if (line.empty()) {
                        start(false);
                    } else if (column + 2 + item.text.size() > 100 && column > 4) {
                        finish();
                        start(false);
                    } else {
                        append("  ");
                    }
                    append(item.text);
                } else {
                    start(false);
                    append(item.text);
                }
                finish();
                previous = TokenKind::EndOfFile;
                continue;
            }
            const TokenKind kind = item.token_kind;
            if (topLevelStart(kind) && top_level_done) {
                finish();
                if (!output.empty() && output.back() == '\n') {
                    output += '\n';
                }
                top_level_done = false;
            }
            if (kind == TokenKind::RBrace) {
                finish();
                indent = std::max(0, indent - 1);
                start(false);
                append("}");
                if (indent == 0) {
                    top_level_done = true;
                }
                previous = kind;
                continue;
            }
            if (line.empty()) {
                start(false);
            }
            const bool no_space_before =
                previous == TokenKind::EndOfFile || previous == TokenKind::Hash ||
                previous == TokenKind::LBracket || previous == TokenKind::LParen ||
                previous == TokenKind::Dot || previous == TokenKind::ColonColon;
            if (!no_space_before &&
                (wordLike(kind) || binaryOperator(kind) || kind == TokenKind::Arrow ||
                 kind == TokenKind::FatArrow || (kind == TokenKind::LBrace && !line.empty()))) {
                separate();
            }
            if (column + item.text.size() > 100 && column > 4) {
                finish();
                start(false);
            }
            append(item.text);
            if (binaryOperator(kind) || kind == TokenKind::Arrow || kind == TokenKind::FatArrow ||
                kind == TokenKind::Comma || kind == TokenKind::Colon) {
                separate();
            }
            if (!item.trailing_comment.empty()) {
                if (column + 2 + item.trailing_comment.size() > 100 && column > 4) {
                    finish();
                    start(false);
                    line += item.trailing_comment;
                    column += item.trailing_comment.size();
                } else {
                    append("  ");
                    append(item.trailing_comment);
                }
            }
            if (kind == TokenKind::LBrace) {
                finish();
                ++indent;
            } else if (kind == TokenKind::Semicolon) {
                finish();
            }
            previous = kind;
        }
        finish();
        while (output.size() >= 2 && output[output.size() - 2] == '\n' && output.back() == '\n') {
            output.pop_back();
        }
        return output;
    }

  private:
    std::vector<Item> items_;
};

} // namespace

std::string formatSource(const SourceFile& source, DiagnosticSink& diagnostics) {
    const LexResult lexed = Lexer(source, diagnostics).run();
    if (diagnostics.hasErrors()) {
        return {};
    }
    Parser parser(lexed.tokens, source.path(), diagnostics);
    (void)parser.parse();
    if (diagnostics.hasErrors()) {
        return {};
    }
    diagnostics.finalize();
    if (diagnostics.hasErrors()) {
        return {};
    }
    struct AttachedComment {
        std::uint32_t token_start = 0;
        std::string text;
    };
    std::vector<AttachedComment> attached;
    for (const Trivia& trivia : lexed.trivia) {
        if (trivia.kind == TriviaKind::whitespace) {
            continue;
        }
        const auto preceding =
            std::find_if(lexed.tokens.rbegin(), lexed.tokens.rend(), [&](const Token& token) {
                return token.kind != TokenKind::EndOfFile &&
                       token.span.byte_start < trivia.span.byte_start;
            });
        if (preceding == lexed.tokens.rend() || source.position(preceding->span.byte_start).line !=
                                                    source.position(trivia.span.byte_start).line) {
            continue;
        }
        const std::uint32_t next_start = preceding == lexed.tokens.rbegin()
                                             ? std::numeric_limits<std::uint32_t>::max()
                                             : (preceding - 1)->span.byte_start;
        if (next_start < std::numeric_limits<std::uint32_t>::max() &&
            source.position(next_start).line == source.position(trivia.span.byte_start).line) {
            continue;
        }
        attached.push_back({preceding->span.byte_start, std::string(source.text(trivia.span))});
    }
    Renderer renderer(source);
    for (const Token& token : lexed.tokens) {
        if (token.kind == TokenKind::EndOfFile) {
            continue;
        }
        const std::string_view text = tokenText(token.kind);
        Item item;
        item.kind = Item::Kind::token;
        item.token_kind = token.kind;
        item.text = text.empty() ? std::string(token.text) : std::string(text);
        item.byte_start = token.span.byte_start;
        item.line = source.position(token.span.byte_start).line;
        item.trailing = false;
        for (const AttachedComment& comment : attached) {
            if (comment.token_start == token.span.byte_start) {
                item.trailing_comment = comment.text;
            }
        }
        renderer.add(item);
    }
    for (const Trivia& trivia : lexed.trivia) {
        if (trivia.kind == TriviaKind::whitespace) {
            continue;
        }
        const bool attached_to_token =
            std::any_of(attached.begin(), attached.end(), [&](const AttachedComment& comment) {
                return comment.text == std::string(source.text(trivia.span));
            });
        if (attached_to_token) {
            continue;
        }
        Item item;
        item.kind = Item::Kind::comment;
        item.text = std::string(source.text(trivia.span));
        item.byte_start = trivia.span.byte_start;
        item.line = source.position(trivia.span.byte_start).line;
        item.trailing = false;
        renderer.add(item);
    }
    return renderer.run();
}

} // namespace langc::frontend
