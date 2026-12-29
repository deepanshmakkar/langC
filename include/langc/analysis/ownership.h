#pragma once

#include "langc/frontend/diagnostic.h"
#include "langc/mir/mir.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace langc::analysis {

struct InitializationDiagnostic {
    std::string code;
    std::uint32_t local = mir::kNoValue;
    frontend::Span span;
    std::string message;
    std::string file;
    std::vector<frontend::DiagnosticLabel> labels;
    std::vector<std::string> notes;
};

struct DropFlag {
    std::uint32_t local = mir::kNoValue;
    bool parameter_initialized = false;
};

struct InitializationReport {
    std::vector<InitializationDiagnostic> diagnostics;
    std::vector<DropFlag> flags;
    std::size_t drop_flags = 0;
    std::size_t inserted_drops = 0;
};

// M5 definite-initialization powerset fixed point, drop-flag accounting and
// normal-path drop insertion. The pass is idempotent per function.
[[nodiscard]] InitializationReport analyzeInitialization(mir::MirProgram& program,
                                                         bool elaborate_drops = true);

// Compatibility boundaries retained for M4 tests; new callers use
// analyzeBorrowing/analyzeInitialization directly.
void checkBorrowing(const mir::MirProgram&);
void checkDrops(const mir::MirProgram&);

} // namespace langc::analysis
