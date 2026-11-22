#include "langc/ssa/opt.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace langc::ssa::opt {
namespace {

using sema::HirExpr;
using sema::TypeKind;

// ---------------------------------------------------------------- contracts

const std::vector<PassContract>& contractTable() {
    static const std::vector<PassContract> table = {
        {"sccp", "m9.sccp.1", "valid SSA, CFG analysis",
         "all reachable values hold a sound Unknown/Constant/Overdefined fact", "definitions",
         "dominators, liveness, use-def, value numbering",
         "values, CFG (block removal), phi inputs",
         "Sparse constant propagation over a monotone Unknown/Constant/Overdefined lattice. A "
         "fact is a conservative over-approximation of every executable path, so a Constant is "
         "only recorded when every path agrees; branches fold only on proven constants and trap "
         "paths are never discarded.",
         "testSccpFoldsBranchAndBlocks, testSccpFoldsEqualArmPhi, "
         "testSccpKeepsEdgelessComparisonBranch, testParamPhiIsNotFolded"},
        {"constant-fold", "m9.fold.1", "valid SSA, typed constants",
         "folded values match the "
         "runtime evaluation of the same operation",
         "definitions", "value numbering, use-def", "instructions only",
         "Folds typed integer/boolean operations with the exact runtime trap rules: a fold is "
         "performed only when the runtime helper cannot trap (overflow, division by zero, "
         "INT_MIN/-1, INT_MIN negation).",
         "testConstantFoldKeepsTraps"},
        {"instruction-combine", "m9.combine.1", "valid SSA",
         "rewrites preserve the value and "
         "the trap behaviour of the replaced operation",
         "definitions", "value numbering, use-def", "instructions only",
         "Local algebraic identities (0+x, x+0, x-0, x*1, 0*x, x*0) plus folding of "
         "boolean equality/inequality whose operands are both constant. No reassociation, "
         "distribution, double negation "
         "folding or signed-zero/NaN assumptions.",
         "testInstructionCombineIdentities"},
        {"cfg-prune", "m9.cfg.1", "valid CFG",
         "every remaining block is reachable from entry; "
         "phi inputs reference remaining predecessors",
         "control flow", "all CFG analyses", "CFG, block ids, phi inputs",
         "Removes blocks unreachable from the entry, drops their phi inputs and renumbers block "
         "ids to indices. Preserves trap paths and reachability semantics.",
         "testSccpFoldsBranchAndBlocks, testDeadPhiKeepsIncoming"},
        {"cfg-merge", "m9.cfg.2", "valid CFG, phi edge sets",
         "merged blocks keep one "
         "predecessor edge each with repaired phi inputs",
         "control flow", "all CFG analyses", "CFG, block ids, phi inputs",
         "Merges single-predecessor/single-successor blocks and repairs edge-indexed phi inputs. "
         "Preserves trap paths.",
         "testSccpFoldsBranchAndBlocks"},
        {"dce", "m9.dce.1", "use-def, side-effect metadata",
         "every removed instruction was pure "
         "and unused; all traps, calls and terminators remain",
         "definitions", "use-def, liveness", "instructions only",
         "Removes unused pure instructions; calls, terminators, phi inputs and every may-trap "
         "operation (Neg, Add/Subtract/Multiply, Divide, Remainder) are roots.",
         "testDceKeepsCallsAndReturns, testDeadTrapsSurvive, testDeadPhiKeepsIncoming"},
        {"cfg-prune-final", "m9.cfg.3", "valid CFG",
         "every remaining block is reachable from entry; phi inputs reference remaining "
         "predecessors",
         "control flow", "all CFG analyses", "CFG, block ids, phi inputs",
         "Final unreachable-block removal after value passes; same rules as cfg-prune, kept as a "
         "distinct identity so pass reports and failure dumps name the exact stage.",
         "testSccpFoldsBranchAndBlocks"},
        {"gvn", "m9.gvn.1", "dominators, value numbering",
         "merged values are dominated by their "
         "leader and compute the same expression",
         "definitions", "value numbering, use-def", "instructions only",
         "Dominator-scoped value numbering of pure constants, unary, binary and cast "
         "instructions. Calls are never merged; memory facts are not involved in this IR.",
         "testGvnDominatorScoped, testGvnMergesDominatedRuns"},
    };
    return table;
}

const PassContract& contract(const std::string& name) {
    const auto& table = contractTable();
    const auto it = std::find_if(table.begin(), table.end(),
                                 [&](const PassContract& entry) { return entry.name == name; });
    if (it == table.end()) {
        throw std::runtime_error("SSA optimization pass has no declared contract: " + name);
    }
    return *it;
}

// ---------------------------------------------------------------- CFG helpers

std::vector<std::uint32_t> successors(const SsaBlock& block) {
    std::vector<std::uint32_t> result;
    switch (block.terminator.kind) {
    case SsaTerminator::Kind::Jump:
        result.push_back(block.terminator.target);
        break;
    case SsaTerminator::Kind::Branch:
        result.push_back(block.terminator.true_target);
        result.push_back(block.terminator.false_target);
        break;
    default:
        break;
    }
    return result;
}

void recomputePredecessors(SsaFunction& function) {
    for (SsaBlock& block : function.blocks) {
        block.predecessors.clear();
    }
    for (const SsaBlock& block : function.blocks) {
        for (const std::uint32_t next : successors(block)) {
            if (next >= function.blocks.size()) {
                throw std::runtime_error("SSA branch target out of range");
            }
            function.blocks[next].predecessors.push_back(block.id);
        }
    }
}

std::vector<bool> reachableBlocks(const SsaFunction& function) {
    std::vector<bool> reachable(function.blocks.size(), false);
    if (function.entry >= function.blocks.size()) {
        throw std::runtime_error("SSA entry block out of range");
    }
    std::vector<std::uint32_t> pending{function.entry};
    reachable[function.entry] = true;
    while (!pending.empty()) {
        const std::uint32_t current = pending.back();
        pending.pop_back();
        for (const std::uint32_t next : successors(function.blocks[current])) {
            if (!reachable[next]) {
                reachable[next] = true;
                pending.push_back(next);
            }
        }
    }
    return reachable;
}

// Dominator bit matrix indexed by block id; requires id == index.
std::vector<std::vector<bool>> dominators(const SsaFunction& function) {
    const std::size_t count = function.blocks.size();
    std::vector<std::vector<bool>> dom(count, std::vector<bool>(count, true));
    for (std::size_t block = 0; block < count; ++block) {
        if (block == function.entry) {
            dom[block].assign(count, false);
            dom[block][block] = true;
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t block = 0; block < count; ++block) {
            if (block == function.entry) {
                continue;
            }
            std::vector<bool> next(count, false);
            const auto& predecessors = function.blocks[block].predecessors;
            if (!predecessors.empty()) {
                next = dom[predecessors[0]];
                for (std::size_t index = 1; index < predecessors.size(); ++index) {
                    for (std::size_t candidate = 0; candidate < count; ++candidate) {
                        next[candidate] = next[candidate] && dom[predecessors[index]][candidate];
                    }
                }
            }
            next[block] = true;
            if (next != dom[block]) {
                dom[block] = next;
                changed = true;
            }
        }
    }
    return dom;
}

void replaceValue(SsaFunction& function, const std::uint32_t from, const std::uint32_t to) {
    // The sentinel is not a value: rewriting it would corrupt every absent operand field.
    if (from == to || from == kNoValue) {
        return;
    }
    for (SsaBlock& block : function.blocks) {
        for (SsaPhi& phi : block.phis) {
            for (auto& incoming : phi.incoming) {
                if (incoming.second == from) {
                    incoming.second = to;
                }
            }
        }
        for (SsaInst& inst : block.instructions) {
            if (inst.lhs == from) {
                inst.lhs = to;
            }
            if (inst.rhs == from) {
                inst.rhs = to;
            }
            for (std::uint32_t& argument : inst.arguments) {
                if (argument == from) {
                    argument = to;
                }
            }
        }
        SsaTerminator& terminator = block.terminator;
        if (terminator.value == from) {
            terminator.value = to;
        }
        if (terminator.condition == from) {
            terminator.condition = to;
        }
    }
}

// Drops blocks that are not reachable from entry and renumbers ids so id == index.
bool compactBlocks(SsaFunction& function, const std::vector<bool>& keep) {
    bool removed = false;
    std::vector<std::uint32_t> remap(function.blocks.size(), kNoValue);
    std::vector<SsaBlock> blocks;
    blocks.reserve(function.blocks.size());
    for (std::size_t index = 0; index < function.blocks.size(); ++index) {
        if (keep[index]) {
            remap[index] = static_cast<std::uint32_t>(blocks.size());
            blocks.push_back(function.blocks[index]);
        } else {
            removed = true;
        }
    }
    if (!removed) {
        return false;
    }
    function.blocks = std::move(blocks);
    for (std::size_t index = 0; index < function.blocks.size(); ++index) {
        SsaBlock& block = function.blocks[index];
        block.id = static_cast<std::uint32_t>(index);
        for (SsaPhi& phi : block.phis) {
            // Edges from removed blocks disappear with those blocks.
            std::vector<std::pair<std::uint32_t, std::uint32_t>> kept;
            kept.reserve(phi.incoming.size());
            for (const auto& [predecessor, value] : phi.incoming) {
                if (predecessor < remap.size() && remap[predecessor] != kNoValue) {
                    kept.emplace_back(remap[predecessor], value);
                }
            }
            phi.incoming = std::move(kept);
        }
        SsaTerminator& terminator = block.terminator;
        if (terminator.kind == SsaTerminator::Kind::Jump) {
            terminator.target = remap[terminator.target];
        } else if (terminator.kind == SsaTerminator::Kind::Branch) {
            terminator.true_target = remap[terminator.true_target];
            terminator.false_target = remap[terminator.false_target];
        }
    }
    function.entry = remap[function.entry];
    recomputePredecessors(function);
    return true;
}

std::size_t instructionCount(const SsaProgram& program) {
    std::size_t count = 0;
    for (const SsaFunction& function : program.functions) {
        for (const SsaBlock& block : function.blocks) {
            count += block.phis.size() + block.instructions.size();
        }
    }
    return count;
}

// ---------------------------------------------------------------- constants

struct Constant {
    bool known = false;
    TypeKind type = TypeKind::Unit;
    std::int32_t integer = 0;
    bool boolean = false;
};

Constant constantOf(const SsaFunction& function, const std::uint32_t value) {
    for (const SsaBlock& block : function.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.dest != value) {
                continue;
            }
            if (inst.kind == SsaInst::Kind::ConstInt) {
                return Constant{true, TypeKind::I32, inst.integer, false};
            }
            if (inst.kind == SsaInst::Kind::ConstBool) {
                return Constant{true, TypeKind::Bool, 0, inst.boolean};
            }
            return Constant{};
        }
    }
    return Constant{};
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SsaInst makeInt(const std::uint32_t dest, const std::int32_t value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstInt;
    inst.dest = dest;
    inst.type = TypeKind::I32;
    inst.integer = value;
    return inst;
}

