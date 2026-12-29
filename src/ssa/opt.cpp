#include "langc/ssa/opt.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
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
        {"sccp", "m10.sccp.2", "valid SSA, CFG analysis",
         "all executed values hold a sound Unknown/Constant/Overdefined fact and every executed "
         "edge is marked executable",
         "definitions", "dominators, liveness, use-def, value numbering",
         "values, CFG (block removal), phi inputs",
         "Sparse constant propagation over a monotone Unknown/Constant/Overdefined lattice with "
         "executable-edge tracking. A fact is a conservative over-approximation of every "
         "executable path, so a Constant is only recorded when every reachable edge agrees; a "
         "branch whose condition is already constant when first scanned marks only its taken "
         "edge (a condition that becomes constant later keeps both edges marked, which is sound "
         "but less precise), and phi merges consider only executable incoming edges. Edges and "
         "facts are only ever added, so the fixed point is "
         "monotone and a final branch that edge tracking proves dead is folded. Trap paths are "
         "never discarded.",
         "testSccpFoldsBranchAndBlocks, testSccpFoldsEqualArmPhi, "
         "testSccpUsesExecutableEdges, testParamPhiIsNotFolded"},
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
        {"sroa", "m10b.sroa.1", "valid SSA, aggregate slots have no escaping address",
         "every aggregate slot with at least two fields has one scalar slot per field and every "
         "access names a field exactly",
         "definitions, slot table", "dominators, use-def, value numbering", "slot table, values",
         "Split aggregate slots into per-field scalar slots, replace the alloca with one alloca "
         "per field and rewrite every field access to its own slot. Field offsets and widths are "
         "preserved by construction; no field is reordered and no access is widened or narrowed.",
         "testSroaSplitsAggregateSlot"},
        {"slot-promote", "m10b.promote.1",
         "valid SSA, slots never escape, a slot has one store dominating every load",
         "loads are replaced by the stored value and the slot's alloca, store and loads are gone",
         "definitions", "dominators, use-def, value numbering", "slot table, values, instructions",
         "Promote a slot to an SSA value only when exactly one store reaches every load (same "
         "block later, or a strictly dominating block). Slots without that proof keep their "
         "memory form, so the pass is conservative and never invents an initialized value.",
         "testSlotPromoteSingleStore"},
        {"alias", "m10b.alias.1", "valid SSA",
         "identical accesses of one slot are MustAlias, other overlapping accesses of one slot are "
         "MayAlias, distinct slots and disjoint ranges of one slot are NoAlias, and anything the "
         "model cannot place is MayAlias",
         "nothing", "nothing", "nothing",
         "Conservative alias answer over slots and byte ranges. Addresses only exist as alloca "
         "results, so two distinct slots cannot denote the same storage; anything the model "
         "cannot place is MayAlias (the default for non-memory operands). Calls are barriers.",
         "testAliasModel"},
        {"store-forward", "m10b.sf.1",
         "valid SSA, one block, no intervening may-alias write or call",
         "the load result equals the value stored by the forwarded store", "definitions",
         "use-def, value numbering", "instructions, values",
         "A load reading the exact range a preceding store in the same block wrote is replaced by "
         "the stored value and deleted. Any call or may-alias write between the two stops the "
         "forwarding.",
         "testStoreForwardSameBlock"},
        {"load-cse", "m10b.lcse.1", "valid SSA, one block, no intervening write or call",
         "the merged loads denote the same value", "definitions", "use-def, value numbering",
         "instructions, values",
         "Two loads of the same slot, offset and width in one block, with no intervening write or "
         "call, become one load. This is the only memory CSE: no load is merged across blocks, "
         "loops or calls.",
         "testLoadCseSameBlock,testLoadCseRespectsCall"},
        {"dse", "m10b.dse.1",
         "valid SSA, one block, no intervening memory writer, and store-forward already run "
         "earlier in the O2 pipeline (only load-cse, which removes loads, runs between)",
         "the eliminated store's value is never observed", "definitions",
         "use-def, value numbering", "instructions",
         "A store fully overwritten by a later store to the same range in the same block, with no "
         "intervening aliasing call or write, is removed. store-forward has already replaced every "
         "load that reads this exact access anywhere earlier in the block, and load-cse removes "
         "further loads, so no load reading the killed range survives between the two stores; the "
         "read case needs no check of its own here.",
         "testDeadStoreEliminationSameBlock,testDeadStoreRespectsCall"},
        {"load-licm", "m10b.licm.2",
         "valid SSA, canonical loop with a preheader, no store to the accessed address and no "
         "memory-writing call in the loop",
         "the hoisted load executes at most once per preheader execution and reads the same slot",
         "definitions", "dominators, use-def", "instructions, values",
         "Hoist a load out of a natural loop into its preheader only when no store to that address "
         "and no memory-writing call occurs anywhere in the loop. The alloca is in the entry "
         "block, so the load stays dominated.",
         "testLoadLicmHoistsInvariantLoad,testLoadLicmRespectsStore,testLoadLicmRespectsCall"},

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
         "and unused; all traps, calls, stores and terminators remain",
         "definitions", "use-def, liveness", "instructions only",
         "Removes unused pure instructions; calls, stores, terminators, phi inputs and every "
         "may-trap operation (Neg, Add/Subtract/Multiply, Divide, Remainder) are roots; a store "
         "is a root because it is an observable write (03:311-315).",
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
         "instructions. Calls are never merged, and alloca, load and store instructions are "
         "skipped: they carry memory state (03:313).",
         "testGvnDominatorScoped, testGvnMergesDominatedRuns"},

        {"loop-canonicalize", "m10.loop.1", "valid CFG, dominators",
         "natural loops with a single outside predecessor are canonicalized; loops with zero or "
         "multiple outside predecessors are left unchanged",
         "dominators, control flow", "block ids, phi inputs of loop headers",
         "preheaders, edges into loop headers",
         "Inserts a preheader for natural loops with a single outside predecessor, retargets the "
         "edge into the header and rewrites the header phi predecessor. No computation moves.",
         "testLoopAnalysisPreheader"},
        {"licm", "m10.licm.1", "loop-canonicalize, dominators",
         "hoisted instructions are pure, non-trapping and loop invariant",
         "dominators, loop structure", "block instruction lists", "instruction placement",
         "Hoists casts whose operands are defined outside the loop into the loop preheader. Only "
         "casts qualify: constants are already materialised in place and every integer arithmetic "
         "op is may-trap, so hoisting one could move a trap to a path that never executes it.",
         "testLicmHoistsInvariantCast"},
        {"iv-simplify", "m10.iv.1", "loop-canonicalize, induction variables",
         "folded comparisons hold on every executed iteration", "dominators, loop structure",
         "analysis caches", "values, instructions",
         "Recognises a counted induction variable (constant init/step, header comparison and a "
         "unique latch) and folds comparisons in loop body blocks that the proven iteration range "
         "decides; the header, which runs once more with iv == upper + step, and the guard "
         "condition itself are never folded. It also folds x-x to 0; constant comparisons belong "
         "to the constant-fold stage.",
         "testIvSimplifiesBoundedComparison"},
        {"strength-reduce", "m10.sr.1", "loop-canonicalize, induction variables",
         "the accumulator equals iv*K on every iteration and the replacement add cannot overflow",
         "checked arithmetic in the loop", "analysis caches", "instructions, values, phi inputs",
         "Replaces a multiply of a counted induction variable by a constant with an accumulator "
         "phi: init*K in the preheader, step*K in the latch and a checked add that provably cannot "
         "trap because both endpoints and the final step fit in i32. The original multiply is "
         "removed only after all products are proven to fit.",
         "testStrengthReductionAccumulates"},
        {"adce", "m10.adce.1", "post-dominators",
         "the branch arms are dead: no effects, results not used outside the arms",
         "post-dominators, dominators", "post-dominators", "control flow (branch to jump)",
         "Removes a dead diamond: a branch whose arms contain only pure non-trapping instructions, "
         "no phis, no escaping results and converge on a post-dominating block becomes a jump. "
         "Values, traps and calls are untouched.",
         "testAdceRemovesDeadDiamond"},
        {"inline", "m10.inline.1", "call graph, budgets",
         "inlined body is equivalent to the call; no recursion and budget respected",
         "call graph, value numbering", "block ids, value ids",
         "functions (inlined call sites), CFG, phi inputs",
         "Inlines non-recursive callees up to 40 instructions while a caller stays within 200 "
         "instructions, remapping values and blocks, adding a continuation block and a phi for a "
         "used result. Recursive and oversized callees are skipped.",
         "testInliningClonesCall"},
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

std::size_t instructionCount(const std::vector<SsaBlock>& blocks) {
    std::size_t count = 0;
    for (const SsaBlock& block : blocks) {
        count += block.phis.size() + block.instructions.size();
    }
    return count;
}

std::size_t instructionCount(const SsaProgram& program) {
    std::size_t count = 0;
    for (const SsaFunction& function : program.functions) {
        count += instructionCount(function.blocks);
    }
    return count;
}

// ---------------------------------------------------------------- constants

