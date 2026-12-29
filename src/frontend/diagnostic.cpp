#include "langc/frontend/diagnostic.h"

#include "langc/frontend/limits.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace langc::frontend {
namespace {

std::string_view severityName(const Severity severity) noexcept {
    return severity == Severity::warning ? "warning" : "error";
}

std::string expandTabs(const std::string_view line) {
    std::string expanded;
    expanded.reserve(line.size());
    std::uint32_t column = 1;
    std::size_t index = 0;
    while (index < line.size()) {
        const auto value = static_cast<unsigned char>(line[index]);
        if (value == '\t') {
            const std::uint32_t spaces = 4U - ((column - 1U) % 4U);
            expanded.append(spaces, ' ');
            column += spaces;
            ++index;
            continue;
        }
        if (value < 0x80U) {
            expanded.push_back(line[index]);
            ++column;
            ++index;
            continue;
        }
        std::size_t length = 1;
        if (value >= 0xC2U && value <= 0xDFU) {
            length = 2;
        } else if (value >= 0xE0U && value <= 0xEFU) {
            length = 3;
        } else if (value >= 0xF0U && value <= 0xF4U) {
            length = 4;
        }
        if (index + length > line.size()) {
            length = 1;
        }
        expanded.append(line.substr(index, length));
        ++column;
        index += length;
    }
    return expanded;
}

std::string jsonEscape(const std::string_view value) {
    std::string escaped;
    escaped.reserve(value.size() + 8);
    constexpr char hex[] = "0123456789abcdef";
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            escaped += "\\\"";
            break;
        case '\\':
            escaped += "\\\\";
            break;
        case '\b':
            escaped += "\\b";
            break;
        case '\f':
            escaped += "\\f";
            break;
        case '\n':
            escaped += "\\n";
            break;
        case '\r':
            escaped += "\\r";
            break;
        case '\t':
            escaped += "\\t";
            break;
        default:
            if (byte < 0x20U) {
                escaped += "\\u00";
                escaped += hex[(byte >> 4U) & 0x0FU];
                escaped += hex[byte & 0x0FU];
            } else {
                escaped += character;
            }
            break;
        }
    }
    return escaped;
}

std::string spanJson(const std::string& file, const Span span, const SourceFile* source) {
    SourcePosition start{};
    SourcePosition end{};
    if (source != nullptr) {
        start = source->position(span.byte_start);
        end = source->position(span.byte_end);
    }
    std::ostringstream out;
    out << "{\"file\":\"" << jsonEscape(file) << "\",\"byte_start\":" << span.byte_start
        << ",\"byte_end\":" << span.byte_end << ",\"start\":{\"line\":" << start.line
        << ",\"column\":" << start.column << "},\"end\":{\"line\":" << end.line
        << ",\"column\":" << end.column << "}}";
    return out.str();
}

} // namespace

void DiagnosticSink::add(Diagnostic diagnostic) {
    if (capped_) {
        return;
    }
    if (diagnostics_.size() < kMaxDiagnostics) {
        diagnostics_.push_back(std::move(diagnostic));
        return;
    }
    Diagnostic cap;
    cap.file = diagnostic.file;
    cap.severity = Severity::error;
    cap.code = "E0705";
    cap.message = "too many diagnostics; only the first 99 are shown";
    cap.primary = diagnostic.primary;
    diagnostics_.back() = std::move(cap);
    capped_ = true;
}

void DiagnosticSink::finalize() {
    if (diagnostics_.empty()) {
        return;
    }
    Diagnostic cap;
    bool has_cap = false;
    if (capped_) {
        cap = std::move(diagnostics_.back());
        diagnostics_.pop_back();
        has_cap = true;
    }
    std::stable_sort(diagnostics_.begin(), diagnostics_.end(),
                     [](const Diagnostic& lhs, const Diagnostic& rhs) {
                         if (lhs.primary.byte_start != rhs.primary.byte_start) {
                             return lhs.primary.byte_start < rhs.primary.byte_start;
                         }
                         if (lhs.code != rhs.code) {
                             return lhs.code < rhs.code;
                         }
                         return lhs.message < rhs.message;
                     });
    if (has_cap) {
        diagnostics_.push_back(std::move(cap));
    }
}

