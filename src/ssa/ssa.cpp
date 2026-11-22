#include "langc/ssa/ssa.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace langc::ssa {
namespace {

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

std::vector<std::uint32_t> successorsOf(const mir::MirBlock& block) {
    std::vector<std::uint32_t> result;
    switch (block.terminator.kind) {
    case mir::MirTerminator::Kind::Jump:
        result.push_back(block.terminator.target);
        break;
    case mir::MirTerminator::Kind::Branch:
        result.push_back(block.terminator.true_target);
        result.push_back(block.terminator.false_target);
        break;
    default:
        break;
    }
    return result;
}

std::vector<std::uint32_t> reversePostorder(const mir::MirFunction& function) {
    std::vector<std::uint8_t> state(function.blocks.size(), 0);
    std::vector<std::uint32_t> order;
    const auto visit = [&](const auto& self, const std::uint32_t id) -> void {
        if (state[id] == 1) {
            throw std::runtime_error("MIR loop is not supported by the MVP");
        }
        if (state[id] == 2) {
            return;
        }
        state[id] = 1;
        for (const std::uint32_t next : successorsOf(function.blocks[id])) {
            self(self, next);
        }
        state[id] = 2;
        order.push_back(id);
    };
    visit(visit, function.entry);
    std::reverse(order.begin(), order.end());
    return order;
}

class Builder final {
  public:
    explicit Builder(const mir::MirFunction& function) : mir_(function) {
        out_.name = function.name;
        out_.result = function.result;
        out_.entry = function.entry;
        out_.blocks.resize(function.blocks.size());
        for (std::size_t index = 0; index < out_.blocks.size(); ++index) {
            out_.blocks[index].id = static_cast<std::uint32_t>(index);
            out_.blocks[index].predecessors = function.blocks[index].predecessors;
            out_.blocks[index].terminator.kind = SsaTerminator::Kind::Unreachable;
        }
        out_.parameters.reserve(function.parameters.size());
        for (const std::uint32_t parameter : function.parameters) {
            const std::uint32_t value = newValue(function.locals[parameter].type);
            out_.parameters.push_back(value);
        }
    }