struct Constant {
    bool known = false;
    TypeKind type = TypeKind::Unit;
    std::int64_t integer = 0;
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

SsaInst makeTypedInt(const std::uint32_t dest, const TypeKind type, const std::int32_t value) {
    SsaInst inst = makeInt(dest, value);
    inst.type = type;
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

bool checkedBinary(const HirExpr::BinaryOp op, const std::int64_t lhs, const std::int64_t rhs,
                   std::int64_t& result) {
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

bool comparison(const HirExpr::BinaryOp op, const std::int64_t lhs, const std::int64_t rhs,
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
                if (operand.integer == std::numeric_limits<std::int32_t>::min() ||
                    (operand.type == TypeKind::I64 &&
                     operand.integer == std::numeric_limits<std::int64_t>::min())) {
                    continue;
                }
                rewriteInst(block, index, [&](const std::uint32_t dest) {
                    return makeInt(dest, static_cast<std::int32_t>(-operand.integer));
                });
                changed = true;
            } else if (inst.kind == SsaInst::Kind::Binary) {
                const Constant left = constantOf(function, inst.lhs);
                const Constant right = constantOf(function, inst.rhs);
                if (!left.known || !right.known || left.type != right.type) {
                    continue;
                }
                std::int64_t integer = 0;
                bool boolean = false;
                if ((left.type == TypeKind::I32 || left.type == TypeKind::I64) &&
                    checkedBinary(inst.binary_op, left.integer, right.integer, integer)) {
                    const std::int64_t min_value = left.type == TypeKind::I64
                                                       ? std::numeric_limits<std::int64_t>::min()
                                                       : std::numeric_limits<std::int32_t>::min();
                    const std::int64_t max_value = left.type == TypeKind::I64
                                                       ? std::numeric_limits<std::int64_t>::max()
                                                       : std::numeric_limits<std::int32_t>::max();
                    if (integer >= min_value && integer <= max_value) {
                        rewriteInst(block, index, [&](const std::uint32_t dest) {
                            return makeTypedInt(dest, inst.type,
                                                static_cast<std::int32_t>(integer));
                        });
                        changed = true;
                    }
                } else if ((left.type == TypeKind::I32 || left.type == TypeKind::I64) &&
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
    // Value lattice: Unknown(0), Constant(1), Overdefined(2), with executable-edge tracking
    // (spec 03 §9.1). An edge becomes executable only when it is reachable on the analysed
    // paths; a branch on a proven constant makes exactly one edge executable. Edges are
    // monotone, so a condition that later becomes Overdefined re-marks both edges instead of
    // retracting one, which keeps the value lattice a sound over-approximation.
    struct Lattice {
        int state = 0;
        TypeKind type = TypeKind::Unit;
        std::int64_t integer = 0;
        bool boolean = false;
    };
    std::vector<Lattice> lattice(function.values.size());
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
    std::vector<std::array<bool, 2>> edges(function.blocks.size(), {false, false});
    std::vector<bool> executed(function.blocks.size(), false);
    executed[function.entry] = true;
    const auto feasible = [&](const std::uint32_t predecessor, const std::uint32_t target) {
        if (predecessor >= function.blocks.size() || !executed[predecessor]) {
            return false;
        }
        const SsaBlock& block = function.blocks[predecessor];
        if (block.terminator.kind == SsaTerminator::Kind::Jump) {
            return block.terminator.target == target;
        }
        if (block.terminator.kind != SsaTerminator::Kind::Branch) {
            return false;
        }
        return (block.terminator.true_target == target && edges[predecessor][0]) ||
               (block.terminator.false_target == target && edges[predecessor][1]);
    };
    const auto evaluate = [&lattice](const SsaInst& inst) {
        Lattice result;
        if (inst.kind == SsaInst::Kind::ConstInt) {
            return Lattice{1, TypeKind::I32, inst.integer, false};
        }
        if (inst.kind == SsaInst::Kind::ConstBool) {
            return Lattice{1, TypeKind::Bool, 0, inst.boolean};
        }
        if (inst.kind == SsaInst::Kind::Unary) {
            const Lattice& operand = lattice[inst.lhs];
            if (operand.state == 1 && operand.type == TypeKind::I32) {
                if (operand.integer == std::numeric_limits<std::int32_t>::min() ||
                    (operand.type == TypeKind::I64 &&
                     operand.integer == std::numeric_limits<std::int64_t>::min())) {
                    return Lattice{2, TypeKind::Unit, 0, false};
                }
                return Lattice{1, inst.type, -operand.integer, false};
            }
            return operand.state == 2 ? Lattice{2, TypeKind::Unit, 0, false} : Lattice{};
        }
        if (inst.kind == SsaInst::Kind::Binary) {
            const Lattice& left = lattice[inst.lhs];
            const Lattice& right = lattice[inst.rhs];
            if (left.state == 1 && right.state == 1 && left.type == right.type) {
                std::int64_t integer = 0;
                bool boolean = false;
                if ((left.type == TypeKind::I32 || left.type == TypeKind::I64) &&
                    checkedBinary(inst.binary_op, left.integer, right.integer, integer)) {
                    const std::int64_t min_value = left.type == TypeKind::I64
                                                       ? std::numeric_limits<std::int64_t>::min()
                                                       : std::numeric_limits<std::int32_t>::min();
                    const std::int64_t max_value = left.type == TypeKind::I64
                                                       ? std::numeric_limits<std::int64_t>::max()
                                                       : std::numeric_limits<std::int32_t>::max();
                    if (integer >= min_value && integer <= max_value) {
                        return Lattice{1, inst.type, integer, false};
                    }
                    return Lattice{2, TypeKind::Unit, 0, false};
                }
                if ((left.type == TypeKind::I32 || left.type == TypeKind::I64) &&
                    comparison(inst.binary_op, left.integer, right.integer, boolean)) {
                    return Lattice{1, TypeKind::Bool, 0, boolean};
                }
                return Lattice{2, TypeKind::Unit, 0, false};
            }
            return left.state == 2 || right.state == 2 ? Lattice{2, TypeKind::Unit, 0, false}
                                                       : Lattice{};
        }
        if (inst.kind == SsaInst::Kind::Cast) {
            const Lattice& operand = lattice[inst.lhs];
            if (operand.state == 1) {
                if (operand.type == TypeKind::I32 && inst.type == TypeKind::Bool) {
                    return Lattice{1, TypeKind::Bool, 0, operand.integer != 0};
                }
                if (operand.type == TypeKind::Bool && inst.type == TypeKind::I32) {
                    return Lattice{1, TypeKind::I32, operand.boolean ? 1 : 0, false};
                }
                return Lattice{2, TypeKind::Unit, 0, false};
            }
            return operand.state == 2 ? Lattice{2, TypeKind::Unit, 0, false} : Lattice{};
        }
        if (inst.kind == SsaInst::Kind::Call) {
            return Lattice{2, TypeKind::Unit, 0, false};
        }
        if (inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Alloca) {
            // Neither a memory read nor a stack address is a pure value: with no memory
            // lattice the only sound answer is Overdefined, and an address never folds.
            return Lattice{2, TypeKind::Unit, 0, false};
        }
        return result;
    };
    const auto update = [&lattice, &join](const std::uint32_t value, const Lattice& candidate) {
        if (value >= lattice.size() || candidate.state == 0) {
            return false;
        }
        Lattice& current = lattice[value];
        const Lattice merged = join(current, candidate);
        if (merged.state != current.state || merged.integer != current.integer ||
            merged.boolean != current.boolean || merged.type != current.type) {
            current = merged;
            return true;
        }
        return false;
    };
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::uint32_t index = 0; index < function.blocks.size(); ++index) {
            if (!executed[index]) {
                continue;
            }
            const SsaBlock& block = function.blocks[index];
            for (const SsaPhi& phi : block.phis) {
                Lattice merged;
                for (const auto& incoming : phi.incoming) {
                    if (!feasible(incoming.first, block.id)) {
                        continue;
                    }
                    merged = join(merged, incoming.second < lattice.size()
                                              ? lattice[incoming.second]
                                              : Lattice{2, TypeKind::Unit, 0, false});
                }
                changed = update(phi.dest, merged) || changed;
            }
            for (const SsaInst& inst : block.instructions) {
                if (inst.dest == kNoValue) {
                    continue;
                }
                changed = update(inst.dest, evaluate(inst)) || changed;
            }
            if (block.terminator.kind != SsaTerminator::Kind::Branch) {
                // Jump successors are always executable; branch successors become executable
                // only through the marked arm below.
                for (const std::uint32_t target : successors(block)) {
                    if (target < executed.size() && !executed[target]) {
                        executed[target] = true;
                        changed = true;
                    }
                }
                continue;
            }
            const Lattice& condition = lattice[block.terminator.condition];
            const bool known = condition.state == 1 && condition.type == TypeKind::Bool;
            for (int arm = 0; arm < 2; ++arm) {
                if (known && ((arm == 0) != condition.boolean)) {
                    continue;
                }
                if (edges[index][static_cast<std::size_t>(arm)]) {
                    continue;
                }
                edges[index][static_cast<std::size_t>(arm)] = true;
                changed = true;
                const std::uint32_t target =
                    arm == 0 ? block.terminator.true_target : block.terminator.false_target;
                if (target < executed.size() && !executed[target]) {
                    executed[target] = true;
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
                return state.type == TypeKind::Bool
                           ? makeBool(dest, state.boolean)
                           : makeInt(dest, static_cast<std::int32_t>(state.integer));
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
            if (mayTrap(inst) || inst.kind == SsaInst::Kind::Store) {
                // Traps are observable and stores are the memory effects the pass keeps.
                for (const std::uint32_t argument : inst.arguments) {
                    mark(argument);
                }
                mark(inst.lhs);
                mark(inst.rhs);
                mark(inst.address);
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
        mark(inst.address);
        for (const std::uint32_t argument : inst.arguments) {
            mark(argument);
        }
    }
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size();) {
            const SsaInst& inst = block.instructions[index];
            if (inst.kind != SsaInst::Kind::Call && inst.kind != SsaInst::Kind::Alloca &&
                inst.dest != kNoValue && inst.dest < live.size() && !live[inst.dest]) {
                // An alloca owns its slot and the zero-initialisation store, so it is never
                // dropped as a dead value definition.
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
        std::int64_t integer = 0;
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
            if (inst.kind == SsaInst::Kind::Call || inst.kind == SsaInst::Kind::Alloca ||
                inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Store ||
                inst.dest == kNoValue) {
                // Memory operations carry state: basic GVN must not merge them (03:313).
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
    case TypeKind::I8:
        return "i8";
    case TypeKind::I16:
        return "i16";
    case TypeKind::I32:
        return "i32";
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
    return "?";
}

const char* unaryName(const HirExpr::UnaryOp op) {
    switch (op) {
    case HirExpr::UnaryOp::Negate:
        return "neg";
    case HirExpr::UnaryOp::BoolNot:
        return "bool_not";
    case HirExpr::UnaryOp::BitNot:
        return "bit_not";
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
    case HirExpr::BinaryOp::BitAnd:
        return "and";
    case HirExpr::BinaryOp::BitOr:
        return "or";
    case HirExpr::BinaryOp::BitXor:
        return "xor";
    case HirExpr::BinaryOp::Shl:
        return "shl";
    case HirExpr::BinaryOp::Shr:
        return "shr";
    case HirExpr::BinaryOp::LogicalAnd:
        return "land";
    case HirExpr::BinaryOp::LogicalOr:
        return "lor";
    }
    return "?";
}

std::string valueName(const std::uint32_t id) {
    return "%v" + std::to_string(id);
}

} // namespace

// ---------------------------------------------------------------- M10a passes
// Post-dominators, natural loops, induction variables, ADCE, LICM, strength
// reduction and inlining. Passes only create or move computations whose result is
// proven not to trap in this IR (constants and casts); every stage is still
// followed by verify(program) in optimize().

bool pureNonTrapping(const SsaInst& inst) {
    // Constant materialisation and casts are the only pure, non-trapping
    // computations in this IR: every integer arithmetic op may trap.
    return inst.kind == SsaInst::Kind::ConstInt || inst.kind == SsaInst::Kind::ConstBool ||
           inst.kind == SsaInst::Kind::Cast;
}

struct DefinitionSite {
    std::uint32_t block = kNoValue;
};

std::unordered_map<std::uint32_t, DefinitionSite> definitionSites(const SsaFunction& function) {
    std::unordered_map<std::uint32_t, DefinitionSite> sites;
    for (const SsaBlock& block : function.blocks) {
        for (const SsaPhi& phi : block.phis) {
            sites[phi.dest] = DefinitionSite{block.id};
        }
        for (const SsaInst& inst : block.instructions) {
            if (inst.dest != kNoValue) {
                sites[inst.dest] = DefinitionSite{block.id};
            }
        }
    }
    return sites;
}

std::vector<std::vector<bool>> postDominators(const SsaFunction& function) {
    const std::size_t count = function.blocks.size();
    std::vector<std::vector<bool>> post(count, std::vector<bool>(count, true));
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t index = count; index-- > 0;) {
            if (index == function.entry) {
                continue;
            }
            const std::vector<std::uint32_t> next = successors(function.blocks[index]);
            std::vector<bool> merged(count, true);
            if (next.empty()) {
                std::fill(merged.begin(), merged.end(), false);
            } else {
                merged = post[next.front()];
                for (std::size_t successor = 1; successor < next.size(); ++successor) {
                    for (std::size_t node = 0; node < count; ++node) {
                        merged[node] = merged[node] && post[next[successor]][node];
                    }
                }
            }
            merged[index] = true;
            if (merged != post[index]) {
                post[index] = std::move(merged);
                changed = true;
            }
        }
    }
    return post;
}

struct Loop {
    std::uint32_t header = kNoValue;
    std::vector<bool> members;
    std::vector<std::uint32_t> latches;
};

std::vector<Loop> naturalLoops(const SsaFunction& function,
                               const std::vector<std::vector<bool>>& dom) {
    std::map<std::uint32_t, Loop> by_header;
    for (const SsaBlock& block : function.blocks) {
        for (const std::uint32_t predecessor : block.predecessors) {
            if (predecessor >= dom.size() || !dom[predecessor][block.id]) {
                continue;
            }
            std::vector<bool> members(function.blocks.size(), false);
            std::vector<bool> seen(function.blocks.size(), false);
            std::vector<std::uint32_t> stack{predecessor};
            members[block.id] = true;
            while (!stack.empty()) {
                const std::uint32_t node = stack.back();
                stack.pop_back();
                if (seen[node]) {
                    continue;
                }
                // Only nodes the header dominates belong to the natural loop; walking past the
                // header into its other predecessors would pull in unrelated blocks.
                if (node != block.id && (node >= dom.size() || !dom[node][block.id])) {
                    continue;
                }
                seen[node] = true;
                members[node] = true;
                if (node == block.id) {
                    continue;
                }
                for (const std::uint32_t previous : function.blocks[node].predecessors) {
                    stack.push_back(previous);
                }
            }
            Loop& loop = by_header[block.id];
            loop.header = block.id;
            loop.members.resize(function.blocks.size(), false);
            for (std::size_t index = 0; index < members.size(); ++index) {
                loop.members[index] = loop.members[index] || members[index];
            }
            loop.latches.push_back(predecessor);
        }
    }
    std::vector<Loop> loops;
    loops.reserve(by_header.size());
    for (auto& entry : by_header) {
        loops.push_back(std::move(entry.second));
    }
    return loops;
}

std::vector<std::uint32_t> outsidePredecessors(const SsaFunction& function, const Loop& loop) {
    std::vector<std::uint32_t> outside;
    for (const std::uint32_t predecessor : function.blocks[loop.header].predecessors) {
        if (!loop.members[predecessor]) {
            outside.push_back(predecessor);
        }
    }
    return outside;
}

std::uint32_t loopPreheader(const SsaFunction& function, const Loop& loop) {
    const std::vector<std::uint32_t> outside = outsidePredecessors(function, loop);
    return outside.size() == 1 ? outside.front() : kNoValue;
}

bool canonicalizeLoops(SsaFunction& function) {
    const std::vector<std::vector<bool>> dom = dominators(function);
    const std::vector<Loop> loops = naturalLoops(function, dom);
    bool changed = false;
    for (const Loop& loop : loops) {
        const std::vector<std::uint32_t> outside = outsidePredecessors(function, loop);
        if (outside.size() != 1) {
            continue;
        }
        // A unique outside predecessor with a single successor already is a preheader.
        // Only a critical edge (the predecessor has other successors) needs a new block.
        if (successors(function.blocks[outside.front()]).size() == 1) {
            continue;
        }
        SsaBlock preheader;
        preheader.id = static_cast<std::uint32_t>(function.blocks.size());
        preheader.terminator.kind = SsaTerminator::Kind::Jump;
        preheader.terminator.target = loop.header;
        const std::uint32_t predecessor = outside.front();
        SsaTerminator& terminator = function.blocks[predecessor].terminator;
        bool retargeted = false;
        if (terminator.kind == SsaTerminator::Kind::Jump) {
            if (terminator.target == loop.header) {
                terminator.target = preheader.id;
                retargeted = true;
            }
        } else if (terminator.kind == SsaTerminator::Kind::Branch) {
            if (terminator.true_target == loop.header) {
                terminator.true_target = preheader.id;
                retargeted = true;
            }
            if (terminator.false_target == loop.header) {
                terminator.false_target = preheader.id;
                retargeted = true;
            }
        }
        if (!retargeted) {
            continue;
        }
        for (SsaPhi& phi : function.blocks[loop.header].phis) {
            for (auto& incoming : phi.incoming) {
                if (incoming.first == predecessor) {
                    incoming.first = preheader.id;
                }
            }
        }
        function.blocks.push_back(std::move(preheader));
        changed = true;
    }
    if (changed) {
        recomputePredecessors(function);
    }
    return changed;
}

struct Induction {
    bool valid = false;
    std::uint32_t header = kNoValue;
    std::uint32_t preheader = kNoValue;
    std::uint32_t latch = kNoValue;
    std::uint32_t phi = kNoValue;
    std::int64_t init = 0;
    std::int64_t step = 0;
    std::int64_t lower = 0;
    std::int64_t upper = 0;
};

bool isComparison(const sema::HirExpr::BinaryOp op) {
    return op == sema::HirExpr::BinaryOp::Less || op == sema::HirExpr::BinaryOp::LessEqual ||
           op == sema::HirExpr::BinaryOp::Greater || op == sema::HirExpr::BinaryOp::GreaterEqual ||
           op == sema::HirExpr::BinaryOp::Equal || op == sema::HirExpr::BinaryOp::NotEqual;
}

// Recognises a canonical counted loop: one latch, a unique outside predecessor, a
// header branch on an i32 comparison, and a phi advanced by a constant checked add.
Induction findInduction(const SsaFunction& function, const Loop& loop,
                        const std::unordered_map<std::uint32_t, DefinitionSite>& sites) {
    Induction result;
    if (loop.latches.size() != 1) {
        return result;
    }
    const std::uint32_t latch = loop.latches.front();
    const std::uint32_t preheader = loopPreheader(function, loop);
    if (preheader == kNoValue) {
        return result;
    }
    const SsaBlock& header = function.blocks[loop.header];
    const SsaTerminator& terminator = header.terminator;
    if (terminator.kind != SsaTerminator::Kind::Branch || terminator.condition == kNoValue) {
        return result;
    }
    const SsaInst* guard = nullptr;
    for (const SsaInst& inst : header.instructions) {
        if (inst.dest == terminator.condition) {
            guard = &inst;
        }
    }
    if (guard == nullptr || guard->kind != SsaInst::Kind::Binary ||
        !isComparison(guard->binary_op)) {
        return result;
    }
    const bool entry_into_body =
        loop.members[terminator.true_target] && !loop.members[terminator.false_target];
    if (!entry_into_body) {
        return result;
    }
    for (const SsaPhi& phi : header.phis) {
        std::int64_t init = 0;
        bool have_init = false;
        std::int64_t step = 0;
        bool have_step = false;
        bool candidate = true;
        for (const auto& incoming : phi.incoming) {
            if (incoming.first == latch) {
                const auto site = sites.find(incoming.second);
                if (site == sites.end() || site->second.block != latch) {
                    candidate = false;
                    break;
                }
                const SsaInst* add = nullptr;
                for (const SsaInst& inst : function.blocks[latch].instructions) {
                    if (inst.dest == incoming.second) {
                        add = &inst;
                    }
                }
                if (add == nullptr || add->kind != SsaInst::Kind::Binary ||
                    add->binary_op != sema::HirExpr::BinaryOp::Add) {
                    candidate = false;
                    break;
                }
                const bool lhs_iv = add->lhs == phi.dest;
                const bool rhs_iv = add->rhs == phi.dest;
                const std::uint32_t constant = lhs_iv ? add->rhs : add->lhs;
                const Constant value = constantOf(function, constant);
                if ((!lhs_iv && !rhs_iv) || !value.known || value.type != TypeKind::I32) {
                    candidate = false;
                    break;
                }
                step = value.integer;
                have_step = true;
            } else {
                const Constant value = constantOf(function, incoming.second);
                if (!value.known || value.type != TypeKind::I32) {
                    candidate = false;
                    break;
                }
                init = value.integer;
                have_init = true;
            }
        }
        if (!candidate || !have_init || !have_step) {
            continue;
        }
        if (guard->lhs != phi.dest && guard->rhs != phi.dest) {
            continue;
        }
        const std::uint32_t bound_value = guard->lhs == phi.dest ? guard->rhs : guard->lhs;
        const Constant bound = constantOf(function, bound_value);
        if (!bound.known || bound.type != TypeKind::I32) {
            continue;
        }
        std::int64_t upper = 0;
        if (step > 0 && guard->lhs == phi.dest) {
            switch (guard->binary_op) {
            case sema::HirExpr::BinaryOp::Less:
                upper = static_cast<std::int64_t>(bound.integer) - 1;
                break;
            case sema::HirExpr::BinaryOp::LessEqual:
            case sema::HirExpr::BinaryOp::Equal:
                upper = bound.integer;
                break;
            default:
                continue;
            }
        } else {
            continue;
        }
        if (init > upper) {
            continue;
        }
        result.valid = true;
        result.header = loop.header;
        result.preheader = preheader;
        result.latch = latch;
        result.phi = phi.dest;
        result.init = init;
        result.step = step;
        result.lower = init;
        result.upper = upper;
        return result;
    }
    return result;
}

bool licm(SsaFunction& function) {
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = false;
        const std::vector<std::vector<bool>> dom = dominators(function);
        const std::vector<Loop> loops = naturalLoops(function, dom);
        for (const Loop& loop : loops) {
            const std::uint32_t preheader = loopPreheader(function, loop);
            if (preheader == kNoValue) {
                continue;
            }
            const std::unordered_map<std::uint32_t, DefinitionSite> sites =
                definitionSites(function);
            for (std::size_t index = 0; index < function.blocks.size() && !progress; ++index) {
                if (!loop.members[index]) {
                    continue;
                }
                SsaBlock& block = function.blocks[index];
                for (std::size_t instruction = 0; instruction < block.instructions.size();
                     ++instruction) {
                    const SsaInst& inst = block.instructions[instruction];
                    if (inst.kind != SsaInst::Kind::Cast || inst.dest == kNoValue) {
                        continue;
                    }
                    const std::array<std::uint32_t, 2> operands{inst.lhs, inst.rhs};
                    bool invariant = true;
                    for (const std::uint32_t operand : operands) {
                        if (operand == kNoValue) {
                            continue;
                        }
                        const auto site = sites.find(operand);
                        if (site != sites.end() && loop.members[site->second.block]) {
                            invariant = false;
                        }
                    }
                    if (!invariant) {
                        continue;
                    }
                    SsaInst hoisted = inst;
                    function.blocks[preheader].instructions.push_back(std::move(hoisted));
                    block.instructions.erase(block.instructions.begin() +
                                             static_cast<std::ptrdiff_t>(instruction));
                    progress = true;
                    changed = true;
                    break;
                }
            }
        }
    }
    return changed;
}

// Decides `iv <op> constant` (or mirrored) over a proven inclusive range.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters) name states the order at every call site.
int compareRange(const sema::HirExpr::BinaryOp op, const std::int64_t low, const std::int64_t high,
                 const std::int64_t constant, const bool iv_left) {
    const auto holds = [&](const std::int64_t iv) {
        switch (op) {
        case sema::HirExpr::BinaryOp::Less:
            return iv_left ? iv < constant : constant < iv;
        case sema::HirExpr::BinaryOp::LessEqual:
            return iv_left ? iv <= constant : constant <= iv;
        case sema::HirExpr::BinaryOp::Greater:
            return iv_left ? iv > constant : constant > iv;
        case sema::HirExpr::BinaryOp::GreaterEqual:
            return iv_left ? iv >= constant : constant >= iv;
        case sema::HirExpr::BinaryOp::Equal:
            return iv == constant;
        case sema::HirExpr::BinaryOp::NotEqual:
            return iv != constant;
        default:
            return false;
        }
    };
    if (op == sema::HirExpr::BinaryOp::Equal || op == sema::HirExpr::BinaryOp::NotEqual) {
        // Eq/Ne are not monotone: an interior constant makes the endpoints agree while the
        // comparison is still undecided in between.
        int truth = -1;
        if (low == high) {
            truth = (low == constant) ? 1 : 0;
        } else if (constant < low || constant > high) {
            truth = 0;
        }
        if (truth < 0) {
            return -1;
        }
        const int equal = truth;
        return (op == sema::HirExpr::BinaryOp::Equal) ? equal : (equal == 1 ? 0 : 1);
    }
    const bool at_low = holds(low);
    const bool at_high = holds(high);
    if (at_low == at_high) {
        return at_low ? 1 : 0;
    }
    return -1;
}

bool ivSimplify(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (SsaInst& inst : block.instructions) {
            if (inst.dest == kNoValue || inst.kind != SsaInst::Kind::Binary) {
                continue;
            }
            if (inst.binary_op == sema::HirExpr::BinaryOp::Subtract && inst.lhs == inst.rhs) {
                inst = makeInt(inst.dest, 0);
                changed = true;
                continue;
            }
            // Constant comparisons are the constant-fold stage's job; this pass only uses the
            // induction range below.
        }
    }
    const std::vector<std::vector<bool>> dom = dominators(function);
    const std::vector<Loop> loops = naturalLoops(function, dom);
    const std::unordered_map<std::uint32_t, DefinitionSite> sites = definitionSites(function);
    for (const Loop& loop : loops) {
        const Induction induction = findInduction(function, loop, sites);
        if (!induction.valid) {
            continue;
        }
        const std::uint32_t guard_condition =
            function.blocks[induction.header].terminator.condition;
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            // The header runs once more with iv == upper + step before the guard exits, so only
            // body blocks (entered exclusively through the guard) hold the proven range.
            if (!loop.members[index] || index == induction.header) {
                continue;
            }
            for (SsaInst& inst : function.blocks[index].instructions) {
                if (inst.dest == kNoValue || inst.kind != SsaInst::Kind::Binary ||
                    !isComparison(inst.binary_op) || inst.dest == guard_condition) {
                    continue;
                }
                std::int64_t constant = 0;
                bool iv_left = false;
                Constant value = constantOf(function, inst.rhs);
                if (value.known && inst.lhs == induction.phi) {
                    constant = value.integer;
                    iv_left = true;
                } else {
                    value = constantOf(function, inst.lhs);
                    if (!value.known || inst.rhs != induction.phi) {
                        continue;
                    }
                    constant = value.integer;
                }
                const int verdict = compareRange(inst.binary_op, induction.lower, induction.upper,
                                                 constant, iv_left);
                if (verdict < 0) {
                    continue;
                }
                inst = makeBool(inst.dest, verdict != 0);
                changed = true;
            }
        }
    }
    return changed;
}

bool strengthReduce(SsaFunction& function) {
    bool changed = false;
    const std::vector<std::vector<bool>> dom = dominators(function);
    const std::vector<Loop> loops = naturalLoops(function, dom);
    const std::unordered_map<std::uint32_t, DefinitionSite> sites = definitionSites(function);
    for (const Loop& loop : loops) {
        const Induction induction = findInduction(function, loop, sites);
        if (!induction.valid || induction.step <= 0) {
            continue;
        }
        if (induction.latch == induction.header) {
            // A self-loop header runs once more than the proven range: the latch add would run
            // on the guard-failing iteration, which the overflow proof never covered.
            continue;
        }
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            if (!loop.members[index]) {
                continue;
            }
            SsaBlock& block = function.blocks[index];
            for (std::size_t instruction = 0; instruction < block.instructions.size();
                 ++instruction) {
                const SsaInst mul = block.instructions[instruction];
                if (mul.dest == kNoValue || mul.kind != SsaInst::Kind::Binary ||
                    mul.binary_op != sema::HirExpr::BinaryOp::Multiply) {
                    continue;
                }
                std::int64_t factor = 0;
                if (mul.lhs == induction.phi) {
                    const Constant value = constantOf(function, mul.rhs);
                    if (!value.known || value.type != TypeKind::I32) {
                        continue;
                    }
                    factor = value.integer;
                } else if (mul.rhs == induction.phi) {
                    const Constant value = constantOf(function, mul.lhs);
                    if (!value.known || value.type != TypeKind::I32) {
                        continue;
                    }
                    factor = value.integer;
                } else {
                    continue;
                }
                std::int64_t init_product = 0;
                std::int64_t end_product = 0;
                std::int64_t step_scale = 0;
                std::int64_t last_step = 0;
                if (__builtin_mul_overflow(induction.init, factor, &init_product) ||
                    __builtin_mul_overflow(induction.upper, factor, &end_product) ||
                    __builtin_mul_overflow(induction.step, factor, &step_scale) ||
                    __builtin_add_overflow(end_product, step_scale, &last_step)) {
                    continue;
                }
                const std::uint32_t accumulator =
                    newValue(function, TypeKind::I32, SsaValueClass::Scalar);
                const std::uint32_t initial =
                    newValue(function, TypeKind::I32, SsaValueClass::Scalar);
                function.blocks[induction.preheader].instructions.push_back(
                    makeInt(initial, static_cast<std::int32_t>(init_product)));
                const std::uint32_t increment_value =
                    newValue(function, TypeKind::I32, SsaValueClass::Scalar);
                function.blocks[induction.latch].instructions.push_back(
                    makeInt(increment_value, static_cast<std::int32_t>(step_scale)));
                const std::uint32_t increment =
                    newValue(function, TypeKind::I32, SsaValueClass::Scalar);
                SsaInst add;
                add.kind = SsaInst::Kind::Binary;
                add.dest = increment;
                add.type = TypeKind::I32;
                add.binary_op = sema::HirExpr::BinaryOp::Add;
                add.effects = SsaEffect::MayTrap;
                add.lhs = accumulator;
                add.rhs = increment_value;
                function.blocks[induction.latch].instructions.push_back(add);
                SsaPhi phi;
                phi.dest = accumulator;
                phi.type = TypeKind::I32;
                phi.incoming.push_back({induction.preheader, initial});
                phi.incoming.push_back({induction.latch, increment});
                function.blocks[induction.header].phis.push_back(std::move(phi));
                block.instructions.erase(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(instruction));
                replaceValue(function, mul.dest, accumulator);
                changed = true;
                break;
            }
            if (changed) {
                break;
            }
        }
        if (changed) {
            break;
        }
    }
    return changed;
}

bool valueUsedOutside(const SsaFunction& function, const std::uint32_t value,
                      const std::vector<bool>& arms) {
    for (const SsaBlock& block : function.blocks) {
        if (arms[block.id]) {
            continue;
        }
        for (const SsaPhi& phi : block.phis) {
            for (const auto& incoming : phi.incoming) {
                if (incoming.second == value) {
                    return true;
                }
            }
        }
        for (const SsaInst& inst : block.instructions) {
            if (inst.lhs == value || inst.rhs == value) {
                return true;
            }
            for (const std::uint32_t argument : inst.arguments) {
                if (argument == value) {
                    return true;
                }
            }
        }
        if (block.terminator.value == value || block.terminator.condition == value) {
            return true;
        }
    }
    return false;
}

bool adce(SsaFunction& function) {
    bool changed = false;
    const std::vector<std::vector<bool>> post = postDominators(function);
    for (std::size_t index = 0; index < function.blocks.size(); ++index) {
        SsaTerminator& terminator = function.blocks[index].terminator;
        if (terminator.kind != SsaTerminator::Kind::Branch) {
            continue;
        }
        const std::uint32_t yes = terminator.true_target;
        const std::uint32_t no = terminator.false_target;
        if (yes == no || yes == index || no == index) {
            continue;
        }
        const SsaBlock& arm_yes = function.blocks[yes];
        const SsaBlock& arm_no = function.blocks[no];
        if (!arm_yes.phis.empty() || !arm_no.phis.empty()) {
            continue;
        }
        if (arm_yes.terminator.kind != SsaTerminator::Kind::Jump ||
            arm_no.terminator.kind != SsaTerminator::Kind::Jump ||
            arm_yes.terminator.target != arm_no.terminator.target) {
            continue;
        }
        const std::uint32_t join = arm_yes.terminator.target;
        if (join == yes || join == no || join == index || !post[index][join]) {
            continue;
        }
        // The arms are phi-free, but the join may still merge values from the arm edges;
        // collapsing the branch would invalidate those incoming pairs.
        if (!function.blocks[join].phis.empty()) {
            continue;
        }
        std::vector<bool> arms(function.blocks.size(), false);
        arms[yes] = true;
        arms[no] = true;
        bool pure = true;
        for (const SsaInst& inst : arm_yes.instructions) {
            pure = pure && pureNonTrapping(inst);
        }
        for (const SsaInst& inst : arm_no.instructions) {
            pure = pure && pureNonTrapping(inst);
        }
        bool escapes = false;
        for (const SsaInst& inst : arm_yes.instructions) {
            escapes =
                escapes || (inst.dest != kNoValue && valueUsedOutside(function, inst.dest, arms));
        }
        for (const SsaInst& inst : arm_no.instructions) {
            escapes =
                escapes || (inst.dest != kNoValue && valueUsedOutside(function, inst.dest, arms));
        }
        if (!pure || escapes) {
            continue;
        }
        terminator.kind = SsaTerminator::Kind::Jump;
        terminator.target = join;
        terminator.condition = kNoValue;
        terminator.true_target = kNoValue;
        terminator.false_target = kNoValue;
        changed = true;
    }
    if (changed) {
        recomputePredecessors(function);
    }
    return changed;
}

bool inlineOneCall(SsaFunction& caller, const SsaFunction& callee, const bool only_tail) {
    if (!callee.slots.empty()) {
        // A slot is zero-initialized per call and lives in the callee's entry block; inlining
        // would move it into the caller's entry block and change its lifetime.
        return false;
    }
    if (!callee.blocks.empty() && callee.entry < callee.blocks.size() &&
        !callee.blocks[callee.entry].phis.empty()) {
        // Cloning a phi in the entry block would need a value for the split edge that does not
        // exist, so such callees are left alone.
        return false;
    }
    for (SsaBlock& block : caller.blocks) {
        for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
             ++instruction_index) {
            const SsaInst call = block.instructions[instruction_index];
            if (call.kind != SsaInst::Kind::Call || call.callee != callee.name) {
                continue;
            }
            if (callee.blocks.empty() || callee.entry >= callee.blocks.size() ||
                callee.parameters.size() != call.arguments.size()) {
                return false;
            }
            const std::size_t original_values = caller.values.size();
            std::vector<std::uint32_t> remap(callee.values.size(), kNoValue);
            for (std::size_t index = 0; index < callee.parameters.size(); ++index) {
                if (callee.parameters[index] >= remap.size()) {
                    return false;
                }
                remap[callee.parameters[index]] = call.arguments[index];
            }
            for (std::size_t value = 0; value < callee.values.size(); ++value) {
                if (remap[value] == kNoValue) {
                    remap[value] = static_cast<std::uint32_t>(caller.values.size());
                    caller.values.push_back(callee.values[value]);
                    caller.value_class.push_back(value < callee.value_class.size()
                                                     ? callee.value_class[value]
                                                     : SsaValueClass::Scalar);
                }
            }
            const auto mapped = [&](const std::uint32_t value) {
                if (value == kNoValue || value >= remap.size()) {
                    return value;
                }
                return remap[value];
            };
            // Tail-position wrapper: the call result is returned immediately and the callee
            // is a single phi-free block, so its body can replace the call in place. This
            // avoids the continuation block and result phi that otherwise make tiny callees
            // larger than the call they replace.
            if (callee.blocks.size() == 1 && callee.blocks[0].phis.empty() &&
                callee.blocks[0].terminator.kind == SsaTerminator::Kind::Return &&
                instruction_index + 1 == block.instructions.size() &&
                block.terminator.kind == SsaTerminator::Kind::Return &&
                block.terminator.value == call.dest) {
                std::vector<SsaInst> body;
                for (const SsaInst& inst : callee.blocks[0].instructions) {
                    SsaInst copy = inst;
                    if (inst.dest != kNoValue) {
                        copy.dest = mapped(inst.dest);
                    }
                    copy.lhs = mapped(inst.lhs);
                    copy.rhs = mapped(inst.rhs);
                    for (std::uint32_t& argument : copy.arguments) {
                        argument = mapped(argument);
                    }
                    body.push_back(std::move(copy));
                }
                block.instructions.erase(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(instruction_index));
                block.instructions.insert(block.instructions.end(),
                                          std::make_move_iterator(body.begin()),
                                          std::make_move_iterator(body.end()));
                block.terminator.value = mapped(callee.blocks[0].terminator.value);
                return true;
            }
            if (only_tail) {
                // A single call site only pays for inlining as an in-place tail splice; the
                // general path adds a continuation block and can duplicate the body.
                caller.values.resize(original_values);
                caller.value_class.resize(original_values);
                return false;
            }
            const std::uint32_t base = static_cast<std::uint32_t>(caller.blocks.size());
            std::vector<std::uint32_t> block_map(callee.blocks.size(), kNoValue);
            for (std::size_t index = 0; index < callee.blocks.size(); ++index) {
                block_map[index] = base + static_cast<std::uint32_t>(index);
            }
            std::vector<SsaBlock> clones;
            clones.reserve(callee.blocks.size());
            std::vector<std::pair<std::uint32_t, std::uint32_t>> returns;
            for (const SsaBlock& source : callee.blocks) {
                SsaBlock clone;
                clone.id = block_map[source.id];
                for (const SsaPhi& phi : source.phis) {
                    SsaPhi copy;
                    copy.dest = mapped(phi.dest);
                    copy.type = phi.type;
                    for (const auto& incoming : phi.incoming) {
                        copy.incoming.push_back(
                            {block_map[incoming.first], mapped(incoming.second)});
                    }
                    clone.phis.push_back(std::move(copy));
                }
                for (const SsaInst& inst : source.instructions) {
                    SsaInst copy = inst;
                    if (inst.dest != kNoValue) {
                        copy.dest = mapped(inst.dest);
                    }
                    copy.lhs = mapped(inst.lhs);
                    copy.rhs = mapped(inst.rhs);
                    for (std::uint32_t& argument : copy.arguments) {
                        argument = mapped(argument);
                    }
                    clone.instructions.push_back(std::move(copy));
                }
                clone.terminator = source.terminator;
                clone.terminator.value = mapped(source.terminator.value);
                clone.terminator.condition = mapped(source.terminator.condition);
                switch (source.terminator.kind) {
                case SsaTerminator::Kind::Return:
                    returns.push_back({clone.id, clone.terminator.value});
                    clone.terminator = SsaTerminator{};
                    clone.terminator.kind = SsaTerminator::Kind::Jump;
                    break;
                case SsaTerminator::Kind::Jump:
                    clone.terminator.target = block_map[source.terminator.target];
                    break;
                case SsaTerminator::Kind::Branch:
                    clone.terminator.true_target = block_map[source.terminator.true_target];
                    clone.terminator.false_target = block_map[source.terminator.false_target];
                    break;
                default:
                    break;
                }
                clones.push_back(std::move(clone));
            }
            if (call.dest != kNoValue && returns.empty()) {
                // No Return reaches the caller, so the split tail could only use an undefined
                // value: leaving the call in place is the sound rewrite.
                caller.values.resize(original_values);
                caller.value_class.resize(original_values);
                return false;
            }
            const std::uint32_t continuation =
                base + static_cast<std::uint32_t>(callee.blocks.size());
            for (SsaBlock& clone : clones) {
                if (clone.terminator.kind == SsaTerminator::Kind::Jump &&
                    clone.terminator.target == kNoValue) {
                    clone.terminator.target = continuation;
                }
            }
            SsaBlock tail;
            tail.id = continuation;
            tail.instructions.assign(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(instruction_index + 1),
                                     block.instructions.end());
            tail.terminator = block.terminator;
            if (call.dest != kNoValue) {
                SsaPhi phi;
                phi.dest = call.dest;
                phi.type = call.type;
                for (const auto& returned : returns) {
                    phi.incoming.push_back(returned);
                }
                if (!phi.incoming.empty()) {
                    tail.phis.push_back(std::move(phi));
                }
            }
            const std::uint32_t split_block = block.id;
            std::vector<std::uint32_t> split_targets;
            if (block.terminator.kind == SsaTerminator::Kind::Jump) {
                split_targets.push_back(block.terminator.target);
            } else if (block.terminator.kind == SsaTerminator::Kind::Branch) {
                split_targets.push_back(block.terminator.true_target);
                split_targets.push_back(block.terminator.false_target);
            }
            block.instructions.erase(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(instruction_index),
                                     block.instructions.end());
            block.terminator = SsaTerminator{};
            block.terminator.kind = SsaTerminator::Kind::Jump;
            block.terminator.target = block_map[callee.entry];
            caller.blocks.insert(caller.blocks.end(), std::make_move_iterator(clones.begin()),
                                 std::make_move_iterator(clones.end()));
            caller.blocks.push_back(std::move(tail));
            // The old terminator now lives in the continuation block, so successor phis fed by
            // this edge must name the continuation instead of the split block.
            for (const std::uint32_t target : split_targets) {
                if (target >= caller.blocks.size()) {
                    continue;
                }
                for (SsaPhi& phi : caller.blocks[target].phis) {
                    for (auto& incoming : phi.incoming) {
                        if (incoming.first == split_block) {
                            incoming.first = continuation;
                        }
                    }
                }
            }
            recomputePredecessors(caller);
            return true;
        }
    }
    return false;
}