bool DiagnosticSink::hasErrors() const noexcept {
    return std::any_of(diagnostics_.begin(), diagnostics_.end(), [](const Diagnostic& diagnostic) {
        return diagnostic.severity == Severity::error;
    });
}

std::string formatHuman(const Diagnostic& diagnostic, const SourceFile* source) {
    if (source == nullptr) {
        std::ostringstream out;
        out << diagnostic.file << ": " << severityName(diagnostic.severity) << '['
            << diagnostic.code << "]: " << diagnostic.message << '\n';
        for (const std::string& note : diagnostic.notes) {
            out << "   = note: " << note << '\n';
        }
        if (diagnostic.help.has_value()) {
            out << "   = help: " << *diagnostic.help << '\n';
        }
        return out.str();
    }
    SourcePosition position{};
    if (source != nullptr) {
        position = source->position(diagnostic.primary.byte_start);
    }
    std::ostringstream out;
    out << diagnostic.file << ':' << position.line << ':' << position.column << ": "
        << severityName(diagnostic.severity) << '[' << diagnostic.code
        << "]: " << diagnostic.message << '\n';
    out << "  --> " << diagnostic.file << ':' << position.line << ':' << position.column << '\n';
    if (source != nullptr) {
        const std::string line = expandTabs(source->lineText(position.line));
        const std::string line_number = std::to_string(position.line);
        const std::size_t width = line_number.size();
        out << std::string(width + 1U, ' ') << "|\n";
        out << std::setw(static_cast<int>(width)) << position.line << " | " << line << '\n';
        std::uint32_t caret_width = 1;
        const SourcePosition end = source->position(diagnostic.primary.byte_end);
        if (end.line == position.line && end.column > position.column) {
            caret_width = end.column - position.column;
        }
        out << std::string(width + 1U, ' ') << "| "
            << std::string(static_cast<std::size_t>(position.column - 1U), ' ')
            << std::string(caret_width, '^') << '\n';
    }
    for (const std::string& note : diagnostic.notes) {
        out << "   = note: " << note << '\n';
    }
    if (diagnostic.help.has_value()) {
        out << "   = help: " << *diagnostic.help << '\n';
    }
    return out.str();
}

std::string formatJson(const std::vector<Diagnostic>& diagnostics,
                       const std::vector<SourceFile>& sources) {
    std::ostringstream out;
    out << "{\"schema_version\":1,\"diagnostics\":[";
    for (std::size_t index = 0; index < diagnostics.size(); ++index) {
        if (index != 0) {
            out << ',';
        }
        const Diagnostic& diagnostic = diagnostics[index];
        const SourceFile* source = nullptr;
        for (const SourceFile& candidate : sources) {
            if (candidate.path() == diagnostic.file) {
                source = &candidate;
                break;
            }
        }
        out << "{\"severity\":\"" << severityName(diagnostic.severity) << "\",\"code\":\""
            << jsonEscape(diagnostic.code) << "\",\"message\":\"" << jsonEscape(diagnostic.message)
            << "\",\"primary_span\":" << spanJson(diagnostic.file, diagnostic.primary, source)
            << ",\"labels\":[";
        for (std::size_t label_index = 0; label_index < diagnostic.labels.size(); ++label_index) {
            if (label_index != 0) {
                out << ',';
            }
            const DiagnosticLabel& label = diagnostic.labels[label_index];
            out << "{\"span\":" << spanJson(diagnostic.file, label.span, source)
                << ",\"message\":\"" << jsonEscape(label.message) << "\"}";
        }
        out << "],\"notes\":[";
        for (std::size_t note_index = 0; note_index < diagnostic.notes.size(); ++note_index) {
            if (note_index != 0) {
                out << ',';
            }
            out << '"' << jsonEscape(diagnostic.notes[note_index]) << '"';
        }
        out << "],\"help\":";
        if (diagnostic.help.has_value()) {
            out << '"' << jsonEscape(*diagnostic.help) << '"';
        } else {
            out << "null";
        }
        out << '}';
    }
    out << "]}";
    return out.str();
}

} // namespace langc::frontend
