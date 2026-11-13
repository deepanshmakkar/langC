#pragma once

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/source.h"
#include "langc/sema/hir.h"

#include <memory>
#include <vector>

namespace langc::sema {

struct SemaResult {
    std::unique_ptr<HirProgram> program;
    std::vector<frontend::Diagnostic> diagnostics;

    [[nodiscard]] bool hasErrors() const noexcept;
};

[[nodiscard]] SemaResult analyze(const frontend::Program& program,
                                 const frontend::SourceFile& source);

} // namespace langc::sema