SsaInst makeBool(const std::uint32_t dest, const bool value) {
    SsaInst inst;
    inst.kind = SsaInst::Kind::ConstBool;
    inst.dest = dest;
    inst.type = TypeKind::Bool;
    inst.boolean = value;
    return inst;
}

bool checkedBinary(const HirExpr::BinaryOp op, const std::int32_t lhs, const std::int32_t rhs,
                   std::int32_t& result) {
    switch (op) {
    case HirExpr::BinaryOp::Add:
        return !__builtin_add_overflow(lhs, rhs, &result);
    case HirExpr::BinaryOp::Subtract:
        return !__builtin_sub_overflow(lhs, rhs, &result);
    case HirExpr::BinaryOp::Multiply:
        return !__builtin_mul_overflow(lhs, rhs, &result);
    case HirExpr::BinaryOp::Divide:
        if (rhs == 0 || (lhs == std::numeric_limits<std::int32_t>::min() && rhs == -1)) {
            return false;
        }
        result = lhs / rhs;
        return true;
    case HirExpr::BinaryOp::Remainder:
        if (rhs == 0 || (lhs == std::numeric_limits<std::int32_t>::min() && rhs == -1)) {
            return false;
        }
        result = lhs % rhs;
        return true;
    default:
        return false;
    }
}

