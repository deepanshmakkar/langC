#pragma once

#include <string>
#include <string_view>

namespace langc::support {

enum class ErrorKind {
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
