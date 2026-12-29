#pragma once

#include "langc/backend/machine_ir.h"
#include "langc/backend/schedule.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace langc::backend {

enum class AllocatorKind : std::uint8_t { LinearScan, GraphColoring };

struct LiveInterval {
    std::uint32_t vreg = 0;
    std::int32_t start = 0;
    std::int32_t end = 0;
    bool crosses_call = false;
};

struct LivenessResult {
    std::vector<LiveInterval> intervals;
    std::vector<std::set<std::uint32_t>> live_in;
    std::vector<std::set<std::uint32_t>> live_out;
    // Flattened set of values live immediately after each instruction, in block order.
    std::vector<std::set<std::uint32_t>> live_after;
};

struct AllocationOptions {
    std::uint32_t gpr_units = 5;
    std::uint32_t xmm_units = 14;
};

struct AllocationMetrics {
    std::uint32_t spills = 0;
    std::uint32_t moves = 0;
    std::uint32_t iterations = 0;
};

[[nodiscard]] LivenessResult computeLiveness(const machine::Function& function);
[[nodiscard]] machine::Layout allocateLinearScan(const machine::Function& function,
                                                 const LivenessResult& liveness,
                                                 const AllocationOptions& options = {},
                                                 AllocationMetrics* metrics = nullptr);
[[nodiscard]] machine::Layout allocateGraphColoring(const machine::Function& function,
                                                    const LivenessResult& liveness,
                                                    const AllocationOptions& options = {},
                                                    AllocationMetrics* metrics = nullptr);
void verifyAllocation(const machine::Function& function, const LivenessResult& liveness,
                      AllocatorKind kind = AllocatorKind::LinearScan);
[[nodiscard]] std::string allocationReport(const machine::Function& function,
                                           const LivenessResult& liveness);
[[nodiscard]] std::string scheduleDagText(const machine::Function& function);

} // namespace langc::backend