bool comparison(const HirExpr::BinaryOp op, const std::int32_t lhs, const std::int32_t rhs,
                bool& result) {
    switch (op) {
    case HirExpr::BinaryOp::Equal:
        result = lhs == rhs;
        return true;
    case HirExpr::BinaryOp::NotEqual:
        result = lhs != rhs;
        return true;
    case HirExpr::BinaryOp::Less:
        result = lhs < rhs;
        return true;
    case HirExpr::BinaryOp::LessEqual:
        result = lhs <= rhs;
        return true;
    case HirExpr::BinaryOp::Greater:
        result = lhs > rhs;
        return true;
    case HirExpr::BinaryOp::GreaterEqual:
        result = lhs >= rhs;
        return true;
    default:
        return false;
    }
}

// Every checked integer operation can trap in the runtime (overflow, division by zero,
// INT_MIN / -1, INT_MIN negation); calls are conservative. DCE must keep these alive even
// when their result is unused because the trap is observable.
bool mayTrap(const SsaInst& inst) {
    switch (inst.kind) {
    case SsaInst::Kind::Call:
    case SsaInst::Kind::Unary:
        return true;
    case SsaInst::Kind::Binary:
        switch (inst.binary_op) {
        case HirExpr::BinaryOp::Add:
        case HirExpr::BinaryOp::Subtract:
        case HirExpr::BinaryOp::Multiply:
        case HirExpr::BinaryOp::Divide:
        case HirExpr::BinaryOp::Remainder:
            return true;
        default:
            return false;
        }
    default:
        return false;
    }
}

// ---------------------------------------------------------------- passes