    SsaFunction run() {
        const std::vector<std::uint32_t> order = reversePostorder(mir_);
        std::vector<std::vector<std::uint32_t>> env(mir_.blocks.size());
        for (const std::uint32_t id : order) {
            const mir::MirBlock& block = mir_.blocks[id];
            SsaBlock& out = out_.blocks[id];
            out.id = id;
            out.predecessors = block.predecessors;
            env[id].assign(mir_.locals.size(), kNoValue);
            if (id == mir_.entry) {
                for (std::size_t index = 0; index < mir_.parameters.size(); ++index) {
                    env[id][mir_.parameters[index]] = out_.parameters[index];
                }
            } else {
                for (std::size_t local = 0; local < mir_.locals.size(); ++local) {
                    bool present = true;
                    std::uint32_t first = kNoValue;
                    for (const std::uint32_t predecessor : block.predecessors) {
                        if (predecessor >= env.size() || local >= env[predecessor].size() ||
                            env[predecessor][local] == kNoValue) {
                            present = false;
                            break;
                        }
                        if (first == kNoValue) {
                            first = env[predecessor][local];
                        } else if (first != env[predecessor][local]) {
                            first = 0xfffffffeU;
                        }
                    }
                    if (!present) {
                        continue;
                    }
                    if (first != 0xfffffffeU) {
                        env[id][local] = first;
                        continue;
                    }
                    SsaPhi phi;
                    phi.dest = newValue(mir_.locals[local].type);
                    phi.type = mir_.locals[local].type;
                    for (const std::uint32_t predecessor : block.predecessors) {
                        const std::uint32_t value = env[predecessor][local];
                        phi.incoming.emplace_back(predecessor, value);
                    }
                    out.phis.push_back(std::move(phi));
                    env[id][local] = out.phis.back().dest;
                }
            }

            const auto lookup = [&](const std::uint32_t local) {
                if (local >= env[id].size() || env[id][local] == kNoValue) {
                    throw std::runtime_error("SSA use of undefined local");
                }
                return env[id][local];
            };

            for (const mir::MirInst& inst : block.instructions) {
                if (inst.kind == mir::MirInst::Kind::Move ||
                    inst.kind == mir::MirInst::Kind::StorageLive ||
                    inst.kind == mir::MirInst::Kind::StorageDead ||
                    inst.kind == mir::MirInst::Kind::Drop ||
                    inst.kind == mir::MirInst::Kind::DropIfInitialized ||
                    inst.kind == mir::MirInst::Kind::BorrowShared ||
                    inst.kind == mir::MirInst::Kind::BorrowMutable ||
                    inst.kind == mir::MirInst::Kind::BoundsCheck) {
                    throw std::runtime_error("MIR ownership operation is not lowered to SSA");
                }
                if (inst.kind == mir::MirInst::Kind::Copy) {
                    env[id][inst.dest] = lookup(inst.lhs);
                    continue;
                }
                SsaInst ssa_inst;
                ssa_inst.kind = inst.kind == mir::MirInst::Kind::Cast
                                    ? SsaInst::Kind::Cast
                                    : static_cast<SsaInst::Kind>(static_cast<int>(inst.kind));
                ssa_inst.type = inst.type;
                ssa_inst.integer = inst.integer;
                ssa_inst.boolean = inst.boolean;
                ssa_inst.unary_op = inst.unary_op;
                ssa_inst.binary_op = inst.binary_op;
                ssa_inst.callee = inst.callee;
                ssa_inst.function_index = inst.function_index;
                ssa_inst.cast_source = inst.cast_source;
                ssa_inst.cast_target = inst.cast_target;
                ssa_inst.lhs = inst.lhs == kNoValue ? kNoValue : lookup(inst.lhs);
                ssa_inst.rhs = inst.rhs == kNoValue ? kNoValue : lookup(inst.rhs);
                for (const std::uint32_t argument : inst.arguments) {
                    ssa_inst.arguments.push_back(lookup(argument));
                }
                if (inst.dest != mir::kNoValue) {
                    ssa_inst.dest = newValue(inst.type);
                    env[id][inst.dest] = ssa_inst.dest;
                }
                out.instructions.push_back(std::move(ssa_inst));
            }

            SsaTerminator terminator;
            terminator.kind =
                static_cast<SsaTerminator::Kind>(static_cast<int>(block.terminator.kind));
            terminator.has_value = block.terminator.has_value;
            terminator.value =
                block.terminator.has_value ? lookup(block.terminator.value) : kNoValue;
            terminator.target = block.terminator.target;
            terminator.condition = block.terminator.condition == mir::kNoValue
                                       ? kNoValue
                                       : lookup(block.terminator.condition);
            terminator.true_target = block.terminator.true_target;
            terminator.false_target = block.terminator.false_target;
            block_out_terminators_.push_back(terminator);
            out.terminator = block_out_terminators_.back();
        }
        return std::move(out_);
    }

  private:
    std::uint32_t newValue(const sema::TypeKind type) {
        const std::uint32_t id = static_cast<std::uint32_t>(out_.values.size());
        out_.values.push_back(type);
        return id;
    }

    const mir::MirFunction& mir_;
    SsaFunction out_;
    std::vector<SsaTerminator> block_out_terminators_;
};

struct Definition {
    std::uint32_t block = 0;
    std::size_t order = 0;
    bool defined = false;
};

std::string typeName(const sema::TypeKind type) {
    return sema::typeName(type);
}

} // namespace

SsaProgram build(const mir::MirProgram& program) {
    SsaProgram result;
    result.functions.reserve(program.functions.size());
    for (const mir::MirFunction& function : program.functions) {
        result.functions.push_back(Builder(function).run());
    }
    return result;
}

