#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace langc::frontend {

struct SourcePosition {
    std::uint32_t line = 1;
    std::uint32_t column = 1;
};

struct Span {
    std::uint32_t byte_start = 0;
    std::uint32_t byte_end = 0;
};

class SourceFile final {
  public:
    SourceFile(std::string path, std::vector<char> bytes);

    [[nodiscard]] const std::string& path() const noexcept {
        return path_;
    }

    [[nodiscard]] std::string_view text() const noexcept {
        if (bytes_.empty()) {
            return {};
        }
        return {bytes_.data(), bytes_.size()};
    }

    [[nodiscard]] std::string_view text(Span span) const noexcept {
        return text().substr(span.byte_start, span.byte_end - span.byte_start);
    }

    [[nodiscard]] std::string_view lineText(std::uint32_t line) const noexcept;
    [[nodiscard]] SourcePosition position(std::uint32_t offset) const noexcept;
    [[nodiscard]] std::uint32_t lineCount() const noexcept {
        return static_cast<std::uint32_t>(line_starts_.size());
    }

  private:
    std::string path_;
    std::vector<char> bytes_;
    std::vector<std::uint32_t> line_starts_;
};

struct Utf8Error {
    std::uint32_t offset = 0;
    std::uint32_t length = 1;
};

[[nodiscard]] std::optional<Utf8Error> validateUtf8(std::string_view text) noexcept;

} // namespace langc::frontend
