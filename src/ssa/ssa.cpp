#include "langc/ssa/ssa.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace langc::ssa {
namespace {

bool isScalarType(const sema::TypeKind type) {
    switch (type) {
    case sema::TypeKind::I8:
    case sema::TypeKind::I16:
    case sema::TypeKind::I32:
    case sema::TypeKind::I64:
    case sema::TypeKind::Isize:
    case sema::TypeKind::U8:
    case sema::TypeKind::U16:
    case sema::TypeKind::U32:
    case sema::TypeKind::U64:
    case sema::TypeKind::Usize:
    case sema::TypeKind::F32:
    case sema::TypeKind::F64:
    case sema::TypeKind::Bool:
        return true;
    case sema::TypeKind::Unit:
    case sema::TypeKind::Never:
    case sema::TypeKind::Error:
        return false;
    }
    return false;
}

bool isIntegerType(const sema::TypeKind type) {
    return isScalarType(type) && type != sema::TypeKind::F32 && type != sema::TypeKind::F64;
}

bool isScalar(const sema::TypeKind type) {
    return isScalarType(type);
}

bool isInteger(const sema::TypeKind type) {
    return isIntegerType(type);
}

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
        if (state[id] == 2) {
            return;
        }
        if (state[id] == 1) {
            // Back edge: do not recurse; loop support is best-effort.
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
        out_.is_extern = function.is_extern;
        out_.is_c_abi = function.is_c_abi;
        out_.is_unsafe = function.is_unsafe;
        out_.is_declaration = function.is_declaration;
        out_.link_name = function.link_name;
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
        std::vector<char> processed(mir_.blocks.size(), 0);
        struct PendingPatch {
            std::uint32_t block;
            std::size_t phi_index;
            std::uint32_t predecessor;
            std::uint32_t local;
        };
        std::vector<PendingPatch> pending_patches;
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
                    bool present = false;
                    std::uint32_t first = kNoValue;
                    bool mixed = false;
                    bool has_back_edge = false;
                    for (const std::uint32_t predecessor : block.predecessors) {
                        if (predecessor >= env.size() || !processed[predecessor]) {
                            // Back-edge (not yet processed) predecessor.
                            has_back_edge = true;
                            continue;
                        }
                        if (env[predecessor].empty() || local >= env[predecessor].size() ||
                            env[predecessor][local] == kNoValue) {
                            // Variable undefined on this path; skip.
                            continue;
                        }
                        present = true;
                        if (first == kNoValue) {
                            first = env[predecessor][local];
                        } else if (first != env[predecessor][local]) {
                            mixed = true;
                        }
                    }
                    if (!present) {
                        continue;
                    }
                    if (!mixed && !has_back_edge) {
                        env[id][local] = first;
                        continue;
                    }

                    (void)first;
                    SsaPhi phi;
                    phi.dest = newValue(mir_.locals[local].type);
                    phi.type = mir_.locals[local].type;
                    std::vector<std::uint32_t> back_edge_preds;
                    for (const std::uint32_t predecessor : block.predecessors) {
                        if (predecessor >= env.size() || env[predecessor].empty() ||
                            local >= env[predecessor].size() ||
                            env[predecessor][local] == kNoValue) {
                            phi.incoming.emplace_back(predecessor, phi.dest);
                            back_edge_preds.push_back(predecessor);
                            continue;
                        }
                        const std::uint32_t value = env[predecessor][local];
                        phi.incoming.emplace_back(predecessor, value);
                    }
                    if (phi.incoming.empty()) {
                        continue;
                    }
                    out.phis.push_back(std::move(phi));
                    const std::size_t phi_index = out.phis.size() - 1;
                    for (const std::uint32_t pred : back_edge_preds) {
                        pending_patches.push_back(
                            {id, phi_index, pred, static_cast<std::uint32_t>(local)});
                    }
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
                ssa_inst.floating = inst.floating;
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
            processed[id] = 1;
        }
        for (const PendingPatch& patch : pending_patches) {
            if (patch.block >= out_.blocks.size())
                continue;
            SsaBlock& blk = out_.blocks[patch.block];
            if (patch.phi_index >= blk.phis.size())
                continue;
            SsaPhi& phi = blk.phis[patch.phi_index];
            for (auto& incoming : phi.incoming) {
                if (incoming.first != patch.predecessor)
                    continue;
                std::uint32_t value = phi.dest;
                if (patch.predecessor < env.size() && !env[patch.predecessor].empty() &&
                    patch.local < env[patch.predecessor].size() &&
                    env[patch.predecessor][patch.local] != kNoValue) {
                    value = env[patch.predecessor][patch.local];
                }
                incoming.second = value;
            }
        }
        return std::move(out_);
    }

  private:
    std::uint32_t newValue(const sema::TypeKind type) {
        const std::uint32_t id = langc::ssa::newValue(out_, type, SsaValueClass::Scalar);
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

const char* kindName(const SsaInst::Kind kind) {
    switch (kind) {
    case SsaInst::Kind::ConstInt:
        return "ConstInt";
    case SsaInst::Kind::ConstBool:
        return "ConstBool";
    case SsaInst::Kind::ConstFloat:
        return "ConstFloat";
    case SsaInst::Kind::Unary:
        return "Unary";
    case SsaInst::Kind::Binary:
        return "Binary";
    case SsaInst::Kind::Call:
        return "Call";
    case SsaInst::Kind::Cast:
        return "Cast";
    case SsaInst::Kind::Alloca:
        return "Alloca";
    case SsaInst::Kind::Load:
        return "Load";
    case SsaInst::Kind::Store:
        return "Store";
    }
    return "unknown";
}

std::string effectName(const SsaEffect effects) {
    const std::uint32_t mask = static_cast<std::uint32_t>(effects);
    if (mask == 0) {
        return "None";
    }
    const std::pair<SsaEffect, const char*> parts[] = {
        {SsaEffect::ReadMemory, "ReadMemory"},
        {SsaEffect::WriteMemory, "WriteMemory"},
        {SsaEffect::Allocate, "Allocate"},
        {SsaEffect::Free, "Free"},
        {SsaEffect::MayTrap, "MayTrap"},
        {SsaEffect::NoReturn, "NoReturn"},
        {SsaEffect::UnknownExternal, "UnknownExternal"},
    };
    std::string text;
    for (const auto& [bit, name] : parts) {
        if ((mask & static_cast<std::uint32_t>(bit)) != 0) {
            text += text.empty() ? name : std::string("|") + name;
        }
    }
    return text;
}

std::uint64_t byteWidth(const sema::TypeKind type) {
    switch (type) {
    case sema::TypeKind::I32:
        return 4;
    case sema::TypeKind::Bool:
        return 1;
    default:
        return 0;
    }
}

std::uint64_t alignUp(const std::uint64_t value, const std::uint64_t alignment) {
    return ((value + alignment - 1) / alignment) * alignment;
}

} // namespace