bool inlineFunctions(SsaProgram& program) {
    bool changed = false;
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t function = 0; function < program.functions.size(); ++function) {
        index[program.functions[function].name] = function;
    }
    const std::size_t count = program.functions.size();
    std::vector<std::vector<std::size_t>> edges(count);
    std::vector<std::size_t> sites(count, 0);
    for (std::size_t function = 0; function < count; ++function) {
        for (const SsaBlock& block : program.functions[function].blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind != SsaInst::Kind::Call) {
                    continue;
                }
                const auto target = index.find(inst.callee);
                if (target != index.end()) {
                    edges[function].push_back(target->second);
                    ++sites[target->second];
                }
            }
        }
    }
    if (index.size() != program.functions.size()) {
        // Duplicate function names make "the callee" ambiguous: verification resolves the first
        // definition, so inlining by name could splice a different body.
        return false;
    }
    std::vector<bool> recursive(count, false);
    for (std::size_t function = 0; function < count; ++function) {
        std::vector<bool> seen(count, false);
        std::vector<std::size_t> stack{function};
        while (!stack.empty()) {
            const std::size_t node = stack.back();
            stack.pop_back();
            for (const std::size_t target : edges[node]) {
                if (target == function) {
                    recursive[function] = true;
                }
                if (!seen[target]) {
                    seen[target] = true;
                    stack.push_back(target);
                }
            }
        }
    }
    for (std::size_t function = 0; function < program.functions.size(); ++function) {
        if (recursive[function]) {
            continue;
        }
        for (;;) {
            bool inlined = false;
            for (std::size_t callee = 0; callee < program.functions.size(); ++callee) {
                if (callee == function || recursive[callee]) {
                    continue;
                }
                const std::size_t size = instructionCount(program.functions[callee].blocks);
                const std::size_t caller_size =
                    instructionCount(program.functions[function].blocks);
                // Growth budget: a single call site only pays for inlining when the
                // callee is a tail-position wrapper (handled inside inlineOneCall),
                // so freshly duplicated bodies require at least two call sites.
                const SsaFunction& candidate = program.functions[callee];
                const bool tail_wrapper =
                    candidate.blocks.size() == 1 && candidate.blocks[0].phis.empty() &&
                    candidate.blocks[0].terminator.kind == SsaTerminator::Kind::Return;
                if (size == 0 || size > 40 || caller_size + size > 200 ||
                    (sites[callee] < 2 && !tail_wrapper)) {
                    continue;
                }
                if (inlineOneCall(program.functions[function], program.functions[callee],
                                  sites[callee] < 2)) {
                    inlined = true;
                    changed = true;
                    break;
                }
            }
            if (!inlined) {
                break;
            }
        }
    }
    return changed;
}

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
            } else if (inst.kind == SsaInst::Kind::Alloca) {
                out << "alloca slot" << inst.slot << ' ' << typeText(inst.type);
            } else if (inst.kind == SsaInst::Kind::Load) {
                out << "load " << typeText(inst.type) << " slot" << inst.slot << " +" << inst.offset
                    << " w" << inst.width << " from " << valueName(inst.address);
            } else if (inst.kind == SsaInst::Kind::Store) {
                out << "store slot" << inst.slot << " +" << inst.offset << " w" << inst.width
                    << " from " << valueName(inst.address) << " value " << valueName(inst.lhs);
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

// ---------------------------------------------------------------- M10b: memory passes

bool isMemoryAccess(const SsaInst& inst) {
    return inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Store;
}

// Conservative alias analysis (m10b.alias.1): addresses exist only as alloca results, so two
// distinct slots never denote the same storage (verifier V4/V9). The memory passes below call
// this query directly; no alias pipeline stage exists, because the answer is O(1) and carries
// no state that a stage could compute once and cache.
Alias aliasOf(const SsaInst& left, const SsaInst& right) {
    if (!isMemoryAccess(left) || !isMemoryAccess(right)) {
        return Alias::MayAlias;
    }
    if (left.slot != right.slot) {
        return Alias::NoAlias;
    }
    const bool overlap =
        left.offset < right.offset + right.width && right.offset < left.offset + left.width;
    if (!overlap) {
        return Alias::NoAlias;
    }
    if (left.slot == right.slot && left.offset == right.offset && left.width == right.width) {
        return Alias::MustAlias;
    }
    return Alias::MayAlias;
}

bool memoryWriter(const SsaInst& inst) {
    return inst.kind == SsaInst::Kind::Call || hasEffect(inst.effects, SsaEffect::WriteMemory) ||
           hasEffect(inst.effects, SsaEffect::UnknownExternal);
}

// Drop values that are neither defined nor used and renumber the rest. Address values only
// exist as alloca results (V9), so removing the alloca removes the value.
void compactValues(SsaFunction& function) {
    std::vector<bool> defined(function.values.size(), false);
    for (const std::uint32_t parameter : function.parameters) {
        if (parameter < defined.size()) {
            defined[parameter] = true;
        }
    }
    std::vector<bool> used(function.values.size(), false);
    const auto use = [&](const std::uint32_t value) {
        if (value != kNoValue && value < used.size()) {
            used[value] = true;
        }
    };
    for (const SsaBlock& block : function.blocks) {
        for (const SsaPhi& phi : block.phis) {
            defined[phi.dest] = true;
            for (const auto& incoming : phi.incoming) {
                use(incoming.second);
            }
        }
        for (const SsaInst& inst : block.instructions) {
            if (inst.dest != kNoValue && inst.dest < defined.size()) {
                defined[inst.dest] = true;
            }
            use(inst.lhs);
            use(inst.rhs);
            use(inst.address);
            for (const std::uint32_t argument : inst.arguments) {
                use(argument);
            }
        }
        if (block.terminator.has_value) {
            use(block.terminator.value);
        }
        use(block.terminator.condition);
    }
    std::vector<std::uint32_t> remap(function.values.size(), kNoValue);
    std::vector<TypeKind> values;
    std::vector<SsaValueClass> classes;
    for (std::size_t value = 0; value < function.values.size(); ++value) {
        if (!defined[value] && !used[value]) {
            continue;
        }
        remap[value] = static_cast<std::uint32_t>(values.size());
        values.push_back(function.values[value]);
        classes.push_back(function.value_class[value]);
    }
    if (values.size() == function.values.size()) {
        return;
    }
    const auto move = [&](std::uint32_t& value) {
        if (value != kNoValue && value < remap.size()) {
            value = remap[value];
        }
    };
    for (std::uint32_t& parameter : function.parameters) {
        move(parameter);
    }
    for (SsaBlock& block : function.blocks) {
        for (SsaPhi& phi : block.phis) {
            move(phi.dest);
            for (auto& incoming : phi.incoming) {
                move(incoming.second);
            }
        }
        for (SsaInst& inst : block.instructions) {
            move(inst.dest);
            move(inst.lhs);
            move(inst.rhs);
            move(inst.address);
            for (std::uint32_t& argument : inst.arguments) {
                move(argument);
            }
        }
        if (block.terminator.has_value) {
            move(block.terminator.value);
        }
        if (block.terminator.condition != kNoValue) {
            move(block.terminator.condition);
        }
    }
    function.values = std::move(values);
    function.value_class = std::move(classes);
}

bool storeForward(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size();) {
            const SsaInst& load = block.instructions[index];
            if (load.kind != SsaInst::Kind::Load || load.dest == kNoValue) {
                ++index;
                continue;
            }
            bool forwarded = false;
            for (std::size_t back = index; back-- > 0;) {
                const SsaInst& prior = block.instructions[back];
                if (prior.kind == SsaInst::Kind::Store && prior.slot == load.slot &&
                    prior.offset == load.offset && prior.width == load.width) {
                    const std::uint32_t stored = prior.lhs;
                    const std::uint32_t dest = load.dest;
                    block.instructions.erase(block.instructions.begin() +
                                             static_cast<std::ptrdiff_t>(index));
                    replaceValue(function, dest, stored);
                    changed = true;
                    forwarded = true;
                    break;
                }
                // aliasOf answers MayAlias for a call, so one test covers both barriers.
                if (memoryWriter(prior) && aliasOf(prior, load) != Alias::NoAlias) {
                    break;
                }
            }
            if (!forwarded) {
                ++index;
            }
        }
    }
    return changed;
}

