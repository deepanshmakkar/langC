#include "langc/frontend/frontend.h"

#include "langc/frontend/lexer.h"
#include "langc/frontend/limits.h"
#include "langc/frontend/parser.h"

#include <cstdint>
#include <fstream>
#include <ios>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace langc::frontend {

bool FrontendResult::hasErrors() const noexcept {
    for (const Diagnostic& diagnostic : diagnostics) {
        if (diagnostic.severity == Severity::error) {
            return true;
        }
    }
    return false;
}

FrontendResult analyzeFile(const std::string& path) {
    FrontendResult result;
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        result.io_error = "cannot read `" + path + "`";
        return result;
    }

    input.seekg(0, std::ios::end);
    const std::streamoff length = input.tellg();
    if (length < 0) {
        result.io_error = "cannot determine the size of `" + path + "`";
        return result;
    }
    const auto size = static_cast<std::uint64_t>(length);
    if (size > kMaxSourceBytes) {
        Diagnostic diagnostic;
        diagnostic.file = path;
        diagnostic.severity = Severity::error;
        diagnostic.code = "E0704";
        diagnostic.message = "source file exceeds the 16 MiB limit";
        diagnostic.primary = Span{0, 0};
        result.diagnostics.push_back(std::move(diagnostic));
        return result;
    }

    input.seekg(0, std::ios::beg);
    std::vector<char> bytes(static_cast<std::size_t>(size));
    if (size != 0) {
        input.read(bytes.data(), static_cast<std::streamsize>(size));
    }
    if (!input) {
        result.io_error = "cannot read `" + path + "`";
        return result;
    }

    result.source = std::make_unique<SourceFile>(path, std::move(bytes));
    if (const auto invalid = validateUtf8(result.source->text()); invalid.has_value()) {
        Diagnostic diagnostic;
        diagnostic.file = path;
        diagnostic.severity = Severity::error;
        diagnostic.code = "E0001";
        diagnostic.message = "source is not valid UTF-8";
        diagnostic.primary = Span{invalid->offset, invalid->offset + invalid->length};
        result.diagnostics.push_back(std::move(diagnostic));
        return result;
    }

    DiagnosticSink diagnostics;
    Lexer lexer(*result.source, diagnostics);
    LexResult lexed = lexer.run();
    if (diagnostics.hasErrors()) {
        diagnostics.finalize();
        result.diagnostics = diagnostics.diagnostics();
        return result;
    }

    Parser parser(lexed.tokens, path, diagnostics);
    result.program = std::make_unique<Program>(parser.parse());
    diagnostics.finalize();
    result.diagnostics = diagnostics.diagnostics();
    return result;
}

} // namespace langc::frontend
