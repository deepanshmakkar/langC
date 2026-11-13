#include "langc/sema/hir.h"

#include <cstddef>
#include <vector>

namespace langc::sema {

const char* typeName(const TypeKind type) noexcept {
    switch (type) {
    case TypeKind::I32:
        return "i32";
    case TypeKind::Bool:
        return "bool";
    case TypeKind::Unit:
        return "unit";
    case TypeKind::Never:
        return "never";
    case TypeKind::Error:
        return "error";
    }
    return "error";
}

HirExpr::~HirExpr() {
    std::vector<HirExpr*> pending;
    const auto release = [&pending](std::unique_ptr<HirExpr>& expression) {
        if (expression) {
            pending.push_back(expression.release());
        }
    };
    const auto push_children = [&release](HirExpr& expression) {
        release(expression.operand);
        release(expression.lhs);
        release(expression.rhs);
        release(expression.condition);
        for (std::unique_ptr<HirExpr>& argument : expression.arguments) {
            release(argument);
        }
    };

    push_children(*this);
    while (!pending.empty()) {
        HirExpr* expression = pending.back();
        pending.pop_back();
        push_children(*expression);
        delete expression;
    }
}

} // namespace langc::sema