bool loadCse(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size();) {
            const SsaInst& load = block.instructions[index];
            if (load.kind != SsaInst::Kind::Load || load.dest == kNoValue) {
                ++index;
                continue;
            }
            bool merged = false;
            for (std::size_t back = index; back-- > 0;) {
                const SsaInst& prior = block.instructions[back];
                if (prior.kind == SsaInst::Kind::Load && prior.slot == load.slot &&
                    prior.offset == load.offset && prior.width == load.width) {
                    const std::uint32_t earlier = prior.dest;
                    const std::uint32_t dest = load.dest;
                    block.instructions.erase(block.instructions.begin() +
                                             static_cast<std::ptrdiff_t>(index));
                    replaceValue(function, dest, earlier);
                    changed = true;
                    merged = true;
                    break;
                }
                // aliasOf answers MayAlias for a call, so one test covers both barriers.
                if (memoryWriter(prior) && aliasOf(prior, load) != Alias::NoAlias) {
                    break;
                }
            }
            if (!merged) {
                ++index;
            }
        }
    }
    return changed;
}

bool deadStoreElimination(SsaFunction& function) {
    bool changed = false;
    for (SsaBlock& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size();) {
            const SsaInst& store = block.instructions[index];
            if (store.kind != SsaInst::Kind::Store) {
                ++index;
                continue;
            }
            bool dead = false;
            for (std::size_t ahead = index + 1; ahead < block.instructions.size(); ++ahead) {
                const SsaInst& later = block.instructions[ahead];
                if (later.kind == SsaInst::Kind::Store && later.slot == store.slot &&
                    later.offset == store.offset && later.width == store.width) {
                    dead = true;
                    break;
                }
                // No load barrier is needed: store-forward has already replaced every load that
                // reads this exact access (load-cse, between them, only removes more loads), and
                // V5/V6/V11 admit no other overlapping access to one slot. The memory writers
                // that remain (calls, unknown effects) are covered here.
                if (memoryWriter(later) && aliasOf(later, store) != Alias::NoAlias) {
                    break;
                }
            }
            if (dead) {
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

bool sroa(SsaFunction& function) {
    bool changed = false;
    for (std::size_t slot_index = 0; slot_index < function.slots.size(); ++slot_index) {
        const SsaSlot slot = function.slots[slot_index];
        if (slot.aggregate == kNoValue) {
            continue;
        }
        const SsaAggregate& aggregate = function.aggregates[slot.aggregate];
        if (aggregate.fields.size() < 2) {
            continue;
        }
        std::uint32_t alloca_value = kNoValue;
        std::uint32_t alloca_block = kNoValue;
        std::size_t alloca_index = 0;
        for (const SsaBlock& block : function.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const SsaInst& inst = block.instructions[index];
                if (inst.kind == SsaInst::Kind::Alloca && inst.slot == slot.id) {
                    alloca_value = inst.dest;
                    alloca_block = block.id;
                    alloca_index = index;
                }
            }
        }
        if (alloca_value == kNoValue || alloca_block >= function.blocks.size()) {
            continue;
        }
        std::vector<std::uint32_t> field_slots;
        std::vector<std::uint32_t> field_addresses;
        std::vector<SsaInst> allocas;
        for (const SsaField& field : aggregate.fields) {
            SsaSlot created;
            created.id = static_cast<std::uint32_t>(function.slots.size());
            created.byte_size = field.byte_size;
            created.alignment = field.byte_size;
            created.element = field.type;
            const std::uint32_t address = newValue(function, field.type, SsaValueClass::Address);
            field_slots.push_back(created.id);
            field_addresses.push_back(address);
            function.slots.push_back(created);
            SsaInst alloca_inst;
            alloca_inst.kind = SsaInst::Kind::Alloca;
            alloca_inst.dest = address;
            alloca_inst.type = field.type;
            alloca_inst.slot = created.id;
            allocas.push_back(std::move(alloca_inst));
        }
        SsaBlock& owner = function.blocks[alloca_block];
        owner.instructions.erase(owner.instructions.begin() +
                                 static_cast<std::ptrdiff_t>(alloca_index));
        owner.instructions.insert(owner.instructions.begin() +
                                      static_cast<std::ptrdiff_t>(alloca_index),
                                  allocas.begin(), allocas.end());
        for (SsaBlock& block : function.blocks) {
            for (SsaInst& inst : block.instructions) {
                if (!isMemoryAccess(inst) || inst.address != alloca_value) {
                    continue;
                }
                for (std::size_t field = 0; field < aggregate.fields.size(); ++field) {
                    if (aggregate.fields[field].offset == inst.offset &&
                        aggregate.fields[field].byte_size == inst.width) {
                        inst.address = field_addresses[field];
                        inst.slot = field_slots[field];
                        inst.offset = 0;
                        break;
                    }
                }
            }
        }
        changed = true;
    }
    if (changed) {
        // Rebuild the slot table: the aggregate slot and any slot without an alloca disappear.
        std::vector<std::uint32_t> remap(function.slots.size(), kNoValue);
        std::vector<SsaSlot> kept;
        for (std::size_t index = 0; index < function.slots.size(); ++index) {
            bool used = false;
            for (const SsaBlock& block : function.blocks) {
                for (const SsaInst& inst : block.instructions) {
                    used = used || (inst.kind == SsaInst::Kind::Alloca && inst.slot == index);
                }
            }
            if (!used) {
                continue;
            }
            SsaSlot slot = function.slots[index];
            slot.id = static_cast<std::uint32_t>(kept.size());
            remap[index] = slot.id;
            kept.push_back(slot);
        }
        for (SsaBlock& block : function.blocks) {
            for (SsaInst& inst : block.instructions) {
                if (inst.kind == SsaInst::Kind::Alloca || isMemoryAccess(inst)) {
                    if (inst.slot < remap.size()) {
                        inst.slot = remap[inst.slot];
                    }
                }
            }
        }
        function.slots = std::move(kept);
        compactValues(function);
    }
    return changed;
}

bool slotPromote(SsaFunction& function) {
    if (function.slots.empty()) {
        return false;
    }
    recomputePredecessors(function);
    const std::vector<std::vector<bool>> dom = dominators(function);
    struct Access {
        std::uint32_t block = kNoValue;
        std::size_t index = 0;
    };
    bool changed = false;
    for (std::size_t slot_index = 0; slot_index < function.slots.size(); ++slot_index) {
        std::vector<Access> loads;
        std::vector<Access> stores;
        std::uint32_t alloca_value = kNoValue;
        std::uint32_t alloca_block = kNoValue;
        std::size_t alloca_index = 0;
        for (const SsaBlock& block : function.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const SsaInst& inst = block.instructions[index];
                if (inst.kind == SsaInst::Kind::Alloca && inst.slot == slot_index) {
                    alloca_value = inst.dest;
                    alloca_block = block.id;
                    alloca_index = index;
                } else if (inst.slot == slot_index && inst.kind == SsaInst::Kind::Load) {
                    loads.push_back({block.id, index});
                } else if (inst.slot == slot_index && inst.kind == SsaInst::Kind::Store) {
                    stores.push_back({block.id, index});
                }
            }
        }
        // A store-only slot's write has no observer under the no-escape substrate, but removing
        // slot writes belongs to DCE, so promotion declines instead of erasing it.
        // Promotion models one scalar value per slot; aggregate slots are SROA's job (05 §2(2)).
        if (function.slots[slot_index].aggregate != kNoValue) {
            continue;
        }
        if (alloca_value == kNoValue || stores.size() != 1 || loads.empty()) {
            continue;
        }
        const Access store = stores.front();
        bool dominated = true;
        for (const Access& load : loads) {
            const bool same_block = load.block == store.block && load.index > store.index;
            // dominators() is indexed dom[block][dominator]: the store's block must dominate.
            const bool later_block = load.block != store.block && dom[load.block][store.block];
            if (!same_block && !later_block) {
                dominated = false;
                break;
            }
        }
        if (!dominated) {
            continue;
        }
        const std::uint32_t stored = function.blocks[store.block].instructions[store.index].lhs;
        for (const Access& load : loads) {
            replaceValue(function, function.blocks[load.block].instructions[load.index].dest,
                         stored);
        }
        // Erase from the highest index down within each block so positions stay valid.
        std::vector<std::pair<std::uint32_t, std::size_t>> erased;
        erased.reserve(loads.size() + 2);
        for (const Access& load : loads) {
            erased.emplace_back(load.block, load.index);
        }
        erased.emplace_back(store.block, store.index);
        erased.emplace_back(alloca_block, alloca_index);
        std::sort(erased.begin(), erased.end(), [](const auto& left, const auto& right) {
            return left.first != right.first ? left.first > right.first
                                             : left.second > right.second;
        });
        for (const auto& [block_id, index] : erased) {
            SsaBlock& block = function.blocks[block_id];
            block.instructions.erase(block.instructions.begin() +
                                     static_cast<std::ptrdiff_t>(index));
        }
        changed = true;
    }
    if (changed) {
        compactValues(function);
        // The slot table must match the remaining allocas.
        std::vector<std::uint32_t> remap(function.slots.size(), kNoValue);
        std::vector<SsaSlot> kept;
        for (std::size_t index = 0; index < function.slots.size(); ++index) {
            bool used = false;
            for (const SsaBlock& block : function.blocks) {
                for (const SsaInst& inst : block.instructions) {
                    used = used || (inst.kind == SsaInst::Kind::Alloca && inst.slot == index);
                }
            }
            if (!used) {
                continue;
            }
            SsaSlot slot = function.slots[index];
            slot.id = static_cast<std::uint32_t>(kept.size());
            remap[index] = slot.id;
            kept.push_back(slot);
        }
        for (SsaBlock& block : function.blocks) {
            for (SsaInst& inst : block.instructions) {
                if (inst.kind == SsaInst::Kind::Alloca || isMemoryAccess(inst)) {
                    if (inst.slot < remap.size()) {
                        inst.slot = remap[inst.slot];
                    }
                }
            }
        }
        function.slots = std::move(kept);
    }
    return changed;
}

bool loadLicm(SsaFunction& function) {
    bool changed = false;
    const std::vector<Loop> loops = naturalLoops(function, dominators(function));
    for (const Loop& loop : loops) {
        const std::uint32_t preheader = loopPreheader(function, loop);
        if (preheader == kNoValue) {
            continue;
        }
        std::vector<std::uint32_t> written;
        for (std::size_t member = 0; member < loop.members.size(); ++member) {
            if (!loop.members[member]) {
                continue;
            }
            for (const SsaInst& inst : function.blocks[member].instructions) {
                if (inst.kind == SsaInst::Kind::Call && memoryWriter(inst)) {
                    written.push_back(kNoValue);
                }
                if (inst.kind == SsaInst::Kind::Store) {
                    written.push_back(inst.address);
                }
            }
        }
        for (std::size_t member = 0; member < loop.members.size(); ++member) {
            if (!loop.members[member]) {
                continue;
            }
            SsaBlock& block = function.blocks[member];
            for (std::size_t index = 0; index < block.instructions.size();) {
                const SsaInst& load = block.instructions[index];
                if (load.kind != SsaInst::Kind::Load) {
                    ++index;
                    continue;
                }
                bool blocked = false;
                for (const std::uint32_t address : written) {
                    if (address == kNoValue || (isMemoryAccess(load) && address == load.address)) {
                        blocked = true;
                        break;
                    }
                }
                if (blocked) {
                    ++index;
                    continue;
                }
                SsaInst moved = load;
                block.instructions.erase(block.instructions.begin() +
                                         static_cast<std::ptrdiff_t>(index));
                function.blocks[preheader].instructions.push_back(std::move(moved));
                changed = true;
            }
        }
    }
    return changed;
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
        bool (*run_program)(SsaProgram&);
        bool program_level;
    };
    static const Stage o1_pipeline[] = {
        {"slot-promote", slotPromote, nullptr, false},
        {"sccp", sccp, nullptr, false},
        {"constant-fold", constantFold, nullptr, false},
        {"instruction-combine", instructionCombine, nullptr, false},
        {"cfg-prune", removeUnreachable, nullptr, false},
        {"cfg-merge", mergeBlocks, nullptr, false},
        {"gvn", gvn, nullptr, false},
        {"dce", dce, nullptr, false},
        {"cfg-prune-final", removeUnreachable, nullptr, false},
    };
    static const Stage o2_pipeline[] = {
        {"sroa", sroa, nullptr, false},
        {"slot-promote", slotPromote, nullptr, false},
        {"store-forward", storeForward, nullptr, false},
        {"load-cse", loadCse, nullptr, false},
        {"dse", deadStoreElimination, nullptr, false},
        {"sccp", sccp, nullptr, false},
        {"constant-fold", constantFold, nullptr, false},
        {"instruction-combine", instructionCombine, nullptr, false},
        {"cfg-prune", removeUnreachable, nullptr, false},
        {"cfg-merge", mergeBlocks, nullptr, false},
        {"loop-canonicalize", canonicalizeLoops, nullptr, false},
        {"licm", licm, nullptr, false},
        {"iv-simplify", ivSimplify, nullptr, false},
        {"strength-reduce", strengthReduce, nullptr, false},
        {"load-licm", loadLicm, nullptr, false},
        {"gvn", gvn, nullptr, false},
        {"adce", adce, nullptr, false},
        {"dce", dce, nullptr, false},
        {"cfg-merge", mergeBlocks, nullptr, false},
        {"inline", nullptr, inlineFunctions, true},
        {"sccp", sccp, nullptr, false},
        {"constant-fold", constantFold, nullptr, false},
        {"cfg-prune", removeUnreachable, nullptr, false},
        {"cfg-prune-final", removeUnreachable, nullptr, false},
    };
    const Stage* begin = o1_pipeline;
    const Stage* last = begin + std::size(o1_pipeline);
    if (options.level == Level::O2) {
        begin = o2_pipeline;
        last = begin + std::size(o2_pipeline);
    }

    const auto start = std::chrono::steady_clock::now();
    for (const Stage* stage_it = begin; stage_it != last; ++stage_it) {
        const Stage& stage = *stage_it;
        const PassContract declared = contract(stage.name);
        const std::size_t before = instructionCount(program);
        const auto stage_start = std::chrono::steady_clock::now();
        bool changed = false;
        if (stage.program_level) {
            changed = stage.run_program(program);
        } else {
            for (SsaFunction& function : program.functions) {
                changed = stage.run(function) || changed;
            }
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