// Replaces a folded instruction in place; keeps the destination id stable.
template <typename Replace>
void rewriteInst(SsaBlock& block, const std::size_t index, Replace replace) {
    SsaInst& inst = block.instructions[index];
    if (inst.dest == kNoValue) {
        return;
    }
    const std::uint32_t dest = inst.dest;
    inst = replace(dest);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void dropPhiIncoming(SsaFunction& function, const std::uint32_t block,
                     const std::uint32_t predecessor) {
    if (block >= function.blocks.size()) {
        return;
    }
    for (SsaPhi& phi : function.blocks[block].phis) {
        phi.incoming.erase(
            std::remove_if(phi.incoming.begin(), phi.incoming.end(),
                           [&](const auto& entry) { return entry.first == predecessor; }),
            phi.incoming.end());
    }
}

bool constantFold(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const SsaInst inst = block.instructions[index];
            if (inst.kind == SsaInst::Kind::Unary) {
                const Constant operand = constantOf(function, inst.lhs);
                if (!operand.known || operand.type != TypeKind::I32) {
                    continue;
                }
                if (operand.integer == std::numeric_limits<std::int32_t>::min()) {
                    continue;
                }
                rewriteInst(block, index, [&](const std::uint32_t dest) {
                    return makeInt(dest, -operand.integer);
                });
                changed = true;
            } else if (inst.kind == SsaInst::Kind::Binary) {
                const Constant left = constantOf(function, inst.lhs);
                const Constant right = constantOf(function, inst.rhs);
                if (!left.known || !right.known || left.type != right.type) {
                    continue;
                }
                std::int32_t integer = 0;
                bool boolean = false;
                if (left.type == TypeKind::I32 &&
                    checkedBinary(inst.binary_op, left.integer, right.integer, integer)) {
                    rewriteInst(block, index,
                                [&](const std::uint32_t dest) { return makeInt(dest, integer); });
                    changed = true;
                } else if (left.type == TypeKind::I32 &&
                           comparison(inst.binary_op, left.integer, right.integer, boolean)) {
                    rewriteInst(block, index,
                                [&](const std::uint32_t dest) { return makeBool(dest, boolean); });
                    changed = true;
                }
            } else if (inst.kind == SsaInst::Kind::Cast) {
                const Constant operand = constantOf(function, inst.lhs);
                if (!operand.known) {
                    continue;
                }
                if (operand.type == TypeKind::I32 && inst.type == TypeKind::Bool) {
                    rewriteInst(block, index, [&](const std::uint32_t dest) {
                        return makeBool(dest, operand.integer != 0);
                    });
                    changed = true;
                } else if (operand.type == TypeKind::Bool && inst.type == TypeKind::I32) {
                    rewriteInst(block, index, [&](const std::uint32_t dest) {
                        return makeInt(dest, operand.boolean ? 1 : 0);
                    });
                    changed = true;
                }
            }
        }
        // Constant branch: keep only the selected edge, preserving the trap path (none here).
        SsaTerminator& terminator = block.terminator;
        if (terminator.kind == SsaTerminator::Kind::Branch) {
            const Constant condition = constantOf(function, terminator.condition);
            if (condition.known && condition.type == TypeKind::Bool) {
                const std::uint32_t target =
                    condition.boolean ? terminator.true_target : terminator.false_target;
                const std::uint32_t abandoned =
                    condition.boolean ? terminator.false_target : terminator.true_target;
                // The other edge disappears, so its phis must forget this predecessor. A
                // branch whose arms share a target collapses to one edge, not zero.
                if (abandoned != target) {
                    dropPhiIncoming(function, abandoned, block.id);
                }
                terminator.kind = SsaTerminator::Kind::Jump;
                terminator.target = target;
                terminator.condition = kNoValue;
                terminator.true_target = kNoValue;
                terminator.false_target = kNoValue;
                changed = true;
            }
        }
    }
    if (changed) {
        recomputePredecessors(function);
    }
    return changed;
}

bool instructionCombine(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const SsaInst inst = block.instructions[index];
            if (inst.kind == SsaInst::Kind::Binary) {
                const Constant left = constantOf(function, inst.lhs);
                const Constant right = constantOf(function, inst.rhs);
                if (left.known && left.type == TypeKind::Bool && right.known &&
                    right.type == TypeKind::Bool) {
                    bool result = false;
                    bool foldable = false;
                    if (inst.binary_op == HirExpr::BinaryOp::Equal) {
                        result = left.boolean == right.boolean;
                        foldable = true;
                    } else if (inst.binary_op == HirExpr::BinaryOp::NotEqual) {
                        result = left.boolean != right.boolean;
                        foldable = true;
                    }
                    if (foldable) {
                        rewriteInst(block, index, [&](const std::uint32_t dest) {
                            return makeBool(dest, result);
                        });
                        changed = true;
                        continue;
                    }
                }
                if (left.known && left.type == TypeKind::I32 && left.integer == 0 &&
                    inst.binary_op == HirExpr::BinaryOp::Add) {
                    replaceValue(function, inst.dest, inst.rhs);
                    block.instructions.erase(block.instructions.begin() +
                                             static_cast<std::ptrdiff_t>(index));
                    --index;
                    changed = true;
                    continue;
                }
                if (left.known && left.type == TypeKind::I32 && left.integer == 0 &&
                    inst.binary_op == HirExpr::BinaryOp::Multiply) {
                    rewriteInst(block, index,
                                [&](const std::uint32_t dest) { return makeInt(dest, 0); });
                    changed = true;
                    continue;
                }
                const bool right_is_int = right.known && right.type == TypeKind::I32;
                const bool right_identity =
                    right_is_int &&
                    ((right.integer == 0 && (inst.binary_op == HirExpr::BinaryOp::Add ||
                                             inst.binary_op == HirExpr::BinaryOp::Subtract)) ||
                     (right.integer == 1 && inst.binary_op == HirExpr::BinaryOp::Multiply));
                if (right_identity) {
                    replaceValue(function, inst.dest, inst.lhs);
                    block.instructions.erase(block.instructions.begin() +
                                             static_cast<std::ptrdiff_t>(index));
                    --index;
                    changed = true;
                } else if (right_is_int && right.integer == 0 &&
                           inst.binary_op == HirExpr::BinaryOp::Multiply) {
                    rewriteInst(block, index,
                                [&](const std::uint32_t dest) { return makeInt(dest, 0); });
                    changed = true;
                }
            }
        }
    }
    return changed;
}

