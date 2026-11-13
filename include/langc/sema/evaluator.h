#pragma once

#include "langc/sema/hir.h"

#include <cstdint>
#include <string>
#include <vector>

namespace langc::sema {

struct Value {
    TypeKind type = TypeKind::Unit;
    std::int32_t integer = 0;
    bool boolean = false;
};

struct EvalResult {
    bool ok = false;
    Value value;
    std::string trap;
};

[[nodiscard]] EvalResult evaluate(const HirProgram& program, const std::string& function,
                                  const std::vector<Value>& arguments = {});

} // namespace langc::sema