void verify(const SsaProgram& program) {
    std::unordered_map<std::string, const SsaFunction*> functions;
    for (const SsaFunction& function : program.functions) {
        functions.emplace(function.name, &function);
    }

    for (const SsaFunction& function : program.functions) {
        if (function.blocks.empty()) {
            throw std::runtime_error("SSA function has no blocks");
        }
        if (function.entry >= function.blocks.size()) {
            throw std::runtime_error("SSA entry block out of range");
        }
        std::vector<Definition> definitions(function.values.size());
        for (const std::uint32_t parameter : function.parameters) {
            if (parameter >= definitions.size() || definitions[parameter].defined) {
                throw std::runtime_error("SSA duplicate parameter value");
            }
            definitions[parameter].defined = true;
            definitions[parameter].block = function.entry;
            definitions[parameter].order = 0;
        }

        // Block ids are index keys for every later table, so validate them before indexing.
        std::vector<bool> seen_block_id(function.blocks.size(), false);
        for (const SsaBlock& block : function.blocks) {
            if (block.id >= function.blocks.size()) {
                throw std::runtime_error("SSA block id out of range");
            }
            if (seen_block_id[block.id]) {
                throw std::runtime_error("SSA duplicate block id");
            }
            if (block.id != static_cast<std::uint32_t>(&block - function.blocks.data())) {
                throw std::runtime_error("SSA block id must match its position");
            }
            seen_block_id[block.id] = true;
        }

        std::vector<std::vector<std::uint32_t>> predecessors(function.blocks.size());
        for (const SsaBlock& block : function.blocks) {
            for (const std::uint32_t next : successors(block)) {
                if (next >= function.blocks.size()) {
                    throw std::runtime_error("SSA branch target out of range");
                }
                predecessors[next].push_back(block.id);
            }
        }
        std::vector<bool> reachable(function.blocks.size(), false);
        reachable[function.entry] = true;
        std::vector<std::uint32_t> pending{function.entry};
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

        const auto type_of = [&](const std::uint32_t value) {
            if (value >= function.values.size()) {
                throw std::runtime_error("SSA value id out of range");
            }
            return function.values[value];
        };
        const auto define = [&](const std::uint32_t value, const std::uint32_t block,
                                const std::size_t order, const sema::TypeKind type) {
            if (value >= definitions.size()) {
                throw std::runtime_error("SSA destination out of range");
            }
            if (definitions[value].defined) {
                throw std::runtime_error("SSA value defined twice");
            }
            if (function.values[value] != type) {
                throw std::runtime_error("SSA value type mismatch");
            }
            definitions[value] = Definition{block, order, true};
        };

        for (const SsaBlock& block : function.blocks) {
            {
                // The cache is authoritative when maintained, and must match the real edges.
                std::vector<std::uint32_t> cached = block.predecessors;
                std::vector<std::uint32_t> computed = predecessors[block.id];
                std::sort(cached.begin(), cached.end());
                std::sort(computed.begin(), computed.end());
                if (cached != computed) {
                    throw std::runtime_error("SSA stale predecessor list");
                }
            }
            for (const SsaPhi& phi : block.phis) {
                if (phi.type != sema::TypeKind::I32 && phi.type != sema::TypeKind::Bool) {
                    throw std::runtime_error("SSA phi has invalid type");
                }
                define(phi.dest, block.id, 0, phi.type);
                if (phi.incoming.size() != predecessors[block.id].size()) {
                    throw std::runtime_error("SSA phi predecessor count mismatch");
                }
                for (const auto& [predecessor, value] : phi.incoming) {
                    if (type_of(value) != phi.type) {
                        throw std::runtime_error("SSA phi incoming type mismatch");
                    }
                    if (std::find(predecessors[block.id].begin(), predecessors[block.id].end(),
                                  predecessor) == predecessors[block.id].end()) {
                        throw std::runtime_error("SSA phi has non-predecessor");
                    }
                }
                for (std::size_t left = 0; left < phi.incoming.size(); ++left) {
                    for (std::size_t right = left + 1; right < phi.incoming.size(); ++right) {
                        if (phi.incoming[left].first == phi.incoming[right].first) {
                            throw std::runtime_error("SSA phi has duplicate predecessor");
                        }
                    }
                }
            }
            for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
                 ++instruction_index) {
                const SsaInst& inst = block.instructions[instruction_index];
                // Value-producing instructions must define their result; resultless ones would
                // otherwise be deleted by DCE while their operands stay live.
                if (inst.dest == kNoValue &&
                    (inst.kind == SsaInst::Kind::ConstInt ||
                     inst.kind == SsaInst::Kind::ConstBool || inst.kind == SsaInst::Kind::Unary ||
                     inst.kind == SsaInst::Kind::Binary || inst.kind == SsaInst::Kind::Cast)) {
                    throw std::runtime_error("SSA value-producing instruction requires a result");
                }
                if (inst.kind == SsaInst::Kind::Call && inst.dest != kNoValue &&
                    inst.type == sema::TypeKind::Unit) {
                    throw std::runtime_error("SSA unit-typed call cannot produce a value");
                }
                if (inst.dest != kNoValue) {
                    define(inst.dest, block.id, instruction_index + 1, inst.type);
                }
                switch (inst.kind) {
                case SsaInst::Kind::ConstInt:
                    if (inst.type != sema::TypeKind::I32) {
                        throw std::runtime_error("SSA integer constant type mismatch");
                    }
                    break;
                case SsaInst::Kind::ConstBool:
                    if (inst.type != sema::TypeKind::Bool) {
                        throw std::runtime_error("SSA bool constant type mismatch");
                    }
                    break;
                case SsaInst::Kind::Cast:
                    if ((inst.cast_source != sema::TypeKind::I32 &&
                         inst.cast_source != sema::TypeKind::Bool) ||
                        (inst.cast_target != sema::TypeKind::I32 &&
                         inst.cast_target != sema::TypeKind::Bool) ||
                        type_of(inst.lhs) != inst.cast_source || inst.type != inst.cast_target) {
                        throw std::runtime_error("SSA cast type mismatch");
                    }
                    break;
                case SsaInst::Kind::Unary:
                    if (inst.type != sema::TypeKind::I32 ||
                        type_of(inst.lhs) != sema::TypeKind::I32) {
                        throw std::runtime_error("SSA unary type mismatch");
                    }
                    break;
                case SsaInst::Kind::Binary: {
                    const sema::TypeKind lhs = type_of(inst.lhs);
                    const sema::TypeKind rhs = type_of(inst.rhs);
                    if (lhs != rhs) {
                        throw std::runtime_error("SSA binary operand type mismatch");
                    }
                    const bool comparison = inst.binary_op == sema::HirExpr::BinaryOp::Equal ||
                                            inst.binary_op == sema::HirExpr::BinaryOp::NotEqual ||
                                            inst.binary_op == sema::HirExpr::BinaryOp::Less ||
                                            inst.binary_op == sema::HirExpr::BinaryOp::LessEqual ||
                                            inst.binary_op == sema::HirExpr::BinaryOp::Greater ||
                                            inst.binary_op == sema::HirExpr::BinaryOp::GreaterEqual;
                    if (comparison && inst.type != sema::TypeKind::Bool) {
                        throw std::runtime_error("SSA comparison result type mismatch");
                    }
                    if (!comparison && inst.type != sema::TypeKind::I32) {
                        throw std::runtime_error("SSA arithmetic result type mismatch");
                    }
                    break;
                }
                case SsaInst::Kind::Call: {
                    const auto found = functions.find(inst.callee);
                    if (found == functions.end()) {
                        throw std::runtime_error("SSA call to unknown function");
                    }
                    if (found->second->result != inst.type) {
                        throw std::runtime_error("SSA call result type mismatch");
                    }
                    if (inst.arguments.size() != found->second->parameters.size()) {
                        throw std::runtime_error("SSA call arity mismatch");
                    }
                    for (std::size_t index = 0; index < inst.arguments.size(); ++index) {
                        if (type_of(inst.arguments[index]) !=
                            found->second->values[found->second->parameters[index]]) {
                            throw std::runtime_error("SSA call argument type mismatch");
                        }
                    }
                    break;
                }
                }
            }
        }

        // Dominator sets over the reachable acyclic CFG.
        std::vector<std::vector<bool>> dominators(function.blocks.size(),
                                                  std::vector<bool>(function.blocks.size(), true));
        dominators[function.entry].assign(function.blocks.size(), false);
        dominators[function.entry][function.entry] = true;
        bool changed = true;
        while (changed) {
            changed = false;
            for (const SsaBlock& block : function.blocks) {
                if (block.id == function.entry || !reachable[block.id]) {
                    continue;
                }
                std::vector<bool> next(function.blocks.size(), true);
                bool first = true;
                for (const std::uint32_t predecessor : predecessors[block.id]) {
                    if (first) {
                        next = dominators[predecessor];
                        first = false;
                    } else {
                        for (std::size_t index = 0; index < next.size(); ++index) {
                            next[index] = next[index] && dominators[predecessor][index];
                        }
                    }
                }
                next[block.id] = true;
                if (next != dominators[block.id]) {
                    dominators[block.id] = std::move(next);
                    changed = true;
                }
            }
        }

        const auto dominates = [&](const std::uint32_t definition_block,
                                   const std::uint32_t use_block) {
            return definition_block < dominators.size() && dominators[use_block][definition_block];
        };
        // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
        const auto require_defined = [&](const std::uint32_t value, const std::uint32_t block,
                                         const std::size_t order, const bool check_dominance) {
            if (value >= definitions.size() || !definitions[value].defined) {
                throw std::runtime_error("SSA use of undefined value");
            }
            const Definition& definition = definitions[value];
            if (check_dominance && !dominates(definition.block, block)) {
                throw std::runtime_error("SSA value used outside its dominator");
            }
            if (definition.block == block && definition.order >= order) {
                throw std::runtime_error("SSA use before definition in block");
            }
        };

        for (const SsaBlock& block : function.blocks) {
            const bool reachable_block = reachable[block.id];
            for (const SsaPhi& phi : block.phis) {
                for (const auto& [predecessor, value] : phi.incoming) {
                    if (predecessor >= function.blocks.size()) {
                        throw std::runtime_error("SSA phi predecessor out of range");
                    }
                    require_defined(value, predecessor, std::numeric_limits<std::size_t>::max(),
                                    reachable_block);
                }
            }
            for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
                 ++instruction_index) {
                const SsaInst& inst = block.instructions[instruction_index];
                const std::size_t order = instruction_index + 1;
                if (inst.lhs != kNoValue) {
                    require_defined(inst.lhs, block.id, order, reachable_block);
                }
                if (inst.rhs != kNoValue) {
                    require_defined(inst.rhs, block.id, order, reachable_block);
                }
                for (const std::uint32_t argument : inst.arguments) {
                    require_defined(argument, block.id, order, reachable_block);
                }
            }
            const SsaTerminator& terminator = block.terminator;
            if (terminator.kind == SsaTerminator::Kind::None) {
                throw std::runtime_error("SSA block has no terminator");
            }
            if (terminator.has_value) {
                require_defined(terminator.value, block.id, std::numeric_limits<std::size_t>::max(),
                                reachable_block);
                if (type_of(terminator.value) != function.result) {
                    throw std::runtime_error("SSA return type mismatch");
                }
            } else if (terminator.kind == SsaTerminator::Kind::Return &&
                       function.result != sema::TypeKind::Unit) {
                throw std::runtime_error("SSA missing return value");
            }
            if (terminator.kind == SsaTerminator::Kind::Branch) {
                require_defined(terminator.condition, block.id,
                                std::numeric_limits<std::size_t>::max(), reachable_block);
                if (type_of(terminator.condition) != sema::TypeKind::Bool) {
                    throw std::runtime_error("SSA branch condition is not bool");
                }
                if (terminator.true_target == terminator.false_target) {
                    throw std::runtime_error("SSA branch arms must have distinct targets");
                }
            }
        }
        (void)typeName;
    }
}

} // namespace langc::ssa