bool sccp(SsaFunction& function) {
    // Value lattice per SSA value: Unknown(0), Constant(1), Overdefined(2).
    // Edges are not tracked separately in this scalar MVP IR: a merge of two different
    // constants becomes Overdefined, which is conservative (never folds a live path
    // wrongly). Constants are only folded where the value is constant on every path.
    struct Lattice {
        int state = 0;
        TypeKind type = TypeKind::Unit;
        std::int32_t integer = 0;
        bool boolean = false;
    };
    std::vector<Lattice> lattice(function.values.size());
    // Parameters, and every value without a definition, are not known constants.
    for (const std::uint32_t parameter : function.parameters) {
        if (parameter < lattice.size()) {
            lattice[parameter] = Lattice{2, TypeKind::Unit, 0, false};
        }
    }
    const auto join = [](const Lattice& left, const Lattice& right) {
        if (left.state == 2 || right.state == 2) {
            return Lattice{2, TypeKind::Unit, 0, false};
        }
        if (left.state == 0) {
            return right;
        }
        if (right.state == 0) {
            return left;
        }
        if (left.type == right.type && left.integer == right.integer &&
            left.boolean == right.boolean) {
            return left;
        }
        return Lattice{2, TypeKind::Unit, 0, false};
    };
    bool changed = true;
    while (changed) {
        changed = false;
        for (const SsaBlock& block : function.blocks) {
            for (const SsaPhi& phi : block.phis) {
                if (phi.dest >= lattice.size()) {
                    continue;
                }
                Lattice merged = lattice[phi.dest];
                for (const auto& incoming : phi.incoming) {
                    if (incoming.second < lattice.size()) {
                        merged = join(merged, lattice[incoming.second]);
                    } else {
                        merged = Lattice{2, TypeKind::Unit, 0, false};
                    }
                }
                Lattice& current = lattice[phi.dest];
                if (merged.state != current.state || merged.integer != current.integer ||
                    merged.boolean != current.boolean || merged.type != current.type) {
                    current = merged;
                    changed = true;
                }
            }
            for (const SsaInst& inst : block.instructions) {
                if (inst.dest == kNoValue) {
                    continue;
                }
                Lattice result;
                if (inst.kind == SsaInst::Kind::ConstInt) {
                    result = Lattice{1, TypeKind::I32, inst.integer, false};
                } else if (inst.kind == SsaInst::Kind::ConstBool) {
                    result = Lattice{1, TypeKind::Bool, 0, inst.boolean};
                } else if (inst.kind == SsaInst::Kind::Unary) {
                    const Lattice& operand = lattice[inst.lhs];
                    if (operand.state == 2) {
                        result = Lattice{2, TypeKind::Unit, 0, false};
                    } else if (operand.state == 1 && operand.type == TypeKind::I32) {
                        result = operand.integer == std::numeric_limits<std::int32_t>::min()
                                     ? Lattice{2, TypeKind::Unit, 0, false}
                                     : Lattice{1, TypeKind::I32, -operand.integer, false};
                    }
                } else if (inst.kind == SsaInst::Kind::Binary) {
                    const Lattice& left = lattice[inst.lhs];
                    const Lattice& right = lattice[inst.rhs];
                    if (left.state == 2 || right.state == 2) {
                        result = Lattice{2, TypeKind::Unit, 0, false};
                    } else if (left.state == 1 && right.state == 1 && left.type == right.type) {
                        std::int32_t integer = 0;
                        bool boolean = false;
                        if (left.type == TypeKind::I32 &&
                            checkedBinary(inst.binary_op, left.integer, right.integer, integer)) {
                            result = Lattice{1, TypeKind::I32, integer, false};
                        } else if (left.type == TypeKind::I32 &&
                                   comparison(inst.binary_op, left.integer, right.integer,
                                              boolean)) {
                            result = Lattice{1, TypeKind::Bool, 0, boolean};
                        } else {
                            result = Lattice{2, TypeKind::Unit, 0, false};
                        }
                    }
                } else if (inst.kind == SsaInst::Kind::Cast) {
                    const Lattice& operand = lattice[inst.lhs];
                    if (operand.state == 2) {
                        result = Lattice{2, TypeKind::Unit, 0, false};
                    } else if (operand.state == 1) {
                        if (operand.type == TypeKind::I32 && inst.type == TypeKind::Bool) {
                            result = Lattice{1, TypeKind::Bool, 0, operand.integer != 0};
                        } else if (operand.type == TypeKind::Bool && inst.type == TypeKind::I32) {
                            result = Lattice{1, TypeKind::I32, operand.boolean ? 1 : 0, false};
                        } else {
                            result = Lattice{2, TypeKind::Unit, 0, false};
                        }
                    }
                } else if (inst.kind == SsaInst::Kind::Call) {
                    result = Lattice{2, TypeKind::Unit, 0, false};
                }
                if (result.state == 0) {
                    continue;
                }
                Lattice& current = lattice[inst.dest];
                const Lattice merged = join(current, result);
                if (merged.state != current.state || merged.integer != current.integer ||
                    merged.boolean != current.boolean || merged.type != current.type) {
                    current = merged;
                    changed = true;
                }
            }
        }
    }
    bool rewrote = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const SsaInst inst = block.instructions[index];
            if (inst.dest == kNoValue || inst.kind == SsaInst::Kind::ConstInt ||
                inst.kind == SsaInst::Kind::ConstBool) {
                continue;
            }
            const Lattice& state = lattice[inst.dest];
            if (state.state != 1) {
                continue;
            }
            rewriteInst(block, index, [&](const std::uint32_t dest) {
                return state.type == TypeKind::Bool ? makeBool(dest, state.boolean)
                                                    : makeInt(dest, state.integer);
            });
            rewrote = true;
        }
        if (block.terminator.kind == SsaTerminator::Kind::Branch) {
            const Lattice& condition = lattice[block.terminator.condition];
            if (condition.state == 1 && condition.type == TypeKind::Bool) {
                const std::uint32_t target = condition.boolean ? block.terminator.true_target
                                                               : block.terminator.false_target;
                const std::uint32_t abandoned = condition.boolean ? block.terminator.false_target
                                                                  : block.terminator.true_target;
                if (abandoned != target) {
                    dropPhiIncoming(function, abandoned, block.id);
                }
                block.terminator.kind = SsaTerminator::Kind::Jump;
                block.terminator.target = target;
                block.terminator.condition = kNoValue;
                block.terminator.true_target = kNoValue;
                block.terminator.false_target = kNoValue;
                rewrote = true;
            }
        }
    }
    if (rewrote) {
        recomputePredecessors(function);
    }
    return rewrote;
}

