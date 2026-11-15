#pragma once

#include "langc/frontend/diagnostic.h"
#include "langc/mir/mir.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace langc::analysis {

struct Loan {
    std::uint32_t id = mir::kNoValue;
    mir::MirPlace place;
    bool mutable_loan = false;
    std::uint32_t origin_block = 0;
    std::uint32_t origin_instruction = 0;
    std::uint32_t parent = mir::kNoValue;
    frontend::Span span;
    bool parameter_loan = false;
    bool static_loan = false;
    std::uint32_t parameter = mir::kNoValue;
    std::uint32_t carrier = mir::kNoValue;
    std::uint32_t region = mir::kNoValue;
};

struct BorrowDiagnostic {
    std::string code;
    frontend::Span span;
    std::string message;
    std::string file;
    std::vector<frontend::DiagnosticLabel> labels;
    std::vector<std::string> notes;
};

struct Region {
    std::uint32_t id = mir::kNoValue;
    std::set<std::uint32_t> points;
};

struct RegionConstraint {
    std::uint32_t shorter = mir::kNoValue;
    std::uint32_t longer = mir::kNoValue;
    frontend::Span span;
};

struct BorrowReport {
    std::vector<BorrowDiagnostic> diagnostics;
    std::vector<Loan> loans;
    std::vector<Region> regions;
    std::vector<RegionConstraint> constraints;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> outlives;
    std::size_t carriers = 0;
};

// M6 loan provenance, NLL carrier liveness, place-overlap/conflict checks,
// reborrow suspension and reference escape validation. Operates on typed MIR.
[[nodiscard]] BorrowReport analyzeBorrowing(mir::MirProgram& program);

} // namespace langc::analysis
