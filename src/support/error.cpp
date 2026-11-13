#include "langc/support/error.h"

namespace langc::support {

std::string_view to_string(const ErrorKind kind) noexcept {
    switch (kind) {
    case ErrorKind::source:
        return "source";
    case ErrorKind::configuration:
        return "configuration";
    case ErrorKind::toolchain:
        return "toolchain";
    case ErrorKind::internal:
        return "internal";
    }
    return "unknown";
}

} // namespace langc::support