bool removeUnreachable(SsaFunction& function) {
    const std::vector<bool> reachable = reachableBlocks(function);
    return compactBlocks(function, reachable);
}

bool mergeBlocks(SsaFunction& function) {
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = false;
        recomputePredecessors(function);
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            SsaBlock& block = function.blocks[index];
            if (block.terminator.kind != SsaTerminator::Kind::Jump) {
                continue;
            }
            const std::uint32_t target = block.terminator.target;
            if (target == index || target >= function.blocks.size() || target == function.entry ||
                function.blocks[target].predecessors.size() != 1) {
                continue;
            }
            SsaBlock& merged = function.blocks[target];
            for (const SsaPhi& phi : merged.phis) {
                for (const auto& [predecessor, incoming] : phi.incoming) {
                    if (predecessor == merged.id) {
                        continue; // A self-referential phi cannot be resolved by merging.
                    }
                    if (predecessor == block.id) {
                        replaceValue(function, phi.dest, incoming);
                    }
                }
            }
            merged.phis.clear();
            block.instructions.insert(block.instructions.end(), merged.instructions.begin(),
                                      merged.instructions.end());
            // Edges out of the merged block now come from the surviving block.
            for (const std::uint32_t next : successors(merged)) {
                for (SsaPhi& phi : function.blocks[next].phis) {
                    for (auto& incoming : phi.incoming) {
                        if (incoming.first == merged.id) {
                            incoming.first = block.id;
                        }
                    }
                }
            }
            block.terminator = merged.terminator;
            std::vector<bool> keep(function.blocks.size(), true);
            keep[target] = false;
            compactBlocks(function, keep);
            changed = true;
            progress = true;
            break;
        }
    }
    return changed;
}

bool dce(SsaFunction& function) {
    std::vector<bool> live(function.values.size(), false);
    std::vector<std::uint32_t> worklist;
    const auto mark = [&](const std::uint32_t value) {
        if (value < live.size() && !live[value]) {
            live[value] = true;
            worklist.push_back(value);
        }
    };
    for (const SsaBlock& block : function.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (mayTrap(inst)) {
                // Traps are observable: keep the operation and everything it reads.
                for (const std::uint32_t argument : inst.arguments) {
                    mark(argument);
                }
                mark(inst.lhs);
                mark(inst.rhs);
                if (inst.dest != kNoValue) {
                    mark(inst.dest);
                }
            }
        }
        // Edges are not removed here, so every phi keeps its inputs; a dead phi must not
        // leave dangling incoming values behind.
        for (const SsaPhi& phi : block.phis) {
            for (const auto& incoming : phi.incoming) {
                mark(incoming.second);
            }
        }
        const SsaTerminator& terminator = block.terminator;
        if (terminator.has_value) {
            mark(terminator.value);
        }
        if (terminator.kind == SsaTerminator::Kind::Branch) {
            mark(terminator.condition);
        }
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> definitions(function.values.size(),
                                                                     {kNoValue, kNoValue});
    std::vector<std::pair<std::uint32_t, std::uint32_t>> phiDefinitions(function.values.size(),
                                                                        {kNoValue, kNoValue});
    for (std::size_t blockIndex = 0; blockIndex < function.blocks.size(); ++blockIndex) {
        const SsaBlock& block = function.blocks[blockIndex];
        for (std::size_t phiIndex = 0; phiIndex < block.phis.size(); ++phiIndex) {
            if (block.phis[phiIndex].dest < phiDefinitions.size()) {
                phiDefinitions[block.phis[phiIndex].dest] = {static_cast<std::uint32_t>(blockIndex),
                                                             static_cast<std::uint32_t>(phiIndex)};
            }
        }
    }
    for (SsaBlock& block : function.blocks) {
        for (const SsaInst& inst : block.instructions) {
            if (inst.dest != kNoValue && inst.dest < definitions.size()) {
                definitions[inst.dest] = {
                    block.id, static_cast<std::uint32_t>(&inst - block.instructions.data())};
            }
        }
    }
    while (!worklist.empty()) {
        const std::uint32_t value = worklist.back();
        worklist.pop_back();
        const auto [phi_block, phi_index] = phiDefinitions[value];
        if (phi_block != kNoValue && phi_block < function.blocks.size()) {
            for (const auto& incoming : function.blocks[phi_block].phis[phi_index].incoming) {
                mark(incoming.second);
            }
            continue;
        }
        const auto [block_id, order] = definitions[value];
        if (block_id == kNoValue || block_id >= function.blocks.size()) {
            continue;
        }
        const SsaBlock& block = function.blocks[block_id];
        if (order >= block.instructions.size()) {
            continue;
        }
        const SsaInst& inst = block.instructions[order];
        mark(inst.lhs);
        mark(inst.rhs);
        for (const std::uint32_t argument : inst.arguments) {
            mark(argument);
        }
    }
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size();) {
            const SsaInst& inst = block.instructions[index];
            if (inst.kind != SsaInst::Kind::Call && inst.dest != kNoValue &&
                inst.dest < live.size() && !live[inst.dest]) {
                block.instructions.erase(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(index));
                changed = true;
                continue;
            }
            ++index;
        }
    }
    return changed;
}

