#include "langc/sema/hir.h"

#include <cstddef>
#include <vector>

namespace langc::sema {

const char* typeName(const TypeKind type) noexcept {
    switch (type) {
    case TypeKind::I32:
        return "i32";
    case TypeKind::I8:
        return "i8";
    case TypeKind::I16:
        return "i16";
    case TypeKind::I64:
        return "i64";
    case TypeKind::Isize:
        return "isize";
    case TypeKind::U8:
        return "u8";
    case TypeKind::U16:
        return "u16";
    case TypeKind::U32:
        return "u32";
    case TypeKind::U64:
        return "u64";
    case TypeKind::Usize:
        return "usize";
    case TypeKind::F32:
        return "f32";
    case TypeKind::F64:
        return "f64";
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
        if (expression.for_init) {
            release(expression.for_init->expr);
        }
        if (expression.for_step) {
            release(expression.for_step->expr);
        }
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
