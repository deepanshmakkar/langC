#include "langc/analysis/ownership.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <stdexcept>

int main() {
    langc::mir::MirProgram program;
    program.functions.emplace_back();
    langc::mir::MirFunction& function = program.functions.back();
    function.locals.push_back({0, langc::sema::TypeKind::I32, "x", false});
    function.blocks.emplace_back();
    function.blocks.back().terminator.kind = langc::mir::MirTerminator::Kind::Return;
    function.blocks.back().terminator.has_value = false;
    langc::analysis::checkBorrowing(program);
    langc::analysis::checkDrops(program);

    langc::mir::MirInst invalid;
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    invalid.kind = static_cast<langc::mir::MirInst::Kind>(99);
    function.blocks.back().instructions.push_back(invalid);
    bool rejected = false;
    try {
        langc::analysis::checkBorrowing(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    rejected = false;
    try {
        langc::analysis::checkDrops(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    langc::mir::MirProgram non_copy;
    non_copy.functions.emplace_back();
    non_copy.functions.back().locals.push_back(
        {0, langc::sema::TypeKind::Unit, "unit_local", false});
    non_copy.functions.back().blocks.emplace_back();
    non_copy.functions.back().blocks.back().terminator.kind =
        langc::mir::MirTerminator::Kind::Return;
    non_copy.functions.back().blocks.back().terminator.has_value = false;
    for (const auto check : {langc::analysis::checkBorrowing, langc::analysis::checkDrops}) {
        rejected = false;
        try {
            check(non_copy);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
    }
    return 0;
}
