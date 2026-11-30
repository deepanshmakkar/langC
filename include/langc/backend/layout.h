#pragma once

#include "langc/backend/machine_ir.h"

#include <string>
#include <vector>

namespace langc::backend {

// Deterministic post-allocation block layout. Block IDs are unchanged; assembly emission follows
// Layout::block_order, and branch form is simplified against that order.
void layoutBlocks(machine::Function& function);

[[nodiscard]] std::string branchSimplificationText(const machine::Function& function);

} // namespace langc::backend
