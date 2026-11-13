#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace langc::support {

enum class ErrorKind : std::uint8_t {
    source,
    configuration,
    toolchain,
    internal,
};

struct Error {
    ErrorKind kind;
    std::string message;
};

[[nodiscard]] std::string_view to_string(ErrorKind kind) noexcept;

} // namespace langc::support