bool gvn(SsaFunction& function) {
    recomputePredecessors(function);
    const std::vector<std::vector<bool>> dom = dominators(function);
    std::vector<bool> reachable(function.blocks.size(), false);
    const std::vector<bool> live = reachableBlocks(function);
    reachable = live;
    // Key: opcode kind + operation + operand ids + immediate/boolean + cast types.
    struct Key {
        int kind = 0;
        int op = 0;
        std::uint32_t lhs = 0;
        std::uint32_t rhs = 0;
        std::int32_t integer = 0;
        bool boolean = false;
        int cast_source = 0;
        int cast_target = 0;
        TypeKind type = TypeKind::Unit;
        bool operator<(const Key& other) const {
            return std::tie(kind, op, lhs, rhs, integer, boolean, cast_source, cast_target, type) <
                   std::tie(other.kind, other.op, other.lhs, other.rhs, other.integer,
                            other.boolean, other.cast_source, other.cast_target, other.type);
        }
    };
    std::map<Key, std::vector<std::pair<std::uint32_t, std::uint32_t>>> table;
    bool changed = false;
    for (const SsaBlock& block : function.blocks) {
        if (!reachable[block.id]) {
            continue;
        }
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const SsaInst& inst = block.instructions[index];
            if (inst.kind == SsaInst::Kind::Call || inst.dest == kNoValue) {
                continue;
            }
            Key key;
            key.kind = static_cast<int>(inst.kind);
            key.type = inst.type;
            if (inst.kind == SsaInst::Kind::ConstInt) {
                key.integer = inst.integer;
            } else if (inst.kind == SsaInst::Kind::ConstBool) {
                key.boolean = inst.boolean;
            } else if (inst.kind == SsaInst::Kind::Unary) {
                key.op = static_cast<int>(inst.unary_op);
                key.lhs = inst.lhs;
            } else if (inst.kind == SsaInst::Kind::Binary) {
                key.op = static_cast<int>(inst.binary_op);
                key.lhs = inst.lhs;
                key.rhs = inst.rhs;
            } else if (inst.kind == SsaInst::Kind::Cast) {
                key.lhs = inst.lhs;
                key.cast_source = static_cast<int>(inst.cast_source);
                key.cast_target = static_cast<int>(inst.cast_target);
            }
            const auto it = table.find(key);
            if (it == table.end()) {
                table.emplace(key, std::vector<std::pair<std::uint32_t, std::uint32_t>>{
                                       {block.id, inst.dest}});
                continue;
            }
            std::uint32_t leader = kNoValue;
            for (const auto& [leader_block, leader_value] : it->second) {
                if (dom[block.id][leader_block]) {
                    leader = leader_value;
                    break;
                }
            }
            if (leader == kNoValue) {
                it->second.emplace_back(block.id, inst.dest);
                continue;
            }
            replaceValue(function, inst.dest, leader);
            changed = true;
        }
    }
    return changed;
}

// ---------------------------------------------------------------- printing

const char* typeText(const TypeKind type) {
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
    return "?";
}

const char* unaryName(const HirExpr::UnaryOp op) {
    switch (op) {
    case HirExpr::UnaryOp::Negate:
        return "neg";
    }
    return "?";
}

const char* binaryName(const HirExpr::BinaryOp op) {
    switch (op) {
    case HirExpr::BinaryOp::Add:
        return "add";
    case HirExpr::BinaryOp::Subtract:
        return "sub";
    case HirExpr::BinaryOp::Multiply:
        return "mul";
    case HirExpr::BinaryOp::Divide:
        return "div";
    case HirExpr::BinaryOp::Remainder:
        return "rem";
    case HirExpr::BinaryOp::Equal:
        return "eq";
    case HirExpr::BinaryOp::NotEqual:
        return "ne";
    case HirExpr::BinaryOp::Less:
        return "lt";
    case HirExpr::BinaryOp::LessEqual:
        return "le";
    case HirExpr::BinaryOp::Greater:
        return "gt";
    case HirExpr::BinaryOp::GreaterEqual:
        return "ge";
    }
    return "?";
}

std::string valueName(const std::uint32_t id) {
    return "%v" + std::to_string(id);
}

} // namespace

const std::vector<PassContract>& contracts() {
    return contractTable();
}

