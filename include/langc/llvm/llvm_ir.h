#pragma once

#include "langc/ssa/ssa.h"

#include <string>

namespace langc::llvm_ir {

[[nodiscard]] std::string emit(const ssa::SsaProgram& program);

} // namespace langc::llvm_ir
