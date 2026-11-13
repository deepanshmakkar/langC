#pragma once

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/source.h"

#include <memory>
#include <string>
#include <vector>

namespace langc::frontend {

struct FrontendResult {
    std::unique_ptr<SourceFile> source;
    std::unique_ptr<Program> program;
    std::vector<Diagnostic> diagnostics;
    std::string io_error;

    [[nodiscard]] bool hasErrors() const noexcept;
};

[[nodiscard]] FrontendResult analyzeFile(const std::string& path);

} // namespace langc::frontend
