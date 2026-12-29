#pragma once

#include "langc/backend/machine_ir.h"
#include "langc/ssa/typed_ir.h"

namespace langc::backend {

class Unsupported : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

[[nodiscard]] machine::Program select(const typed_ssa::Program& program);
[[nodiscard]] std::string emitAssembly(const machine::Program& program, bool hosted_entry,
                                       bool debug_info = false);
[[nodiscard]] std::string mangleFunction(const std::string& name);

} // namespace langc::backend