std::uint32_t newValue(SsaFunction& function, const sema::TypeKind type,
                       const SsaValueClass value_class) {
    const std::uint32_t id = static_cast<std::uint32_t>(function.values.size());
    function.values.push_back(type);
    function.value_class.push_back(value_class);
    return id;
}

SsaEffect effectsFor(const SsaProgram& program, const SsaInst& inst) {
    switch (inst.kind) {
    case SsaInst::Kind::ConstInt:
    case SsaInst::Kind::ConstBool:
    case SsaInst::Kind::ConstFloat:
    case SsaInst::Kind::Cast:
    case SsaInst::Kind::Alloca:
        return SsaEffect::None;
    case SsaInst::Kind::Load:
        return SsaEffect::ReadMemory;
    case SsaInst::Kind::Store:
        return SsaEffect::WriteMemory;
    case SsaInst::Kind::Unary:
        return inst.unary_op == sema::HirExpr::UnaryOp::Negate ? SsaEffect::MayTrap
                                                               : SsaEffect::None;
    case SsaInst::Kind::Binary:
        switch (inst.binary_op) {
        case sema::HirExpr::BinaryOp::Add:
        case sema::HirExpr::BinaryOp::Subtract:
        case sema::HirExpr::BinaryOp::Multiply:
        case sema::HirExpr::BinaryOp::Divide:
        case sema::HirExpr::BinaryOp::Remainder:
            return SsaEffect::MayTrap;
        default:
            return SsaEffect::None;
        }
    case SsaInst::Kind::Call: {
        std::size_t index = 0;
        bool found = false;
        for (std::size_t candidate = 0; candidate < program.functions.size(); ++candidate) {
            if (program.functions[candidate].name == inst.callee) {
                index = candidate;
                found = true;
                break;
            }
        }
        if (!found) {
            throw std::runtime_error("SSA call to unknown function");
        }
        SsaEffect declared = SsaEffect::None;
        bool has_declaration = false;
        for (const SsaFunctionEffects& entry : program.call_effects) {
            if (entry.function == index) {
                // Duplicates are rejected once, program-wide, at the top of verify().
                has_declaration = true;
                declared = entry.effects;
            }
        }
        if (!has_declaration) {
            throw std::runtime_error("SSA call to " + inst.callee + " has no effect declaration");
        }
        return SsaEffect::ReadMemory | SsaEffect::WriteMemory | SsaEffect::MayTrap |
               SsaEffect::UnknownExternal | declared;
    }
    }
    return SsaEffect::None;
}

