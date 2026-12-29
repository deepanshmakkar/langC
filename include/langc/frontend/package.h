#pragma once

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/source.h"

#include <optional>
#include <string>
#include <vector>

namespace langc::frontend {

struct Package {
    Program program;
    std::vector<SourceFile> sources;
    std::vector<Diagnostic> diagnostics;
    bool ok = false;
};

// Loads the root source and every module reached from its `use` declarations.
// `module_root` is required for non-bundled module files (SCOPE 9.1 / Language Spec 14).
[[nodiscard]] Package loadPackage(const std::string& root_path,
                                  const std::optional<std::string>& module_root);

} // namespace langc::frontend
