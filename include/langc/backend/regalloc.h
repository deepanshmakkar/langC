#pragma once

#include "langc/backend/machine_ir.h"
#include "langc/backend/schedule.h"

#include <cstdint>
#include <vector>

namespace langc::backend {

struct LiveInterval {
    std::uint32_t vreg = 0;
    std::int32_t start = 0;
    std::int32_t end = 0;
    bool crosses_call = false;
};

struct LivenessResult {
    std::vector<LiveInterval> intervals;
};

struct AllocationOptions {
    std::uint32_t gpr_units = 5;
    std::uint32_t xmm_units = 14;
};

[[nodiscard]] LivenessResult computeLiveness(const machine::Function& function);
[[nodiscard]] machine::Layout allocateLinearScan(const machine::Function& function,
                                                 const LivenessResult& liveness,
                                                 const AllocationOptions& options = {});
void verifyAllocation(const machine::Function& function, const LivenessResult& liveness);
[[nodiscard]] std::string allocationReport(const machine::Function& function,
                                           const LivenessResult& liveness);
[[nodiscard]] std::string scheduleDagText(const machine::Function& function);

} // namespace langc::backend