SsaProgram build(const mir::MirProgram& program) {
    SsaProgram result;
    result.functions.reserve(program.functions.size());
    for (const mir::MirFunction& function : program.functions) {
        result.functions.push_back(Builder(function).run());
    }
    // Lowering emits no memory operations; every callee gets the conservative declaration M10b
    // requires.
    result.call_effects.reserve(result.functions.size());
    for (std::size_t index = 0; index < result.functions.size(); ++index) {
        result.call_effects.push_back(
            SsaFunctionEffects{static_cast<std::uint32_t>(index),
                               SsaEffect::ReadMemory | SsaEffect::WriteMemory | SsaEffect::MayTrap |
                                   SsaEffect::UnknownExternal});
    }
    for (SsaFunction& function : result.functions) {
        for (SsaBlock& block : function.blocks) {
            for (SsaInst& inst : block.instructions) {
                inst.effects = effectsFor(result, inst);
            }
        }
    }
    return result;
}

void verify(const SsaProgram& program) {
    std::unordered_map<std::string, const SsaFunction*> functions;
    for (const SsaFunction& function : program.functions) {
        functions.emplace(function.name, &function);
    }
    // Effect declarations are metadata (V1): an out-of-range index or a second entry for the
    // same function makes the table ambiguous even when no call reads it. A function that is
    // never called may have no entry; a call without one is rejected in effectsFor.
    std::vector<bool> declared(program.functions.size(), false);
    for (const SsaFunctionEffects& entry : program.call_effects) {
        if (entry.function >= program.functions.size()) {
            throw std::runtime_error("SSA effect declaration function out of range");
        }
        if (declared[entry.function]) {
            throw std::runtime_error("SSA duplicate effect declaration");
        }
        declared[entry.function] = true;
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

        // M10b: the slot/aggregate substrate (V1, V2, V5-V11).
        if (function.value_class.size() != function.values.size()) {
            throw std::runtime_error("SSA value class table size mismatch");
        }
        for (const SsaValueClass value_class : function.value_class) {
            if (value_class != SsaValueClass::Scalar && value_class != SsaValueClass::Address) {
                throw std::runtime_error("SSA value class out of range");
            }
        }
        std::vector<bool> seen_aggregate(function.aggregates.size(), false);
        for (std::size_t index = 0; index < function.aggregates.size(); ++index) {
            const SsaAggregate& aggregate = function.aggregates[index];
            if (aggregate.id >= function.aggregates.size()) {
                throw std::runtime_error("SSA aggregate id out of range");
            }
            if (seen_aggregate[aggregate.id]) {
                throw std::runtime_error("SSA duplicate aggregate id");
            }
            if (aggregate.id != index) {
                throw std::runtime_error("SSA aggregate id must match its position");
            }
            seen_aggregate[aggregate.id] = true;
            if (aggregate.fields.empty()) {
                throw std::runtime_error("SSA aggregate has no fields");
            }
            std::uint64_t offset = 0;
            std::uint64_t alignment = 1;
            for (const SsaField& field : aggregate.fields) {
                const std::uint64_t width = byteWidth(field.type);
                if (width == 0) {
                    throw std::runtime_error("SSA aggregate field type has no width");
                }
                offset = alignUp(offset, width);
                if (field.offset != offset) {
                    throw std::runtime_error("SSA aggregate layout is not canonical");
                }
                if (field.byte_size != width) {
                    throw std::runtime_error("SSA aggregate field size mismatch");
                }
                offset += width;
                alignment = std::max(alignment, width);
            }
            if (aggregate.alignment != alignment) {
                throw std::runtime_error("SSA aggregate alignment mismatch");
            }
            if (aggregate.byte_size != alignUp(offset, alignment)) {
                throw std::runtime_error("SSA aggregate size mismatch");
            }
        }
        std::vector<bool> seen_slot(function.slots.size(), false);
        for (std::size_t index = 0; index < function.slots.size(); ++index) {
            const SsaSlot& slot = function.slots[index];
            if (slot.id >= function.slots.size()) {
                throw std::runtime_error("SSA slot id out of range");
            }
            if (seen_slot[slot.id]) {
                throw std::runtime_error("SSA duplicate slot id");
            }
            if (slot.id != index) {
                throw std::runtime_error("SSA slot id must match its position");
            }
            seen_slot[slot.id] = true;
            if (slot.aggregate == kNoValue) {
                const std::uint64_t width = byteWidth(slot.element);
                if (width == 0) {
                    throw std::runtime_error("SSA scalar slot element has no width");
                }
                if (slot.byte_size != width || slot.alignment != width) {
                    throw std::runtime_error("SSA scalar slot size mismatch");
                }
            } else {
                if (slot.aggregate >= function.aggregates.size()) {
                    throw std::runtime_error("SSA slot aggregate out of range");
                }
                const SsaAggregate& aggregate = function.aggregates[slot.aggregate];
                if (slot.byte_size != aggregate.byte_size ||
                    slot.alignment != aggregate.alignment) {
                    throw std::runtime_error("SSA slot aggregate layout mismatch");
                }
            }
        }
        std::vector<std::uint32_t> alloca_slot(function.values.size(), kNoValue);
        std::vector<bool> slot_allocated(function.slots.size(), false);
        for (const SsaBlock& block : function.blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.effects != effectsFor(program, inst)) {
                    std::string where =
                        "SSA instruction effect declaration mismatch in " + function.name;
                    if (inst.kind == SsaInst::Kind::Call) {
                        where += " calling " + inst.callee;
                    }
                    throw std::runtime_error(where + ", " + kindName(inst.kind) + ": declared " +
                                             effectName(inst.effects) + " expected " +
                                             effectName(effectsFor(program, inst)));
                }
                if (inst.kind != SsaInst::Kind::Alloca) {
                    continue;
                }
                if (block.id != function.entry) {
                    throw std::runtime_error("SSA alloca outside the entry block");
                }
                if (inst.dest == kNoValue) {
                    throw std::runtime_error("SSA alloca requires a result");
                }
                if (inst.slot >= function.slots.size()) {
                    throw std::runtime_error("SSA alloca slot out of range");
                }
                if (slot_allocated[inst.slot]) {
                    throw std::runtime_error("SSA duplicate alloca for slot");
                }
                if (inst.dest >= function.values.size()) {
                    throw std::runtime_error("SSA alloca destination out of range");
                }
                if (function.value_class[inst.dest] != SsaValueClass::Address) {
                    throw std::runtime_error("SSA alloca result must be an address");
                }
                slot_allocated[inst.slot] = true;
                alloca_slot[inst.dest] = inst.slot;
            }
        }
        for (std::size_t slot = 0; slot < function.slots.size(); ++slot) {
            if (!slot_allocated[slot]) {
                throw std::runtime_error("SSA slot has no alloca");
            }
        }
        for (std::size_t value = 0; value < function.values.size(); ++value) {
            const bool is_address = function.value_class[value] == SsaValueClass::Address;
            if (is_address != (alloca_slot[value] != kNoValue)) {
                throw std::runtime_error("SSA address values must be alloca results");
            }
        }
        for (const SsaBlock& block : function.blocks) {
            for (const SsaInst& inst : block.instructions) {
                if (inst.kind != SsaInst::Kind::Load && inst.kind != SsaInst::Kind::Store) {
                    continue;
                }
                if (inst.address == kNoValue || inst.address >= function.values.size()) {
                    throw std::runtime_error("SSA memory access address out of range");
                }
                if (alloca_slot[inst.address] == kNoValue) {
                    throw std::runtime_error("SSA memory access address is not an alloca");
                }
                if (inst.slot != alloca_slot[inst.address]) {
                    throw std::runtime_error("SSA memory access slot mismatch");
                }
                if (inst.width == 0 || (inst.width & (inst.width - 1)) != 0) {
                    throw std::runtime_error("SSA memory access width is not a power of two");
                }
                const SsaSlot& slot = function.slots[inst.slot];
                if (inst.offset > slot.byte_size || inst.width > slot.byte_size - inst.offset) {
                    throw std::runtime_error("SSA memory access out of bounds");
                }
                sema::TypeKind accessed = sema::TypeKind::Error;
                if (slot.aggregate == kNoValue) {
                    if (inst.offset != 0 || inst.width != slot.byte_size ||
                        inst.width != slot.alignment || inst.width != byteWidth(slot.element)) {
                        throw std::runtime_error("SSA scalar access must cover the whole slot");
                    }
                    accessed = slot.element;
                } else {
                    const SsaAggregate& aggregate = function.aggregates[slot.aggregate];
                    bool found = false;
                    for (const SsaField& field : aggregate.fields) {
                        if (field.offset == inst.offset && field.byte_size == inst.width) {
                            accessed = field.type;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        throw std::runtime_error("SSA aggregate access is not an exact field");
                    }
                }
                if (inst.kind == SsaInst::Kind::Load) {
                    if (inst.dest == kNoValue) {
                        throw std::runtime_error("SSA load requires a result");
                    }
                    if (inst.type != accessed) {
                        throw std::runtime_error("SSA load result type mismatch");
                    }
                } else {
                    if (inst.dest != kNoValue) {
                        throw std::runtime_error("SSA store has no result");
                    }
                    if (inst.lhs == kNoValue || inst.lhs >= function.values.size()) {
                        throw std::runtime_error("SSA store value out of range");
                    }
                    if (function.value_class[inst.lhs] != SsaValueClass::Scalar) {
                        throw std::runtime_error("SSA store value is an address");
                    }
                    if (type_of(inst.lhs) != accessed) {
                        throw std::runtime_error("SSA store value type mismatch");
                    }
                }
            }
        }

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
                if (!isScalarType(phi.type)) {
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
                     inst.kind == SsaInst::Kind::ConstFloat ||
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
                    if (!isInteger(inst.type)) {
                        throw std::runtime_error("SSA integer constant type mismatch");
                    }
                    break;
                case SsaInst::Kind::ConstFloat:
                    if (inst.type != sema::TypeKind::F32 && inst.type != sema::TypeKind::F64) {
                        throw std::runtime_error("SSA float constant type mismatch");
                    }
                    break;
                case SsaInst::Kind::ConstBool:
                    if (inst.type != sema::TypeKind::Bool) {
                        throw std::runtime_error("SSA bool constant type mismatch");
                    }
                    break;
                case SsaInst::Kind::Cast:
                    if (!isScalar(inst.cast_source) || !isScalar(inst.cast_target) ||
                        type_of(inst.lhs) != inst.cast_source || inst.type != inst.cast_target) {
                        throw std::runtime_error("SSA cast type mismatch");
                    }
                    break;
                case SsaInst::Kind::Unary:
                    if (!isScalar(inst.type) || type_of(inst.lhs) != inst.type ||
                        inst.type == sema::TypeKind::Bool) {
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
                    if (!comparison && !isScalar(inst.type)) {
                        throw std::runtime_error("SSA arithmetic result type mismatch");
                    }
                    break;
                }
                case SsaInst::Kind::Alloca:
                case SsaInst::Kind::Load:
                case SsaInst::Kind::Store:
                    break;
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
                if (phi.dest < function.values.size() &&
                    function.value_class[phi.dest] != SsaValueClass::Scalar) {
                    throw std::runtime_error("SSA phi result is an address");
                }
                for (const auto& [predecessor, value] : phi.incoming) {
                    if (predecessor >= function.blocks.size()) {
                        throw std::runtime_error("SSA phi predecessor out of range");
                    }
                    if (value < function.values.size() &&
                        function.value_class[value] != SsaValueClass::Scalar) {
                        throw std::runtime_error("SSA phi operand is an address");
                    }
                    require_defined(value, predecessor, std::numeric_limits<std::size_t>::max(),
                                    reachable_block);
                }
            }
            for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
                 ++instruction_index) {
                const SsaInst& inst = block.instructions[instruction_index];
                const std::size_t order = instruction_index + 1;
                if (inst.address != kNoValue) {
                    require_defined(inst.address, block.id, order, reachable_block);
                    if (function.value_class[inst.address] != SsaValueClass::Address) {
                        throw std::runtime_error("SSA memory access address is not an address");
                    }
                }
                if (inst.lhs != kNoValue) {
                    require_defined(inst.lhs, block.id, order, reachable_block);
                    if (inst.kind != SsaInst::Kind::Store &&
                        function.value_class[inst.lhs] == SsaValueClass::Address) {
                        throw std::runtime_error("SSA address value used as a scalar operand");
                    }
                }
                if (inst.rhs != kNoValue) {
                    require_defined(inst.rhs, block.id, order, reachable_block);
                    if (function.value_class[inst.rhs] == SsaValueClass::Address) {
                        throw std::runtime_error("SSA address value used as a scalar operand");
                    }
                }
                for (const std::uint32_t argument : inst.arguments) {
                    require_defined(argument, block.id, order, reachable_block);
                    if (function.value_class[argument] == SsaValueClass::Address) {
                        throw std::runtime_error("SSA address value passed to a call");
                    }
                }
            }
            const SsaTerminator& terminator = block.terminator;
            if (terminator.kind == SsaTerminator::Kind::None) {
                throw std::runtime_error("SSA block has no terminator");
            }
            if (terminator.has_value) {
                require_defined(terminator.value, block.id, std::numeric_limits<std::size_t>::max(),
                                reachable_block);
                if (function.value_class[terminator.value] == SsaValueClass::Address) {
                    throw std::runtime_error("SSA address value returned");
                }
                if (type_of(terminator.value) != function.result) {
                    throw std::runtime_error("SSA return type mismatch");
                }
            } else if (terminator.kind == SsaTerminator::Kind::Return &&
                       function.result != sema::TypeKind::Unit) {
                throw std::runtime_error("SSA missing return value");
            }
            if (terminator.kind == SsaTerminator::Kind::Branch) {
                if (terminator.condition < function.values.size() &&
                    function.value_class[terminator.condition] == SsaValueClass::Address) {
                    throw std::runtime_error("SSA address value used as a branch condition");
                }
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
