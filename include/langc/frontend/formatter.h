#pragma once

#include "langc/frontend/diagnostic.h"
#include "langc/frontend/source.h"

#include <optional>
#include <string>

namespace langc::frontend {

[[nodiscard]] std::string formatSource(const SourceFile& source, DiagnosticSink& diagnostics);

} // namespace langc::frontend
