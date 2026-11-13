#pragma once

#include "langc/mir/mir.h"

namespace langc::analysis {

// M4 has no borrows or non-Copy drops in the accepted subset. These stages are
// explicit so the pipeline and later milestones keep a stable boundary.
void checkBorrowing(const mir::MirProgram&);
void checkDrops(const mir::MirProgram&);

} // namespace langc::analysis
