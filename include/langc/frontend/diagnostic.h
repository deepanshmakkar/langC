#pragma once

#include "langc/frontend/source.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace langc::frontend {

enum class Severity : std::uint8_t { warning, error };

struct DiagnosticLabel {
    Span span;
    std::string message;
};

struct Diagnostic {
    std::string file;
    Severity severity = Severity::error;
    std::string code;
    std::string message;
    Span primary;
    std::vector<DiagnosticLabel> labels;
    std::vector<std::string> notes;
    std::optional<std::string> help;
};

class DiagnosticSink final {
  public:
    void add(Diagnostic diagnostic);
    void finalize();

    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept {
        return diagnostics_;
    }

    [[nodiscard]] bool hasErrors() const noexcept;
    [[nodiscard]] bool capped() const noexcept {
        return capped_;
    }

  private:
    std::vector<Diagnostic> diagnostics_;
    bool capped_ = false;
};

[[nodiscard]] std::string formatHuman(const Diagnostic& diagnostic, const SourceFile* source);
[[nodiscard]] std::string formatJson(const std::vector<Diagnostic>& diagnostics,
                                     const std::vector<SourceFile>& sources);

} // namespace langc::frontend