std::string print(const SsaFunction& function) {
    std::ostringstream out;
    out << "fn " << function.name << "(";
    for (std::size_t index = 0; index < function.parameters.size(); ++index) {
        if (index != 0) {
            out << ", ";
        }
        out << valueName(function.parameters[index]) << ": "
            << typeText(function.values[function.parameters[index]]);
    }
    out << ") -> " << typeText(function.result) << " {\n";
    for (const SsaBlock& block : function.blocks) {
        out << "bb" << block.id << " (preds";
        for (const std::uint32_t predecessor : block.predecessors) {
            out << " bb" << predecessor;
        }
        out << "):\n";
        for (const SsaPhi& phi : block.phis) {
            out << "  " << valueName(phi.dest) << " = phi " << typeText(phi.type);
            for (const auto& [predecessor, value] : phi.incoming) {
                out << " [bb" << predecessor << ": " << valueName(value) << ']';
            }
            out << '\n';
        }
        for (const SsaInst& inst : block.instructions) {
            out << "  ";
            if (inst.dest != kNoValue) {
                out << valueName(inst.dest) << " = ";
            }
            if (inst.kind == SsaInst::Kind::ConstInt) {
                out << "const.i32 " << inst.integer;
            } else if (inst.kind == SsaInst::Kind::ConstBool) {
                out << "const.bool " << (inst.boolean ? "true" : "false");
            } else if (inst.kind == SsaInst::Kind::Unary) {
                out << unaryName(inst.unary_op) << ' ' << valueName(inst.lhs);
            } else if (inst.kind == SsaInst::Kind::Binary) {
                out << binaryName(inst.binary_op) << ' ' << valueName(inst.lhs) << ", "
                    << valueName(inst.rhs);
            } else if (inst.kind == SsaInst::Kind::Cast) {
                out << "cast " << typeText(inst.cast_source) << " -> " << typeText(inst.cast_target)
                    << ' ' << valueName(inst.lhs);
            } else if (inst.kind == SsaInst::Kind::Call) {
                out << "call " << inst.callee << '(';
                for (std::size_t index = 0; index < inst.arguments.size(); ++index) {
                    if (index != 0) {
                        out << ", ";
                    }
                    out << valueName(inst.arguments[index]);
                }
                out << ')';
            }
            out << '\n';
        }
        const SsaTerminator& terminator = block.terminator;
        out << "  ";
        switch (terminator.kind) {
        case SsaTerminator::Kind::Return:
            out << "return";
            if (terminator.has_value) {
                out << ' ' << valueName(terminator.value);
            }
            break;
        case SsaTerminator::Kind::Jump:
            out << "jump bb" << terminator.target;
            break;
        case SsaTerminator::Kind::Branch:
            out << "branch " << valueName(terminator.condition) << ", bb" << terminator.true_target
                << ", bb" << terminator.false_target;
            break;
        case SsaTerminator::Kind::Unreachable:
            out << "unreachable";
            break;
        case SsaTerminator::Kind::None:
            out << "none";
            break;
        }
        out << '\n';
    }
    out << "}\n";
    return out.str();
}

std::string print(const SsaProgram& program) {
    std::ostringstream out;
    for (const SsaFunction& function : program.functions) {
        out << print(function) << '\n';
    }
    return out.str();
}

Report optimize(SsaProgram& program, const Options& options) {
    Report report;
    report.instructions_before = instructionCount(program);
    if (options.level == Level::O0) {
        if (options.verify_each_pass) {
            verify(program);
        }
        report.instructions_after = report.instructions_before;
        return report;
    }

    struct Stage {
        const char* name;
        bool (*run)(SsaFunction&);
    };
    static const Stage pipeline[] = {
        {"sccp", sccp},
        {"constant-fold", constantFold},
        {"instruction-combine", instructionCombine},
        {"cfg-prune", removeUnreachable},
        {"cfg-merge", mergeBlocks},
        {"gvn", gvn},
        {"dce", dce},
        {"cfg-prune-final", removeUnreachable},
    };

    const auto start = std::chrono::steady_clock::now();
    for (const Stage& stage : pipeline) {
        const PassContract declared = contract(stage.name);
        const std::size_t before = instructionCount(program);
        const auto stage_start = std::chrono::steady_clock::now();
        bool changed = false;
        for (SsaFunction& function : program.functions) {
            changed = stage.run(function) || changed;
        }
        if (options.verify_each_pass) {
            try {
                verify(program);
            } catch (const std::exception&) {
                if (options.dump != nullptr) {
                    *options.dump << ";; failed after " << declared.name << " (" << declared.version
                                  << ")\n"
                                  << print(program);
                }
                throw;
            }
        }
        const auto stage_end = std::chrono::steady_clock::now();
        PassStats stats;
        stats.name = declared.name;
        stats.version = declared.version;
        stats.milliseconds =
            std::chrono::duration<double, std::milli>(stage_end - stage_start).count();
        stats.instructions_before = before;
        stats.instructions_after = instructionCount(program);
        stats.changed = changed;
        report.passes.push_back(stats);
        if (options.dump_passes && options.dump != nullptr) {
            *options.dump << ";; after " << declared.name << " (" << declared.version << ") "
                          << stats.instructions_before << " -> " << stats.instructions_after
                          << " instructions; postcondition: " << declared.postconditions << "\n";
            *options.dump << print(program);
        }
    }
    if (options.verify_each_pass) {
        verify(program);
    }
    const auto end = std::chrono::steady_clock::now();
    report.instructions_after = instructionCount(program);
    report.milliseconds = std::chrono::duration<double, std::milli>(end - start).count();
    return report;
}

} // namespace langc::ssa::opt
