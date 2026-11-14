#include "langc/analysis/ownership.h"

#include <stdexcept>

namespace langc::analysis {
namespace {

void verifyCopyOnly(const mir::MirProgram& program) {
    for (const mir::MirFunction& function : program.functions) {
        for (const mir::MirLocal& local : function.locals) {
            if (local.type != sema::TypeKind::I32 && local.type != sema::TypeKind::Bool) {
                throw std::runtime_error("non-Copy local in M4 ownership stage");
            }
        }
        for (const mir::MirBlock& block : function.blocks) {
            for (const mir::MirInst& inst : block.instructions) {
                switch (inst.kind) {
                case mir::MirInst::Kind::ConstInt:
                case mir::MirInst::Kind::ConstBool:
                case mir::MirInst::Kind::Unary:
                case mir::MirInst::Kind::Binary:
                case mir::MirInst::Kind::Call:
                case mir::MirInst::Kind::Copy:
                case mir::MirInst::Kind::Cast:
                    break;
                default:
                    throw std::runtime_error("unsupported ownership construct in M4");
                }
            }
        }
    }
}

} // namespace

void checkBorrowing(const mir::MirProgram& program) {
    // M4 has no references; reject anything outside the explicit Copy-only subset.
    verifyCopyOnly(program);
}

void checkDrops(const mir::MirProgram& program) {
    // M4 has no destructors; reject anything outside the explicit Copy-only subset.
    verifyCopyOnly(program);
}

} // namespace langc::analysis
