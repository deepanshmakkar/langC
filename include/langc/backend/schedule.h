#pragma once

#include "langc/backend/machine_ir.h"

namespace langc::backend {

struct ScheduleOptions {
    bool enabled = true;
};

void schedule(machine::Program& program, const ScheduleOptions& options = {});
[[nodiscard]] std::string scheduleDagText(const machine::Function& function);

} // namespace langc::backend
