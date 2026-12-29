#pragma once

#include "langc/ssa/typed_ir.h"

#include <cstdint>
#include <vector>

namespace langc::typed_ssa {

struct Layout {
    bool known = false;
    std::int64_t size = 0;
    std::int64_t align = 1;
    std::vector<std::int64_t> field_offsets;
};

// Total structural layout; known=false on overflow (never a wrapped value).
[[nodiscard]] Layout layoutOf(const Type& type);

// Provenance-aware checks: field/element/offset arithmetic, enum variant proofs
// and aggregate copy/move disjointness. Runs after the structural pass.
void verifyProvenance(const Function& function, const CfgAnalysis& cfg);

} // namespace langc::typed_ssa
