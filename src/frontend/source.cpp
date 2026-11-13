#include "langc/frontend/source.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace langc::frontend {
namespace {

std::size_t utf8SequenceLength(const unsigned char lead) noexcept {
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

bool isContinuation(const unsigned char value) noexcept {
    return value >= 0x80U && value <= 0xBFU;
}

bool validSequence(const std::string_view text, const std::size_t offset,
                   const std::size_t length) noexcept {
    if (offset + length > text.size()) {
        return false;
    }
    const auto lead = static_cast<unsigned char>(text[offset]);
    if (length == 1) {
        return lead < 0x80U;
    }
    if (length == 2) {
        return lead >= 0xC2U && lead <= 0xDFU &&
               isContinuation(static_cast<unsigned char>(text[offset + 1]));
    }
    if (length == 3) {
        const auto second = static_cast<unsigned char>(text[offset + 1]);
        const auto third = static_cast<unsigned char>(text[offset + 2]);
        if (lead == 0xE0U) {
            return second >= 0xA0U && second <= 0xBFU && isContinuation(third);
        }
        if (lead == 0xEDU) {
            return second >= 0x80U && second <= 0x9FU && isContinuation(third);
        }
        return lead >= 0xE1U && lead <= 0xEFU && isContinuation(second) && isContinuation(third);
    }
    if (length == 4) {
        const auto second = static_cast<unsigned char>(text[offset + 1]);
        const auto third = static_cast<unsigned char>(text[offset + 2]);
        const auto fourth = static_cast<unsigned char>(text[offset + 3]);
        if (lead == 0xF0U) {
            return second >= 0x90U && second <= 0xBFU && isContinuation(third) &&
                   isContinuation(fourth);
        }
        if (lead == 0xF4U) {
            return second >= 0x80U && second <= 0x8FU && isContinuation(third) &&
                   isContinuation(fourth);
        }
        return lead >= 0xF1U && lead <= 0xF3U && isContinuation(second) && isContinuation(third) &&
               isContinuation(fourth);
    }
    return false;
}

} // namespace

SourceFile::SourceFile(std::string path, std::vector<char> bytes)
    : path_(std::move(path)), bytes_(std::move(bytes)) {
    line_starts_.push_back(0);
    for (std::size_t index = 0; index < bytes_.size(); ++index) {
        if (bytes_[index] == '\n') {
            line_starts_.push_back(static_cast<std::uint32_t>(index + 1));
        }
    }
}

std::string_view SourceFile::lineText(const std::uint32_t line) const noexcept {
    if (line == 0 || line > line_starts_.size()) {
        return {};
    }
    const std::size_t index = static_cast<std::size_t>(line - 1);
    const std::size_t start = line_starts_[index];
    std::size_t end = index + 1 < line_starts_.size()
                          ? static_cast<std::size_t>(line_starts_[index + 1]) - 1
                          : bytes_.size();
    if (end > start && bytes_[end - 1] == '\r') {
        --end;
    }
    if (start >= bytes_.size()) {
        return {};
    }
    return {bytes_.data() + start, end - start};
}

SourcePosition SourceFile::position(const std::uint32_t offset) const noexcept {
    if (line_starts_.empty()) {
        return {};
    }
    const std::uint32_t bounded = std::min(offset, static_cast<std::uint32_t>(bytes_.size()));
    const auto iterator = std::upper_bound(line_starts_.begin(), line_starts_.end(), bounded);
    std::size_t line_index = iterator == line_starts_.begin()
                                 ? 0
                                 : static_cast<std::size_t>(iterator - line_starts_.begin() - 1);
    if (line_index >= line_starts_.size()) {
        line_index = line_starts_.size() - 1;
    }

    std::uint32_t column = 1;
    std::size_t index = line_starts_[line_index];
    while (index < bounded) {
        const auto value = static_cast<unsigned char>(bytes_[index]);
        if (value == '\t') {
            column = ((column - 1) / 4 + 1) * 4 + 1;
            ++index;
            continue;
        }
        if (value == '\n') {
            break;
        }
        if (value < 0x80U) {
            ++column;
            ++index;
            continue;
        }
        const std::size_t length = utf8SequenceLength(value);
        if (index + length > bounded) {
            ++column;
            break;
        }
        index += length;
        ++column;
    }
    return {static_cast<std::uint32_t>(line_index + 1), column};
}

std::optional<Utf8Error> validateUtf8(const std::string_view text) noexcept {
    std::size_t index = 0;
    while (index < text.size()) {
        const auto lead = static_cast<unsigned char>(text[index]);
        if (lead < 0x80U) {
            ++index;
            continue;
        }
        const std::size_t length = utf8SequenceLength(lead);
        if (!validSequence(text, index, length)) {
            const std::size_t remaining = text.size() - index;
            return Utf8Error{static_cast<std::uint32_t>(index),
                             static_cast<std::uint32_t>(std::min(length, remaining))};
        }
        index += length;
    }
    return std::nullopt;
}

} // namespace langc::frontend
