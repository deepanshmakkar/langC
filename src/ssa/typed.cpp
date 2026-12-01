#include "langc/ssa/provenance.h"
#include "langc/ssa/typed_ir.h"
#include <cstdio>
#include <functional>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <bit>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace langc::typed_ssa {
namespace {

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

bool isInteger(const Type& type) {
    switch (type.kind) {
    case Type::Kind::I8:
    case Type::Kind::I16:
    case Type::Kind::I32:
    case Type::Kind::I64:
    case Type::Kind::Isize:
    case Type::Kind::U8:
    case Type::Kind::U16:
    case Type::Kind::U32:
    case Type::Kind::U64:
    case Type::Kind::Usize:
        return true;
    default:
        return false;
    }
}

bool isFloating(const Type& type) {
    return type.kind == Type::Kind::F32 || type.kind == Type::Kind::F64;
}

bool isScalar(const Type& type) {
    return isInteger(type) || type.kind == Type::Kind::Bool || type.kind == Type::Kind::Char ||
           isFloating(type) || type.kind == Type::Kind::Pointer ||
           type.kind == Type::Kind::Function;
}

bool isIntegerPredicate(Predicate predicate) {
    return predicate == Predicate::Eq || predicate == Predicate::Ne ||
           predicate == Predicate::Slt || predicate == Predicate::Sle ||
           predicate == Predicate::Sgt || predicate == Predicate::Sge ||
           predicate == Predicate::Ult || predicate == Predicate::Ule ||
           predicate == Predicate::Ugt || predicate == Predicate::Uge;
}

bool isFloatPredicate(Predicate predicate) {
    return predicate == Predicate::Oeq || predicate == Predicate::Une ||
           predicate == Predicate::Olt || predicate == Predicate::Ole ||
           predicate == Predicate::Ogt || predicate == Predicate::Oge ||
           predicate == Predicate::Ord || predicate == Predicate::Uno;
}

std::vector<std::uint32_t> successorsOf(const Block& block) {
    std::vector<std::uint32_t> result;
    switch (block.terminator.kind) {
    case TerminatorKind::Br:
        result.push_back(block.terminator.target);
        break;
    case TerminatorKind::CondBr:
        result.push_back(block.terminator.true_target);
        result.push_back(block.terminator.false_target);
        break;
    case TerminatorKind::Switch:
        for (const auto& item : block.terminator.cases) {
            result.push_back(item.second);
        }
        result.push_back(block.terminator.default_target);
        break;
    default:
        break;
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

const FatCarrier* findCarrier(const Function& function, std::uint32_t id) {
    if (id >= function.fat_carriers.size() || function.fat_carriers[id].id != id) {
        return nullptr;
    }
    return &function.fat_carriers[id];
}

const BoundsProof* findProof(const Function& function, std::uint32_t id) {
    if (id >= function.proofs.size() || function.proofs[id].id != id) {
        return nullptr;
    }
    return &function.proofs[id];
}

bool containsFatRef(const Type& type) {
    if (type.kind == Type::Kind::FatRef) {
        return true;
    }
    if (type.kind != Type::Kind::Aggregate) {
        return false;
    }
    for (const Type& field : type.fields) {
        if (containsFatRef(field)) {
            return true;
        }
    }
    return false;
}

Effect expectedEffects(const Instruction& inst) {
    switch (inst.opcode) {
    case Opcode::ExtractValue:
        return inst.type != nullptr && (inst.type->kind == Type::Kind::Pointer ||
                                        inst.type->kind == Type::Kind::Unit)
                   ? Effect::None
                   : Effect::ReadMemory;
    case Opcode::Load:
    case Opcode::FatrefLoad:
    case Opcode::EnumTag:
        return Effect::ReadMemory;
    case Opcode::Store:
    case Opcode::FatrefStore:
    case Opcode::AggregateMake:
    case Opcode::EnumMake:
    case Opcode::InsertValue:
    case Opcode::Memset:
        return Effect::WriteMemory;
    case Opcode::AggregateCopy:
    case Opcode::AggregateMove:
    case Opcode::Memcpy:
    case Opcode::Memmove:
        return Effect::ReadMemory | Effect::WriteMemory;
    case Opcode::SdivChecked:
    case Opcode::SremChecked:
    case Opcode::UdivChecked:
    case Opcode::UremChecked:
    case Opcode::FptosiChecked:
    case Opcode::FptouiChecked:
    case Opcode::IntToCharChecked:
    case Opcode::IaddChecked:
    case Opcode::IsubChecked:
    case Opcode::ImulChecked:
    case Opcode::InegChecked:
    case Opcode::UaddChecked:
    case Opcode::UsubChecked:
    case Opcode::UmulChecked:
    case Opcode::ShlCheckedCount:
    case Opcode::AshrCheckedCount:
    case Opcode::LshrCheckedCount:
        return Effect::MayTrap;
    case Opcode::PtrReinterpretUnsafe:
    case Opcode::PtrToIntUnsafe:
    case Opcode::IntToPtrUnsafe:
    case Opcode::PtrOffsetUnsafe:
        return Effect::None;
    case Opcode::CallDirect:
    case Opcode::CallIndirect:
        return Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap | Effect::UnknownExternal;
    default:
        return Effect::None;
    }
}

GuardKind guardFor(Opcode opcode) {
    switch (opcode) {
    case Opcode::IaddChecked:
    case Opcode::IsubChecked:
    case Opcode::ImulChecked:
    case Opcode::InegChecked:
    case Opcode::UaddChecked:
    case Opcode::UsubChecked:
    case Opcode::UmulChecked:
        return GuardKind::Overflow;
    case Opcode::SdivChecked:
    case Opcode::SremChecked:
    case Opcode::UdivChecked:
    case Opcode::UremChecked:
        return GuardKind::DivisionByZero;
    case Opcode::ShlCheckedCount:
    case Opcode::AshrCheckedCount:
    case Opcode::LshrCheckedCount:
        return GuardKind::InvalidShift;
    case Opcode::FptosiChecked:
    case Opcode::FptouiChecked:
        return GuardKind::InvalidCast;
    case Opcode::IntToCharChecked:
        return GuardKind::InvalidChar;
    case Opcode::BoundsCheck:
        return GuardKind::Bounds;
    default:
        return GuardKind::None;
    }
}

bool hasOneResult(const Instruction& inst) {
    return inst.results.size() == 1;
}
bool hasTwoResults(const Instruction& inst) {
    return inst.results.size() == 2;
}

void require(bool condition, const std::string& message) {
    if (!condition) {
        fail(message);
    }
}

} // namespace

TypePtr scalar(Type::Kind kind) {
    auto type = std::make_shared<Type>();
    type->kind = kind;
    return type;
}

TypePtr pointer(const TypePtr& pointee, bool mutable_qualifier) {
    auto type = std::make_shared<Type>();
    type->kind = Type::Kind::Pointer;
    type->pointee = pointee;
    type->mutable_qualifier = mutable_qualifier;
    return type;
}

TypePtr fat_reference(const TypePtr& element, bool mutable_qualifier) {
    auto type = std::make_shared<Type>();
    type->kind = Type::Kind::FatRef;
    type->pointee = element;
    type->mutable_qualifier = mutable_qualifier;
    return type;
}

TypePtr aggregate(std::string name, std::vector<Type> fields) {
    auto type = std::make_shared<Type>();
    type->kind = Type::Kind::Aggregate;
    type->name = std::move(name);
    type->fields = std::move(fields);
    return type;
}

TypePtr function_type(std::vector<Type> parameters, Type result) {
    auto type = std::make_shared<Type>();
    type->kind = Type::Kind::Function;
    type->parameters = std::move(parameters);
    type->result = std::make_shared<Type>(std::move(result));
    return type;
}

bool sameType(const Type& left, const Type& right) {
    if (left.kind != right.kind) {
        return false;
    }
    if (left.kind == Type::Kind::Pointer || left.kind == Type::Kind::FatRef) {
        return left.mutable_qualifier == right.mutable_qualifier && left.pointee && right.pointee &&
               sameType(*left.pointee, *right.pointee);
    }
    if (left.kind == Type::Kind::Aggregate) {
        if (left.name != right.name || left.is_enum != right.is_enum ||
            left.fields.size() != right.fields.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.fields.size(); ++index) {
            if (!sameType(left.fields[index], right.fields[index])) {
                return false;
            }
        }
        return true;
    }
    if (left.kind == Type::Kind::Function) {
        if (left.parameters.size() != right.parameters.size() || !left.result || !right.result ||
            !sameType(*left.result, *right.result)) {
            return false;
        }
        for (std::size_t index = 0; index < left.parameters.size(); ++index) {
            if (!sameType(left.parameters[index], right.parameters[index])) {
                return false;
            }
        }
        return true;
    }
    return true;
}

std::string typeName(const Type& type) {
    switch (type.kind) {
    case Type::Kind::I8:
        return "i8";
    case Type::Kind::I16:
        return "i16";
    case Type::Kind::I32:
        return "i32";
    case Type::Kind::I64:
        return "i64";
    case Type::Kind::Isize:
        return "isize";
    case Type::Kind::U8:
        return "u8";
    case Type::Kind::U16:
        return "u16";
    case Type::Kind::U32:
        return "u32";
    case Type::Kind::U64:
        return "u64";
    case Type::Kind::Usize:
        return "usize";
    case Type::Kind::Bool:
        return "bool";
    case Type::Kind::Char:
        return "char";
    case Type::Kind::F32:
        return "f32";
    case Type::Kind::F64:
        return "f64";
    case Type::Kind::Unit:
        return "unit";
    case Type::Kind::Never:
        return "never";
    case Type::Kind::Pointer:
        return std::string(type.mutable_qualifier ? "*mut " : "*const ") +
               (type.pointee ? typeName(*type.pointee) : "<invalid>");
    case Type::Kind::FatRef:
        return std::string(type.mutable_qualifier ? "&mut [" : "&[") +
               (type.pointee ? typeName(*type.pointee) : "<invalid>") + "]";
    case Type::Kind::Aggregate:
        return type.name.empty() ? "<aggregate>" : type.name;
    case Type::Kind::Function:
        return "fn";
    }
    return "<invalid>";
}

CfgAnalysis analyzeCfg(const Function& function) {
    CfgAnalysis out;
    const std::size_t count = function.blocks.size();
    out.predecessors.assign(count, {});
    out.successors.assign(count, {});
    out.reachable.assign(count, false);
    for (const Block& block : function.blocks) {
        require(block.id < count, "SSA block id out of range");
        out.successors[block.id] = successorsOf(block);
    }
    for (const Block& block : function.blocks) {
        for (const std::uint32_t next : out.successors[block.id]) {
            require(next < count, "SSA branch target out of range");
            out.predecessors[next].push_back(block.id);
        }
    }
    if (function.entry < count) {
        out.reachable[function.entry] = true;
        std::vector<std::uint32_t> pending{function.entry};
        while (!pending.empty()) {
            const std::uint32_t current = pending.back();
            pending.pop_back();
            for (const std::uint32_t next : out.successors[current]) {
                if (!out.reachable[next]) {
                    out.reachable[next] = true;
                    pending.push_back(next);
                }
            }
        }
    }
    out.component.assign(count, 0);
    std::uint32_t next_component = 0;
    for (std::uint32_t start = 0; start < count; ++start) {
        if (out.component[start] != 0) {
            continue;
        }
        ++next_component;
        out.component[start] = next_component;
        std::vector<std::uint32_t> pending{start};
        while (!pending.empty()) {
            const std::uint32_t current = pending.back();
            pending.pop_back();
            for (const std::uint32_t next : out.successors[current]) {
                if (out.component[next] == 0) {
                    out.component[next] = next_component;
                    pending.push_back(next);
                }
            }
        }
    }
    out.dominators.assign(count, {});
    if (function.entry < count) {
        for (std::uint32_t block = 0; block < count; ++block) {
            if (out.reachable[block]) {
                out.dominators[block].resize(count);
                for (std::uint32_t candidate = 0; candidate < count; ++candidate) {
                    out.dominators[block][candidate] = out.reachable[candidate] ? 1 : 0;
                }
            }
        }
        out.dominators[function.entry].assign(count, 0);
        out.dominators[function.entry][function.entry] = 1;
        bool changed = true;
        while (changed) {
            changed = false;
            for (const Block& block : function.blocks) {
                if (block.id == function.entry || !out.reachable[block.id]) {
                    continue;
                }
                std::vector<std::uint8_t> next(count, 1);
                bool first = true;
                for (const std::uint32_t predecessor : out.predecessors[block.id]) {
                    if (!out.reachable[predecessor]) {
                        continue;
                    }
                    if (first) {
                        next = out.dominators[predecessor];
                        first = false;
                    } else {
                        for (std::size_t index = 0; index < count; ++index) {
                            next[index] = static_cast<std::uint8_t>(
                                next[index] && out.dominators[predecessor][index]);
                        }
                    }
                }
                if (first) {
                    continue;
                }
                next[block.id] = 1;
                if (next != out.dominators[block.id]) {
                    out.dominators[block.id] = std::move(next);
                    changed = true;
                }
            }
        }
    }
    std::vector<std::uint32_t> immediate_dominator(count, kNoValue);
    for (const Block& block : function.blocks) {
        if (!out.reachable[block.id] || block.id == function.entry) {
            continue;
        }
        std::uint32_t best = kNoValue;
        std::size_t best_depth = 0;
        for (std::uint32_t candidate = 0; candidate < count; ++candidate) {
            if (candidate == block.id || !out.dominators[block.id][candidate]) {
                continue;
            }
            const std::size_t depth = static_cast<std::size_t>(
                std::count(out.dominators[candidate].begin(), out.dominators[candidate].end(), 1));
            if (best == kNoValue || depth > best_depth) {
                best = candidate;
                best_depth = depth;
            }
        }
        immediate_dominator[block.id] = best;
    }
    out.dominance_frontier.assign(count, {});
    for (const Block& block : function.blocks) {
        if (!out.reachable[block.id] || out.predecessors[block.id].size() < 2) {
            continue;
        }
        for (const std::uint32_t predecessor : out.predecessors[block.id]) {
            std::uint32_t runner = predecessor;
            while (runner != immediate_dominator[block.id] && runner < count &&
                   runner != kNoValue) {
                if (std::find(out.dominance_frontier[runner].begin(),
                              out.dominance_frontier[runner].end(),
                              block.id) == out.dominance_frontier[runner].end()) {
                    out.dominance_frontier[runner].push_back(block.id);
                }
                runner = immediate_dominator[runner];
            }
        }
    }
    for (auto& frontier : out.dominance_frontier) {
        std::sort(frontier.begin(), frontier.end());
        frontier.erase(std::unique(frontier.begin(), frontier.end()), frontier.end());
    }
    out.live_in.assign(count, {});
    out.live_out.assign(count, {});
    std::vector<std::vector<std::uint32_t>> uses(count);
    std::vector<std::vector<std::uint32_t>> defs(count);
    std::vector<std::vector<std::uint32_t>> phi_uses(count);
    for (const Block& block : function.blocks) {
        std::set<std::uint32_t> block_defs;
        for (const Phi& phi : block.phis) {
            block_defs.insert(phi.dest);
        }
        for (const Instruction& inst : block.instructions) {
            for (const std::uint32_t operand : inst.operands) {
                if (!block_defs.contains(operand) &&
                    std::find(uses[block.id].begin(), uses[block.id].end(), operand) ==
                        uses[block.id].end()) {
                    uses[block.id].push_back(operand);
                }
            }
            for (const std::uint32_t result : inst.results) {
                block_defs.insert(result);
            }
        }
        for (const Phi& phi : block.phis) {
            for (const auto& [predecessor, value] : phi.incoming) {
                if (predecessor < count &&
                    std::find(phi_uses[predecessor].begin(), phi_uses[predecessor].end(), value) ==
                        phi_uses[predecessor].end()) {
                    phi_uses[predecessor].push_back(value);
                }
            }
        }
        defs[block.id].assign(block_defs.begin(), block_defs.end());
        const auto add_terminator_use = [&](const std::uint32_t value) {
            if (value != kNoValue && !block_defs.contains(value) &&
                std::find(uses[block.id].begin(), uses[block.id].end(), value) ==
                    uses[block.id].end()) {
                uses[block.id].push_back(value);
            }
        };
        add_terminator_use(block.terminator.value);
        add_terminator_use(block.terminator.condition);
        for (const std::uint32_t argument : block.terminator.arguments) {
            add_terminator_use(argument);
        }
    }
    bool live_changed = true;
    while (live_changed) {
        live_changed = false;
        for (const Block& block : function.blocks) {
            std::set<std::uint32_t> next_out(phi_uses[block.id].begin(), phi_uses[block.id].end());
            for (const std::uint32_t next : out.successors[block.id]) {
                next_out.insert(out.live_in[next].begin(), out.live_in[next].end());
            }
            std::set<std::uint32_t> next_in(uses[block.id].begin(), uses[block.id].end());
            for (const std::uint32_t value : next_out) {
                if (std::find(defs[block.id].begin(), defs[block.id].end(), value) ==
                    defs[block.id].end()) {
                    next_in.insert(value);
                }
            }
            std::vector<std::uint32_t> out_vector(next_out.begin(), next_out.end());
            std::vector<std::uint32_t> in_vector(next_in.begin(), next_in.end());
            if (out_vector != out.live_out[block.id] || in_vector != out.live_in[block.id]) {
                out.live_out[block.id] = std::move(out_vector);
                out.live_in[block.id] = std::move(in_vector);
                live_changed = true;
            }
        }
    }
    return out;
}

std::vector<std::uint32_t> dominatorsOf(const Function& function, std::uint32_t block) {
    const CfgAnalysis cfg = analyzeCfg(function);
    std::vector<std::uint32_t> result;
    if (block >= cfg.dominators.size() || !cfg.reachable[block]) {
        return result;
    }
    for (std::uint32_t candidate = 0; candidate < cfg.dominators[block].size(); ++candidate) {
        if (cfg.dominators[block][candidate]) {
            result.push_back(candidate);
        }
    }
    return result;
}

std::uint32_t integerWidth(const Type& type) {
    switch (type.kind) {
    case Type::Kind::I8:
    case Type::Kind::U8:
    case Type::Kind::Bool:
    case Type::Kind::Char:
        return 8;
    case Type::Kind::I16:
    case Type::Kind::U16:
        return 16;
    case Type::Kind::I32:
    case Type::Kind::U32:
        return 32;
    case Type::Kind::I64:
    case Type::Kind::Isize:
    case Type::Kind::U64:
    case Type::Kind::Usize:
        return 64;
    default:
        return 0;
    }
}

void verify(const Function& function) {
    require(!function.blocks.empty(), "SSA function has no blocks");
    require(function.signature && function.signature->kind == Type::Kind::Function,
            "SSA function signature is not a function type");
    require(function.entry < function.blocks.size(), "SSA entry block out of range");
    require(function.signature->parameters.size() == function.parameters.size(),
            "SSA parameter count mismatch");
    require(function.signature->result && function.result &&
                sameType(*function.signature->result, *function.result),
            "SSA result signature mismatch");
    const std::size_t block_count = function.blocks.size();
    for (std::size_t index = 0; index < block_count; ++index) {
        require(function.blocks[index].id == index, "SSA block ids must be canonical");
        require(function.blocks[index].terminator.kind != TerminatorKind::None,
                "SSA block has no terminator");
    }
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            // Origin and provenance analysis reads instruction types before the shape rules.
            require(inst.type != nullptr, "SSA instruction type is missing");
        }
    }
    const CfgAnalysis cfg = analyzeCfg(function);

    std::vector<std::int32_t> definition_block(function.values.size(), -1);
    std::vector<std::size_t> definition_order(function.values.size(), 0);
    std::vector<bool> has_definition(function.values.size(), false);
    std::vector<Opcode> defined_opcode(function.values.size(), Opcode::DbgDeclare);
    const auto type_of = [&](std::uint32_t value) -> const Type& {
        require(value < function.values.size(), "SSA value id out of range");
        require(function.values[value] != nullptr, "SSA value has no type");
        return *function.values[value];
    };
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    const auto define = [&](std::uint32_t value, std::uint32_t block, std::size_t order) {
        require(value < function.values.size(), "SSA destination out of range");
        require(!has_definition[value], "SSA value defined twice");
        has_definition[value] = true;
        definition_block[value] = static_cast<std::int32_t>(block);
        definition_order[value] = order;
    };

    for (const Parameter& parameter : function.parameters) {
        require(parameter.value < function.values.size(), "SSA parameter value out of range");
        require(parameter.source_index < function.signature->parameters.size(),
                "SSA parameter source index out of range");
        require(sameType(type_of(parameter.value),
                         function.signature->parameters[parameter.source_index]),
                "SSA parameter type mismatch");
        define(parameter.value, function.entry, 0);
    }
    for (const Block& block : function.blocks) {
        for (std::size_t index = 0; index < block.phis.size(); ++index) {
            const Phi& phi = block.phis[index];
            require(phi.type && isScalar(*phi.type), "SSA phi has invalid type");
            require(phi.dest < function.values.size(), "SSA phi destination out of range");
            require(sameType(type_of(phi.dest), *phi.type), "SSA phi type mismatch");
            define(phi.dest, block.id, index);
        }
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const Instruction& inst = block.instructions[index];
            for (const std::uint32_t result : inst.results) {
                if (result != kNoValue) {
                    require(result < function.values.size(), "SSA result out of range");
                    define(result, block.id, block.phis.size() + index + 1);
                }
            }
        }
    }

    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            for (const std::uint32_t result : inst.results) {
                if (result != kNoValue) {
                    defined_opcode[result] = inst.opcode;
                }
            }
        }
    }

    const auto dominates = [&](std::uint32_t definition, std::uint32_t use_block) {
        if (definition >= cfg.dominators.size() || use_block >= cfg.dominators.size()) {
            return false;
        }
        if (!cfg.reachable[use_block]) {
            std::map<std::pair<std::uint32_t, std::uint32_t>, int> memo;
            std::function<bool(std::uint32_t, std::uint32_t)> unreachable_dominates =
                [&](std::uint32_t def, std::uint32_t use) -> bool {
                if (def == use) {
                    return true;
                }
                const auto key = std::make_pair(def, use);
                const auto found = memo.find(key);
                if (found != memo.end()) {
                    return found->second == 1;
                }
                memo[key] = 1;
                if (!cfg.predecessors[use].empty()) {
                    for (const std::uint32_t predecessor : cfg.predecessors[use]) {
                        if (!unreachable_dominates(def, predecessor)) {
                            memo[key] = 0;
                            return false;
                        }
                    }
                    memo[key] = 1;
                    return true;
                }
                memo[key] = 0;
                return false;
            };
            return unreachable_dominates(definition, use_block);
        }
        return cfg.dominators[use_block][definition] != 0;
    };
    const auto require_operand = [&](std::uint32_t value, std::uint32_t block, std::size_t order,
                                     bool check_dominance) {
        require(value < function.values.size(), "SSA operand out of range");
        require(has_definition[value], "SSA use of undefined value");
        const std::int32_t def_block = definition_block[value];
        require(def_block >= 0, "SSA operand has no defining block");
        if (check_dominance && !dominates(static_cast<std::uint32_t>(def_block), block)) {
            fail("SSA value used outside its dominator (" + std::to_string(value) + " def " +
                 std::to_string(def_block) + " use " + std::to_string(block) + ")");
        }
        if (static_cast<std::uint32_t>(def_block) == block && definition_order[value] >= order) {
            fail("SSA use before definition in block");
        }
    };
    const auto require_value_type = [&](std::uint32_t value, const Type& expected,
                                        const std::string& message) {
        require(value < function.values.size(), "SSA operand out of range");
        require(sameType(type_of(value), expected), message);
    };

    std::unordered_map<std::uint32_t, std::uint32_t> value_guard;
    std::unordered_map<std::uint32_t, std::uint32_t> valid_block;
    for (std::size_t index = 0; index < function.guards.size(); ++index) {
        const Guard& guard = function.guards[index];
        require(guard.id == index, "SSA guard ids must be canonical");
        require(guard.kind != GuardKind::None, "SSA guard has no kind");
        require(guard.valid_value < function.values.size(), "SSA guard validity out of range");
        require(type_of(guard.valid_value).kind == Type::Kind::Bool,
                "SSA guard validity is not bool");
        require(guard.consuming_block < block_count && guard.success_block < block_count,
                "SSA guard block out of range");
        const Terminator& terminator = function.blocks[guard.consuming_block].terminator;
        require(terminator.kind == TerminatorKind::CondBr &&
                    terminator.condition == guard.valid_value &&
                    terminator.true_target == guard.success_block,
                "SSA guard is not consumed by its success branch");
        const std::uint32_t failure_block = terminator.false_target;
        require(failure_block < block_count, "SSA guard failure target out of range");
        const Terminator& failure = function.blocks[failure_block].terminator;
        require(failure.kind == TerminatorKind::Trap && failure.trap_kind == guard.kind &&
                    cfg.successors[failure_block].empty(),
                "SSA guard failure edge is not the matching trap");
        bool producer_found = false;
        require(!valid_block.contains(guard.valid_value), "SSA duplicate guard validity value");
        valid_block[guard.valid_value] = guard.consuming_block;
        for (const Instruction& inst : function.blocks[guard.consuming_block].instructions) {
            if (inst.guard != guard.id) {
                continue;
            }
            producer_found = true;
            require(!(guard.kind == GuardKind::DivisionOverflow &&
                      (inst.opcode == Opcode::UdivChecked || inst.opcode == Opcode::UremChecked)),
                    "SSA unsigned division has overflow trap");
            if (guard.kind == GuardKind::Bounds) {
                require(inst.opcode == Opcode::BoundsCheck && inst.results.size() == 1 &&
                            inst.results[0] == guard.valid_value,
                        "SSA bounds guard validity pairing mismatch");
            } else {
                require(inst.results.size() >= 2 && inst.results[1] == guard.valid_value,
                        "SSA guarded validity pairing mismatch");
                value_guard.emplace(inst.results[0], guard.id);
            }
        }
        require(producer_found, "SSA guard has no producing instruction in " + function.name);
    }

    for (const Block& block : function.blocks) {
        for (const Phi& phi : block.phis) {
            require(phi.incoming.size() == cfg.predecessors[block.id].size(),
                    "SSA phi predecessor count mismatch");
            std::set<std::uint32_t> seen;
            for (const auto& [predecessor, value] : phi.incoming) {
                require(std::find(cfg.predecessors[block.id].begin(),
                                  cfg.predecessors[block.id].end(),
                                  predecessor) != cfg.predecessors[block.id].end(),
                        "SSA phi has non-predecessor");
                require(seen.insert(predecessor).second, "SSA duplicate phi edge");
                require_value_type(value, *phi.type, "SSA phi incoming type mismatch");
                require_operand(value, predecessor, std::numeric_limits<std::size_t>::max(), true);
            }
        }
        for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
             ++instruction_index) {
            const Instruction& inst = block.instructions[instruction_index];
            const std::size_t order = block.phis.size() + instruction_index + 1;
            for (const std::uint32_t operand : inst.operands) {
                require_operand(operand, block.id, order, true);
            }
            if (inst.opcode == Opcode::CallDirect || inst.opcode == Opcode::CallIndirect) {
                const Effect required = Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap |
                                        Effect::UnknownExternal;
                require(hasEffect(inst.effects, required),
                        "SSA call lacks conservative effect summary");
                require(
                    (static_cast<std::uint8_t>(inst.effects) &
                     ~static_cast<std::uint8_t>(Effect::ReadMemory | Effect::WriteMemory |
                                                Effect::Allocate | Effect::Free | Effect::MayTrap |
                                                Effect::NoReturn | Effect::UnknownExternal)) == 0,
                    "SSA call has unknown effect bits");
            } else {
                require(inst.effects ==
                            (expectedEffects(inst) |
                             (hasEffect(expectedEffects(inst), Effect::NoReturn) ? Effect::NoReturn
                                                                                 : Effect::None)),
                        "SSA instruction effect declaration mismatch for opcode " +
                            std::to_string(static_cast<unsigned>(inst.opcode)) + " in " +
                            function.name);
            }
            require(inst.may_trap == hasEffect(inst.effects, Effect::MayTrap),
                    "SSA may-trap flag mismatch for opcode " +
                        std::to_string(static_cast<unsigned>(inst.opcode)));
            if (guardFor(inst.opcode) != GuardKind::None) {
                const Guard* guard = inst.guard == kNoValue ? nullptr
                                                            : (inst.guard < function.guards.size()
                                                                   ? &function.guards[inst.guard]
                                                                   : nullptr);
                require(guard != nullptr, "SSA checked instruction has no guard");
                const GuardKind expected = guardFor(inst.opcode);
                const bool signed_division =
                    inst.opcode == Opcode::SdivChecked || inst.opcode == Opcode::SremChecked;
                require(guard->kind == expected ||
                            (signed_division && guard->kind == GuardKind::DivisionOverflow),
                        "SSA checked instruction guard kind mismatch");
                if (guard->kind == GuardKind::Bounds) {
                    require(inst.opcode == Opcode::BoundsCheck && inst.results.size() == 1,
                            "SSA bounds guard result mismatch");
                } else {
                    require(inst.results.size() >= 2 && guard->valid_value == inst.results[1],
                            "SSA checked instruction validity result mismatch");
                }
            }
        }
        const Terminator& terminator = block.terminator;
        if (terminator.kind == TerminatorKind::Ret) {
            require(terminator.value == kNoValue || function.values.size() > terminator.value,
                    "SSA return value out of range");
            if (terminator.value != kNoValue) {
                require(function.result->kind != Type::Kind::FatRef,
                        "SSA fat reference must return through hidden sret");
                require(!valid_block.contains(terminator.value),
                        "SSA validity flag returned as a value");
                require_value_type(terminator.value, *function.result, "SSA return type mismatch");
                require_operand(terminator.value, block.id, std::numeric_limits<std::size_t>::max(),
                                true);
            } else {
                require(function.result->kind == Type::Kind::Unit ||
                            function.result->kind == Type::Kind::Aggregate ||
                            function.result->kind == Type::Kind::FatRef,
                        "SSA missing return value");
            }
        }
        if (terminator.condition != kNoValue) {
            require_value_type(terminator.condition, *scalar(Type::Kind::Bool),
                               "SSA branch condition is not bool");
            if (valid_block.contains(terminator.condition)) {
                require(block.id == valid_block.at(terminator.condition) &&
                            terminator.kind == TerminatorKind::CondBr,
                        "SSA validity flag used outside its guard branch");
            }
            require_operand(terminator.condition, block.id, std::numeric_limits<std::size_t>::max(),
                            true);
        }
        for (const std::uint32_t argument : terminator.arguments) {
            require_operand(argument, block.id, std::numeric_limits<std::size_t>::max(), true);
        }
        if (terminator.kind == TerminatorKind::Switch) {
            require_value_type(terminator.value, *scalar(Type::Kind::I32),
                               "SSA switch value must be i32");
            require_operand(terminator.value, block.id, std::numeric_limits<std::size_t>::max(),
                            true);
            std::set<std::int64_t> cases;
            for (const auto& [case_value, target] : terminator.cases) {
                require(cases.insert(case_value).second, "SSA duplicate switch case");
                require(target < block_count, "SSA switch target out of range");
            }
            require(terminator.default_target < block_count,
                    "SSA switch default target out of range");
        }
        if (terminator.kind == TerminatorKind::CallNoreturnDirect ||
            terminator.kind == TerminatorKind::CallNoreturnIndirect) {
            require(terminator.kind == TerminatorKind::CallNoreturnIndirect ||
                        !terminator.callee_name.empty(),
                    "SSA noreturn direct call has no callee");
            if (terminator.kind == TerminatorKind::CallNoreturnIndirect) {
                require(terminator.callee != kNoValue, "SSA indirect noreturn call has no callee");
                require_operand(terminator.callee, block.id,
                                std::numeric_limits<std::size_t>::max(), true);
                require(function.values[terminator.callee] != nullptr, "SSA value has no type");
                const Type& callee = *function.values[terminator.callee];
                require(callee.kind == Type::Kind::Pointer && callee.pointee &&
                            callee.pointee->kind == Type::Kind::Function &&
                            callee.pointee->result &&
                            callee.pointee->result->kind == Type::Kind::Never,
                        "SSA noreturn indirect target is not a function");
            }
            require(cfg.successors[block.id].empty(), "SSA noreturn call has successors");
        }
    }

    for (const auto& [value, guard_id] : value_guard) {
        const Guard& guard = function.guards[guard_id];
        for (const Block& block : function.blocks) {
            bool uses_value = false;
            for (const Instruction& inst : block.instructions) {
                for (const std::uint32_t operand : inst.operands) {
                    if (operand == value) {
                        uses_value = true;
                    }
                }
                for (const std::uint32_t result : inst.results) {
                    if (result == guard.valid_value && inst.results.front() != value) {
                        uses_value = true;
                    }
                }
            }
            if (block.terminator.value == value || block.terminator.condition == value) {
                uses_value = true;
            }
            if (uses_value) {
                require(dominates(guard.success_block, block.id),
                        "SSA guarded value used without dominating success edge");
            }
            for (const Instruction& inst : block.instructions) {
                if (inst.opcode == Opcode::DbgValue || inst.opcode == Opcode::DbgDeclare) {
                    continue;
                }
                for (const std::uint32_t operand : inst.operands) {
                    require(operand != guard.valid_value,
                            "SSA validity flag used as a normal instruction operand");
                }
            }
            for (const Phi& phi : block.phis) {
                for (const auto& [predecessor, incoming] : phi.incoming) {
                    static_cast<void>(predecessor);
                    require(incoming != guard.valid_value,
                            "SSA validity flag used as a phi incoming value");
                }
            }
            for (const std::uint32_t argument : block.terminator.arguments) {
                require(argument != guard.valid_value,
                        "SSA validity flag used as a terminator argument");
            }
        }
    }

    std::set<std::uint32_t> enum_proofs;
    std::set<std::uint32_t> bounds_proofs;
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.opcode == Opcode::EnumPayload && inst.proof != kNoValue) {
                enum_proofs.insert(inst.proof);
            }
            if ((inst.opcode == Opcode::ElementAddr || inst.opcode == Opcode::SliceElementAddr) &&
                inst.proof != kNoValue) {
                bounds_proofs.insert(inst.proof);
            }
        }
    }
    for (const std::uint32_t proof : enum_proofs) {
        require(!bounds_proofs.contains(proof), "SSA enum proof reused as bounds proof");
    }
    std::map<std::uint32_t, std::uint32_t> produced_carrier;
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.results.size() == 1 &&
                (inst.opcode == Opcode::FatrefMake || inst.opcode == Opcode::FatrefLoad ||
                 inst.opcode == Opcode::SliceFromArray || inst.opcode == Opcode::StringLiteral)) {
                produced_carrier[inst.results[0]] = inst.carrier;
            }
        }
    }
    // A pointer's origin can be defined after it is used in vector order, so this propagates
    // to a fixpoint. Conflicting origins are marked ambiguous and rejected at element.addr;
    // unknown or foreign origins (parameters, reinterpretation) are caller obligations and are
    // never treated as a verified extent.
    enum class OriginKind : std::uint8_t { Unknown, Carrier, Stack, Global };
    struct Origin {
        OriginKind kind = OriginKind::Unknown;
        std::uint32_t id = kNoValue;
        bool ambiguous = false;
        bool unknown = false;
        std::int64_t offset = 0;
        bool offset_known = true;
        std::int64_t object_size = 0;
        bool object_known = false;
        bool operator==(const Origin&) const = default;
    };
    std::map<std::uint32_t, std::uint64_t> constants;
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.opcode == Opcode::Iconst && inst.results.size() == 1) {
                constants[inst.results[0]] = inst.immediate;
            }
        }
    }
    std::map<std::uint32_t, Origin> pointer_origin;
    const std::size_t rounds = function.values.size() + 2;
    for (std::size_t round = 0; round < rounds; ++round) {
        std::map<std::uint32_t, Origin> next;
        const auto assign = [&next](std::uint32_t value, Origin origin) {
            const auto existing = next.find(value);
            if (existing == next.end()) {
                next[value] = origin;
            } else if (existing->second.ambiguous || origin.ambiguous ||
                       (existing->second.kind != OriginKind::Unknown &&
                        origin.kind != OriginKind::Unknown &&
                        (existing->second.kind != origin.kind || existing->second.id != origin.id ||
                         (existing->second.offset_known && origin.offset_known &&
                          existing->second.offset != origin.offset) ||
                         (existing->second.object_known && origin.object_known &&
                          existing->second.object_size != origin.object_size)))) {
                // Different objects, or two arms of a select/phi reaching different places:
                // the proof cannot describe both, so the origin is ambiguous, not order-bound.
                existing->second = Origin{};
                existing->second.ambiguous = true;
            } else if (existing->second.kind == OriginKind::Unknown ||
                       origin.kind == OriginKind::Unknown) {
                // A caller-provided pointer makes the merge unverifiable, not contradictory:
                // adopt the known arm so later merges stay order-independent, and keep the
                // unknown flag so element.addr skips the extent check.
                if (existing->second.kind == OriginKind::Unknown &&
                    origin.kind != OriginKind::Unknown) {
                    existing->second.kind = origin.kind;
                    existing->second.id = origin.id;
                    existing->second.offset = origin.offset;
                    existing->second.offset_known = origin.offset_known;
                    existing->second.object_size = origin.object_size;
                    existing->second.object_known = origin.object_known;
                }
                existing->second.unknown = true;
            } else if (existing->second.unknown || origin.unknown) {
                existing->second.unknown = true;
            } else if (!existing->second.offset_known || !origin.offset_known) {
                existing->second.offset_known = false;
            }
        };
        const auto inherit = [&](std::uint32_t value, std::uint32_t from) {
            if (value == kNoValue) {
                return;
            }
            const auto origin = pointer_origin.find(from);
            if (origin != pointer_origin.end()) {
                assign(value, origin->second);
            } else if (from < function.values.size()) {
                require(function.values[from] != nullptr, "SSA value has no type");
                const Type& type = *function.values[from];
                if (type.kind == Type::Kind::Pointer || type.kind == Type::Kind::FatRef) {
                    // A caller-provided pointer is an unknown contributor, not a contradiction:
                    // the value stays unchecked instead of being promoted to a verified extent.
                    Origin unknown;
                    unknown.unknown = true;
                    assign(value, unknown);
                }
            }
        };
        for (const Block& block : function.blocks) {
            for (const Phi& phi : block.phis) {
                for (const std::pair<std::uint32_t, std::uint32_t>& incoming : phi.incoming) {
                    inherit(phi.dest, incoming.second);
                }
            }
            for (const Instruction& inst : block.instructions) {
                if (inst.results.size() != 1) {
                    continue;
                }
                if (inst.opcode == Opcode::StackAddr) {
                    Origin origin{OriginKind::Stack, inst.allocation, false};
                    if (inst.type->kind == Type::Kind::Pointer && inst.type->pointee) {
                        const Layout object = layoutOf(*inst.type->pointee);
                        origin.object_known = object.known;
                        origin.object_size = object.size;
                    }
                    assign(inst.results[0], origin);
                    continue;
                }
                if (inst.opcode == Opcode::GlobalAddr) {
                    if (!inst.operands.empty()) {
                        assign(inst.results[0],
                               Origin{OriginKind::Global, inst.operands[0], false});
                    }
                    continue;
                }
                if (inst.operands.empty()) {
                    continue;
                }
                switch (inst.opcode) {
                case Opcode::FatrefData:
                case Opcode::SliceElementAddr:
                    assign(inst.results[0], Origin{OriginKind::Carrier, inst.carrier, false});
                    break;
                case Opcode::ElementAddr:
                case Opcode::FieldAddr:
                case Opcode::PtrQualify:
                case Opcode::RefToRaw:
                case Opcode::PtrOffsetUnsafe: {
                    inherit(inst.results[0], inst.operands[0]);
                    const auto entry = next.find(inst.results[0]);
                    if (entry == next.end() || entry->second.kind == OriginKind::Unknown ||
                        !entry->second.offset_known) {
                        break;
                    }
                    std::int64_t step = 0;
                    if (inst.opcode == Opcode::FieldAddr) {
                        if (type_of(inst.operands[0]).kind != Type::Kind::Pointer ||
                            !type_of(inst.operands[0]).pointee) {
                            entry->second.offset_known = false;
                            break;
                        }
                        const Type& aggregate = *type_of(inst.operands[0]).pointee;
                        const Layout object = layoutOf(aggregate);
                        if (!object.known || inst.field_index >= object.field_offsets.size()) {
                            entry->second.offset_known = false;
                            break;
                        }
                        step = object.field_offsets[inst.field_index];
                    } else if (inst.opcode == Opcode::ElementAddr ||
                               inst.opcode == Opcode::PtrOffsetUnsafe) {
                        const auto delta = inst.operands.size() == 2
                                               ? constants.find(inst.operands[1])
                                               : constants.end();
                        if (delta == constants.end()) {
                            entry->second.offset_known = false;
                            break;
                        }
                        if (inst.opcode == Opcode::ElementAddr &&
                            (inst.type->kind != Type::Kind::Pointer || !inst.type->pointee)) {
                            entry->second.offset_known = false;
                            break;
                        }
                        if (inst.opcode == Opcode::PtrOffsetUnsafe &&
                            (type_of(inst.operands[0]).kind != Type::Kind::Pointer ||
                             !type_of(inst.operands[0]).pointee)) {
                            entry->second.offset_known = false;
                            break;
                        }
                        const Type& pointee = inst.opcode == Opcode::ElementAddr
                                                  ? *inst.type->pointee
                                                  : *type_of(inst.operands[0]).pointee;
                        const Layout element = layoutOf(pointee);
                        std::int64_t scaled = 0;
                        if (!element.known ||
                            delta->second > static_cast<std::uint64_t>(
                                                std::numeric_limits<std::int64_t>::max()) ||
                            __builtin_mul_overflow(static_cast<std::int64_t>(delta->second),
                                                   element.size, &scaled)) {
                            entry->second.offset_known = false;
                            break;
                        }
                        step = scaled;
                    } else {
                        break;
                    }
                    if (__builtin_add_overflow(entry->second.offset, step, &entry->second.offset)) {
                        entry->second.offset_known = false;
                    }
                    break;
                }
                case Opcode::Select:
                    if (inst.operands.size() == 3) {
                        inherit(inst.results[0], inst.operands[1]);
                        inherit(inst.results[0], inst.operands[2]);
                    }
                    break;
                default:
                    break;
                }
            }
        }
        if (next == pointer_origin) {
            break;
        }
        pointer_origin = std::move(next);
    }
    const auto constant_length = [&](std::uint32_t value) -> std::optional<std::uint64_t> {
        const auto entry = constants.find(value);
        if (entry == constants.end()) {
            return std::nullopt;
        }
        return entry->second;
    };
    const auto extent_elements = [](const Layout& object, const Layout& element,
                                    std::int64_t offset) -> std::optional<std::uint64_t> {
        if (!object.known || !element.known || element.size == 0 || offset < 0 ||
            offset > object.size) {
            return std::nullopt;
        }
        const std::int64_t remaining = object.size - offset;
        if (remaining % element.size != 0) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(remaining / element.size);
    };
    for (std::size_t proof_index = 0; proof_index < function.proofs.size(); ++proof_index) {
        const BoundsProof& proof = function.proofs[proof_index];
        require(proof.id == proof_index, "SSA proof id is not canonical");
        if (enum_proofs.contains(static_cast<std::uint32_t>(proof_index))) {
            continue;
        }
        require(proof.guard < function.guards.size(), "SSA proof guard out of range");
        require(function.guards[proof.guard].kind == GuardKind::Bounds,
                "SSA bounds proof guard kind mismatch");
        require(proof.block == function.guards[proof.guard].success_block,
                "SSA bounds proof minted outside success edge");
        require(proof.index < function.values.size() && proof.length < function.values.size(),
                "SSA bounds proof operand out of range");
        require(type_of(proof.index).kind == Type::Kind::Usize &&
                    type_of(proof.length).kind == Type::Kind::Usize,
                "SSA bounds proof index/length type mismatch");
        const Instruction* check = nullptr;
        for (const Block& block : function.blocks) {
            for (const Instruction& inst : block.instructions) {
                if (inst.opcode == Opcode::BoundsCheck && inst.guard == proof.guard) {
                    require(check == nullptr, "SSA duplicate bounds check for guard");
                    check = &inst;
                }
            }
        }
        require(check != nullptr, "SSA bounds proof has no bounds check");
        require(check->results.size() == 1 &&
                    check->results[0] == function.guards[proof.guard].valid_value,
                "SSA bounds check result mismatch");
        require(check->operands.size() == 2 && check->base_token == proof.base_token,
                "SSA bounds check base mismatch");
        require(check->operands[0] == proof.index && check->operands[1] == proof.length,
                "SSA bounds check index/length mismatch");
    }
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.opcode == Opcode::ElementAddr || inst.opcode == Opcode::SliceElementAddr) {
                require(inst.operands.size() == 2, "SSA element address malformed");
                const BoundsProof* proof = findProof(function, inst.proof);
                require(proof != nullptr && !proof->enum_variant,
                        "SSA element address lacks bounds proof");
                require(dominates(proof->block, block.id),
                        "SSA bounds proof does not dominate element address");
                require(proof->index == inst.operands[1], "SSA bounds proof index mismatch");
                require(proof->base_token == inst.base_token, "SSA bounds proof base mismatch");
                if (inst.opcode == Opcode::ElementAddr) {
                    require(inst.type->kind == Type::Kind::Pointer && inst.type->pointee,
                            "SSA element address malformed");
                    const auto entry = pointer_origin.find(inst.operands[0]);
                    if (entry != pointer_origin.end()) {
                        require(!entry->second.ambiguous,
                                "SSA element address origin is ambiguous");
                        const Origin origin = entry->second;
                        const Layout element = layoutOf(*inst.type->pointee);
                        std::optional<std::uint64_t> extent;
                        if (origin.unknown) {
                            // A caller-provided contributor keeps the value unchecked.
                        } else if (origin.kind == OriginKind::Carrier) {
                            require(proof->carrier == origin.id,
                                    "SSA element address carrier mismatch");
                            const FatCarrier* carried = findCarrier(function, origin.id);
                            require(carried != nullptr,
                                    "SSA element address carrier id out of range");
                            require(proof->length == carried->length,
                                    "SSA element address length mismatch");
                        } else if (origin.kind == OriginKind::Stack) {
                            require(origin.offset_known,
                                    "SSA element address offset is not statically known");
                            require(element.size > 0, "SSA element address element size is zero");
                            Layout object;
                            object.known = origin.object_known;
                            object.size = origin.object_size;
                            extent = extent_elements(object, element, origin.offset);
                        } else if (origin.kind == OriginKind::Global) {
                            const auto symbol =
                                std::find_if(function.globals.begin(), function.globals.end(),
                                             [&](const GlobalSymbol& candidate) {
                                                 return candidate.id == origin.id;
                                             });
                            require(symbol != function.globals.end(),
                                    "SSA element address global symbol out of range");
                            require(origin.offset_known,
                                    "SSA element address offset is not statically known");
                            require(element.size > 0, "SSA element address element size is zero");
                            require(origin.offset >= 0 &&
                                        static_cast<std::uint64_t>(origin.offset) +
                                                static_cast<std::uint64_t>(element.size) <=
                                            static_cast<std::uint64_t>(symbol->size),
                                    "SSA global object is too small for the element");
                            require((static_cast<std::uint64_t>(symbol->size) -
                                     static_cast<std::uint64_t>(origin.offset)) %
                                            static_cast<std::uint64_t>(element.size) ==
                                        0,
                                    "SSA global size is not a multiple of the element size");
                            extent = (static_cast<std::uint64_t>(symbol->size) -
                                      static_cast<std::uint64_t>(origin.offset)) /
                                     static_cast<std::uint64_t>(element.size);
                        }
                        if (!origin.unknown && (origin.kind == OriginKind::Stack ||
                                                origin.kind == OriginKind::Global)) {
                            require(extent.has_value(),
                                    "SSA element address extent is not statically bounded");
                            const auto length = constant_length(proof->length);
                            require(length.has_value() && *length == *extent,
                                    "SSA element address extent length mismatch");
                        }
                    }
                }
                if (inst.opcode == Opcode::SliceElementAddr) {
                    require(proof->carrier == inst.carrier,
                            "SSA slice bounds proof carrier mismatch");
                    require(inst.carrier < function.fat_carriers.size(),
                            "SSA carrier id out of range");
                    require(proof->length == function.fat_carriers[inst.carrier].length,
                            "SSA slice bounds proof length mismatch");
                }
            }
        }
    }

    std::vector<bool> carrier_data_defined(function.values.size(), false);
    for (const FatCarrier& carrier : function.fat_carriers) {
        require(carrier.id < function.fat_carriers.size(), "SSA carrier id out of range");
        const bool incoming_parameter =
            (carrier.data == kNoValue && carrier.length == kNoValue) &&
            (std::any_of(function.parameters.begin(), function.parameters.end(),
                        [&](const Parameter& parameter) {
                            return parameter.value < function.values.size() &&
                                   function.values[parameter.value]->kind == Type::Kind::FatRef &&
                                   function.values[parameter.value]->pointee && carrier.element &&
                                   sameType(*function.values[parameter.value]->pointee,
                                            *carrier.element) &&
                                   function.values[parameter.value]->mutable_qualifier ==
                                       carrier.mutable_reference;
                        }) ||
             std::any_of(function.blocks.begin(), function.blocks.end(),
                         [&](const Block& block) {
                             return std::any_of(block.instructions.begin(), block.instructions.end(),
                                                [&](const Instruction& instruction) {
                                                    return instruction.opcode == Opcode::FatrefLoad &&
                                                           instruction.carrier == carrier.id;
                                                });
                         }));
        if (!incoming_parameter) {
            require(carrier.data < function.values.size() && carrier.length < function.values.size(),
                    "SSA carrier component out of range");
            const Type& data = type_of(carrier.data);
            require(data.kind == Type::Kind::Pointer,
                    "SSA fat reference data component is not a pointer");
            require(data.pointee && carrier.element && sameType(*data.pointee, *carrier.element),
                    "SSA fat reference element type mismatch");
            require(data.mutable_qualifier == carrier.mutable_reference,
                    "SSA fat reference mutability mismatch");
            require(type_of(carrier.length).kind == Type::Kind::Usize,
                    "SSA fat reference length is not usize");
        }
        if (carrier.is_string) {
            require(carrier.element->kind == Type::Kind::U8,
                    "SSA string literal must point to u8-encoded data");
        }
        if (carrier.phi_data != kNoValue || carrier.phi_length != kNoValue) {
            require(carrier.phi_data != kNoValue && carrier.phi_length != kNoValue,
                    "SSA fat reference phi bundle is incomplete");
            const auto find_phi = [&](std::uint32_t dest) -> const Phi* {
                for (const Block& block : function.blocks) {
                    for (const Phi& phi : block.phis) {
                        if (phi.dest == dest) {
                            return &phi;
                        }
                    }
                }
                return nullptr;
            };
            const Phi* data_phi = find_phi(carrier.phi_data);
            const Phi* length_phi = find_phi(carrier.phi_length);
            require(data_phi != nullptr && length_phi != nullptr,
                    "SSA fat reference phi component missing");
            require(data_phi->carrier == carrier.id && length_phi->carrier == carrier.id,
                    "SSA fat reference phi carrier mismatch");
            require(data_phi->dest == carrier.data && length_phi->dest == carrier.length,
                    "SSA fat reference phi components swapped");
            require(sameType(*data_phi->type, type_of(carrier.data)) &&
                        sameType(*length_phi->type, type_of(carrier.length)),
                    "SSA fat reference phi component type mismatch");
            require(data_phi->incoming.size() == length_phi->incoming.size(),
                    "SSA fat reference phi edge count mismatch");
            for (std::size_t index = 0; index < data_phi->incoming.size(); ++index) {
                require(data_phi->incoming[index].first == length_phi->incoming[index].first,
                        "SSA fat reference phi edges differ");
            }
        }
        if (carrier.data != kNoValue)
            carrier_data_defined[carrier.data] = true;
    }
    (void)carrier_data_defined;

    // Opcode-specific type and operand validation.
    for (const Block& block : function.blocks) {
        for (std::size_t instruction_index = 0; instruction_index < block.instructions.size();
             ++instruction_index) {
            const Instruction& inst = block.instructions[instruction_index];
            const std::size_t order = block.phis.size() + instruction_index + 1;
            const auto operand_type = [&](std::size_t index) -> const Type& {
                require(index < inst.operands.size(), "SSA operand count mismatch");
                return type_of(inst.operands[index]);
            };
            const auto operand_made_by = [&](std::size_t index, Opcode opcode) {
                require(index < inst.operands.size(), "SSA operand count mismatch");
                const std::uint32_t operand = inst.operands[index];
                return operand < defined_opcode.size() && has_definition[operand] &&
                       defined_opcode[operand] == opcode;
            };
            // A projection must name the carrier its operand was produced from. Values
            // without a producer (parameters, phis) have no carrier identity here.
            const auto carrier_identity = [&](std::uint32_t operand, std::uint32_t carrier) {
                const auto entry = produced_carrier.find(operand);
                return entry != produced_carrier.end() && entry->second == carrier;
            };
            const auto require_write_place = [&](std::size_t index) {
                const Type& place = operand_type(index);
                require(place.kind == Type::Kind::Pointer && place.mutable_qualifier,
                        "SSA write to a const-qualified place");
            };
            require(inst.type != nullptr, "SSA instruction type is missing");
            if (!inst.results.empty()) {
                require(sameType(type_of(inst.results[0]), *inst.type), "SSA result type mismatch");
            }
            if (inst.opcode == Opcode::Memcpy || inst.opcode == Opcode::Memmove ||
                inst.opcode == Opcode::Memset) {
                require(inst.operands.size() == 3 && isInteger(type_of(inst.operands[2])),
                        "SSA memory operation count/type malformed");
            }
            const auto result_type = [&](std::size_t index) -> const Type& {
                require(index < inst.results.size(), "SSA result count mismatch");
                return type_of(inst.results[index]);
            };
            const auto require_result = [&](std::size_t index, const Type& expected) {
                require(sameType(result_type(index), expected), "SSA result type mismatch");
            };
            switch (inst.opcode) {
            case Opcode::Iconst:
                require(hasOneResult(inst) && inst.operands.empty() && isInteger(*inst.type),
                        "SSA iconst malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::Fconst:
                require(hasOneResult(inst) && inst.operands.empty() && isFloating(*inst.type),
                        "SSA fconst malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::Bconst:
                require(hasOneResult(inst) && inst.operands.empty() &&
                            inst.type->kind == Type::Kind::Bool,
                        "SSA bconst malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::Charconst:
                require(hasOneResult(inst) && inst.operands.empty() &&
                            inst.type->kind == Type::Kind::Char,
                        "SSA charconst malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::Nullconst:
                require(hasOneResult(inst) && inst.operands.empty() &&
                            inst.type->kind == Type::Kind::Pointer,
                        "SSA nullconst malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::InegChecked:
                require(hasTwoResults(inst) && inst.operands.size() == 1 &&
                            isInteger(operand_type(0)),
                        "SSA checked negation malformed");
                require_result(0, operand_type(0));
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::IaddChecked:
            case Opcode::IsubChecked:
            case Opcode::ImulChecked:
            case Opcode::UaddChecked:
            case Opcode::UsubChecked:
            case Opcode::UmulChecked:
                require(hasTwoResults(inst) && inst.operands.size() == 2,
                        "SSA checked arithmetic malformed");
                require(isInteger(operand_type(0)) && isInteger(operand_type(1)) &&
                            sameType(operand_type(0), operand_type(1)),
                        "SSA checked arithmetic operand mismatch");
                require_result(0, operand_type(0));
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::InegWrap:
            case Opcode::UnegWrap:
            case Opcode::Not:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            isInteger(operand_type(0)),
                        "SSA unary integer malformed");
                require_result(0, operand_type(0));
                break;
            case Opcode::IaddWrap:
            case Opcode::IsubWrap:
            case Opcode::ImulWrap:
            case Opcode::UaddWrap:
            case Opcode::UsubWrap:
            case Opcode::UmulWrap:
            case Opcode::And:
            case Opcode::Or:
            case Opcode::Xor:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            isInteger(operand_type(0)) &&
                            sameType(operand_type(0), operand_type(1)),
                        "SSA binary integer malformed");
                require_result(0, operand_type(0));
                break;
            case Opcode::SdivChecked:
            case Opcode::SremChecked:
            case Opcode::UdivChecked:
            case Opcode::UremChecked:
                require(hasTwoResults(inst) && inst.operands.size() == 2 &&
                            isInteger(operand_type(0)) &&
                            sameType(operand_type(0), operand_type(1)),
                        "SSA division malformed");
                require_result(0, operand_type(0));
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::ShlCheckedCount:
            case Opcode::AshrCheckedCount:
            case Opcode::LshrCheckedCount:
                require(hasTwoResults(inst) && inst.operands.size() == 2 &&
                            isInteger(operand_type(0)) && operand_type(1).kind == Type::Kind::U32,
                        "SSA shift malformed");
                require_result(0, operand_type(0));
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::BoolNot:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Bool &&
                            inst.type->kind == Type::Kind::Bool,
                        "SSA bool.not malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::BoolEq:
            case Opcode::BoolNe:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Bool &&
                            operand_type(1).kind == Type::Kind::Bool &&
                            inst.type->kind == Type::Kind::Bool,
                        "SSA bool equality malformed for " + typeName(operand_type(0)) + " and " +
                            typeName(operand_type(1)));
                require_result(0, *inst.type);
                break;
            case Opcode::Icmp:
                require(
                    hasOneResult(inst) && inst.operands.size() == 2 && isInteger(operand_type(0)) &&
                        sameType(operand_type(0), operand_type(1)) &&
                        inst.type->kind == Type::Kind::Bool && isIntegerPredicate(inst.predicate),
                    "SSA icmp malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::Fadd:
            case Opcode::Fsub:
            case Opcode::Fmul:
            case Opcode::Fdiv:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            isFloating(operand_type(0)) &&
                            sameType(operand_type(0), operand_type(1)) &&
                            sameType(*inst.type, operand_type(0)),
                        "SSA floating arithmetic malformed");
                break;
            case Opcode::Fneg:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            isFloating(operand_type(0)) && sameType(*inst.type, operand_type(0)),
                        "SSA floating negation malformed");
                break;
            case Opcode::Fcmp:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            isFloating(operand_type(0)) &&
                            sameType(operand_type(0), operand_type(1)) &&
                            inst.type->kind == Type::Kind::Bool && isFloatPredicate(inst.predicate),
                        "SSA fcmp malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::CharIcmp:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Char &&
                            operand_type(1).kind == Type::Kind::Char &&
                            inst.type->kind == Type::Kind::Bool &&
                            (inst.predicate == Predicate::Eq || inst.predicate == Predicate::Ne ||
                             inst.predicate == Predicate::Ult || inst.predicate == Predicate::Ule ||
                             inst.predicate == Predicate::Ugt || inst.predicate == Predicate::Uge),
                        "SSA char.icmp malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::PtrEq:
            case Opcode::PtrNe:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            sameType(operand_type(0), operand_type(1)) &&
                            inst.type->kind == Type::Kind::Bool,
                        "SSA pointer comparison malformed");
                require_result(0, *inst.type);
                break;
            case Opcode::RefToRaw:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            inst.type->kind == Type::Kind::Pointer && operand_type(0).pointee &&
                            inst.type->pointee &&
                            sameType(*operand_type(0).pointee, *inst.type->pointee) &&
                            (operand_type(0).mutable_qualifier || !inst.type->mutable_qualifier),
                        "SSA ref.to.raw malformed");
                break;
            case Opcode::PtrQualify:
                // Safe weakening keeps the pointee type: only mut -> const is allowed.
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            inst.type->kind == Type::Kind::Pointer && operand_type(0).pointee &&
                            inst.type->pointee &&
                            sameType(*operand_type(0).pointee, *inst.type->pointee) &&
                            (operand_type(0).mutable_qualifier || !inst.type->mutable_qualifier),
                        "SSA pointer qualification malformed");
                break;
            case Opcode::PtrReinterpretUnsafe:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee && inst.type->kind == Type::Kind::Pointer &&
                            inst.type->pointee,
                        "SSA pointer reinterpret malformed");
                break;
            case Opcode::PtrToIntUnsafe:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            inst.type->kind == Type::Kind::Usize,
                        "SSA pointer-to-integer conversion malformed");
                break;
            case Opcode::IntToPtrUnsafe:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Usize &&
                            inst.type->kind == Type::Kind::Pointer,
                        "SSA integer-to-pointer conversion malformed");
                break;
            case Opcode::Sext:
            case Opcode::Zext:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            (isInteger(operand_type(0)) ||
                             operand_type(0).kind == Type::Kind::Bool) &&
                            (isInteger(*inst.type) || inst.type->kind == Type::Kind::Bool) &&
                            integerWidth(*inst.type) > integerWidth(operand_type(0)),
                        "SSA integer extension malformed");
                break;
            case Opcode::Trunc:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            isInteger(operand_type(0)) &&
                            isInteger(*inst.type) &&
                            integerWidth(*inst.type) < integerWidth(operand_type(0)),
                        "SSA integer truncation malformed");
                break;
            case Opcode::Sitofp:
            case Opcode::Uitofp:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            isInteger(operand_type(0)) && isFloating(*inst.type),
                        "SSA int-to-float malformed");
                break;
            case Opcode::Fpext:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::F32 &&
                            inst.type->kind == Type::Kind::F64,
                        "SSA float extension malformed");
                break;
            case Opcode::Fptrunc:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::F64 &&
                            inst.type->kind == Type::Kind::F32,
                        "SSA float truncation malformed");
                break;
            case Opcode::FptosiChecked:
            case Opcode::FptouiChecked:
                require(hasTwoResults(inst) && inst.operands.size() == 1 &&
                            isFloating(operand_type(0)) && isInteger(*inst.type),
                        "SSA checked float cast malformed");
                require_result(0, *inst.type);
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::IntToCharChecked:
                require(hasTwoResults(inst) && inst.operands.size() == 1 &&
                            isInteger(operand_type(0)) && inst.type->kind == Type::Kind::Char,
                        "SSA int-to-char malformed");
                require_result(0, *inst.type);
                require_result(1, *scalar(Type::Kind::Bool));
                break;
            case Opcode::CharToInt:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Char && isInteger(*inst.type),
                        "SSA char-to-int malformed");
                break;
            case Opcode::Select:
                require(hasOneResult(inst) && inst.operands.size() == 3 &&
                            operand_type(0).kind == Type::Kind::Bool &&
                            sameType(operand_type(1), operand_type(2)) &&
                            sameType(*inst.type, operand_type(1)),
                        "SSA select malformed");
                break;
            case Opcode::BoundsCheck:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Usize &&
                            operand_type(1).kind == Type::Kind::Usize &&
                            inst.type->kind == Type::Kind::Bool,
                        "SSA bounds.check malformed");
                break;
            case Opcode::StackAddr:
                require(hasOneResult(inst) && inst.type->kind == Type::Kind::Pointer &&
                            inst.allocation != kNoValue,
                        "SSA stack.addr malformed");
                break;
            case Opcode::GlobalAddr:
                require(hasOneResult(inst) && !inst.operands.empty() &&
                            inst.type->kind == Type::Kind::Pointer && inst.type->pointee,
                        "SSA global.addr malformed");
                break;
            case Opcode::FieldAddr: {
                const Type& base = operand_type(0);
                const Type& field_result = *inst.type;
                require(
                    hasOneResult(inst) && inst.operands.size() == 1 &&
                        base.kind == Type::Kind::Pointer && base.pointee &&
                        field_result.kind == Type::Kind::Pointer && field_result.pointee &&
                        base.pointee->kind == Type::Kind::Aggregate && !base.pointee->is_enum &&
                        inst.field_index < base.pointee->fields.size() &&
                        sameType(*field_result.pointee, base.pointee->fields[inst.field_index]) &&
                        (!field_result.mutable_qualifier || base.mutable_qualifier),
                    "SSA field.addr malformed");
                break;
            }
            case Opcode::ElementAddr:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[1]).kind == Type::Kind::Usize &&
                            inst.type->kind == Type::Kind::Pointer && operand_type(0).pointee &&
                            inst.type->pointee &&
                            sameType(*operand_type(0).pointee, *inst.type->pointee) &&
                            (!inst.type->mutable_qualifier || operand_type(0).mutable_qualifier),
                        "SSA element address malformed");
                break;
            case Opcode::SliceElementAddr: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::FatRef &&
                            type_of(inst.operands[1]).kind == Type::Kind::Usize &&
                            inst.type->kind == Type::Kind::Pointer && inst.type->pointee &&
                            carrier != nullptr && carrier->element &&
                            carrier->mutable_reference == inst.type->mutable_qualifier &&
                            sameType(*inst.type->pointee, *carrier->element) &&
                            sameType(operand_type(0), *fat_reference(carrier->element,
                                                                     carrier->mutable_reference)) &&
                            carrier_identity(inst.operands[0], inst.carrier),
                        "SSA slice element address malformed");
                break;
            }
            case Opcode::PtrOffsetUnsafe:
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee && inst.type->kind == Type::Kind::Pointer &&
                            inst.type->pointee &&
                            sameType(*inst.type->pointee, *operand_type(0).pointee) &&
                            (!inst.type->mutable_qualifier || operand_type(0).mutable_qualifier) &&
                            isInteger(operand_type(1)),
                        "SSA pointer offset malformed");
                break;
            case Opcode::FnAddr:
                require(hasOneResult(inst) && inst.type->kind == Type::Kind::Function,
                        "SSA fn.addr malformed");
                break;
            case Opcode::Load:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind != Type::Kind::Aggregate &&
                            operand_type(0).pointee->kind != Type::Kind::FatRef &&
                            operand_type(0).pointee->kind != Type::Kind::Unit &&
                            sameType(*inst.type, *operand_type(0).pointee),
                        "SSA load malformed");
                break;
            case Opcode::Store:
                require(inst.results.empty() && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind != Type::Kind::Aggregate &&
                            operand_type(0).pointee->kind != Type::Kind::FatRef &&
                            operand_type(0).pointee->kind != Type::Kind::Unit &&
                            sameType(*inst.type, *operand_type(0).pointee) &&
                            sameType(operand_type(1), *inst.type),
                        "SSA store malformed");
                require_write_place(0);
                break;
            case Opcode::Memcpy:
            case Opcode::Memmove:
                require(inst.results.empty() && inst.operands.size() == 3 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee && !containsFatRef(*operand_type(0).pointee) &&
                            operand_type(1).kind == Type::Kind::Pointer &&
                            operand_type(1).pointee && !containsFatRef(*operand_type(1).pointee) &&
                            operand_type(2).kind == Type::Kind::Usize,
                        "SSA memory intrinsic malformed or copies a live descriptor");
                require_write_place(0);
                break;
            case Opcode::Memset:
                require(inst.results.empty() && inst.operands.size() == 3 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee && !containsFatRef(*operand_type(0).pointee) &&
                            isInteger(operand_type(1)) && operand_type(2).kind == Type::Kind::Usize,
                        "SSA memset malformed or writes a live descriptor");
                require_write_place(0);
                break;
            case Opcode::LifetimeStart:
            case Opcode::LifetimeEnd:
            case Opcode::DbgValue:
            case Opcode::DbgDeclare:
                require(inst.results.empty(), "SSA metadata instruction produced a value");
                break;
            case Opcode::CallDirect:
            case Opcode::CallIndirect:
                require(inst.results.size() <= 1, "SSA call has multiple results");
                for (const std::uint32_t extra : {inst.sret, inst.environment}) {
                    if (extra == kNoValue) {
                        continue;
                    }
                    require_operand(extra, block.id, order, true);
                    require(function.values[extra] != nullptr, "SSA value has no type");
                }
                if (inst.sret != kNoValue) {
                    const Type& sret = *function.values[inst.sret];
                    require(inst.type && sret.kind == Type::Kind::Pointer && sret.pointee &&
                                sameType(*sret.pointee, *inst.type),
                            "SSA call sret type mismatch");
                }
                require(inst.type &&
                            (inst.type->kind == Type::Kind::Unit ||
                             inst.type->kind == Type::Kind::Never || isScalar(*inst.type) ||
                             (inst.results.empty() && (inst.type->kind == Type::Kind::Aggregate ||
                                                       inst.type->kind == Type::Kind::FatRef))),
                        "SSA call result type is not first-class");
                if (inst.opcode == Opcode::CallIndirect) {
                    require(!inst.operands.empty() && inst.callee.empty(),
                            "SSA indirect call has no callee value");
                    const Type& callee_type = operand_type(0);
                    require((callee_type.kind == Type::Kind::Pointer && callee_type.pointee &&
                             callee_type.pointee->kind == Type::Kind::Function) ||
                                callee_type.kind == Type::Kind::Function,
                            "SSA indirect call callee is not a function pointer or function value");
                    const Type& signature = callee_type.kind == Type::Kind::Function
                                                ? callee_type
                                                : *callee_type.pointee;
                    require(inst.operands.size() - 1 == signature.parameters.size(),
                            "SSA indirect call arity mismatch");
                    for (std::size_t index = 0; index < signature.parameters.size(); ++index) {
                        require(sameType(operand_type(index + 1), signature.parameters[index]),
                                "SSA indirect call argument type mismatch");
                    }
                    require(signature.result != nullptr && sameType(*inst.type, *signature.result),
                            "SSA indirect call result type mismatch");
                } else {
                    require(!inst.callee.empty(), "SSA direct call has no callee");
                }
                break;
            case Opcode::AggregateMake: {
                require(inst.results.empty() && !inst.operands.empty() &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                            !operand_type(0).pointee->is_enum &&
                            operand_type(0).pointee->fields.size() == inst.operands.size() - 1,
                        "SSA aggregate.make malformed");
                require_write_place(0);
                for (std::size_t index = 1; index < inst.operands.size(); ++index) {
                    require(
                        sameType(operand_type(index), operand_type(0).pointee->fields[index - 1]),
                        "SSA aggregate.make field type mismatch");
                }
                break;
            }
            case Opcode::AggregateCopy:
            case Opcode::AggregateMove:
                require(operand_type(0).kind == Type::Kind::Pointer && operand_type(0).pointee &&
                            operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                            !containsFatRef(*operand_type(0).pointee) && operand_type(1).pointee &&
                            sameType(*operand_type(0).pointee, *operand_type(1).pointee),
                        "SSA aggregate copy/move malformed or copies a live descriptor");
                for (const Block& alias_block : function.blocks) {
                    for (const Instruction& alias : alias_block.instructions) {
                        if (alias.opcode == Opcode::PtrReinterpretUnsafe &&
                            !alias.results.empty()) {
                            require(std::find(inst.operands.begin(), inst.operands.end(),
                                              alias.results.front()) == inst.operands.end(),
                                    "SSA aggregate copy/move may alias");
                        }
                    }
                }
                if (inst.opcode == Opcode::AggregateCopy) {
                    const auto copy_type = [&](const auto& self, const Type& type) -> bool {
                        if (type.kind == Type::Kind::FatRef) {
                            return false;
                        }
                        if (type.kind == Type::Kind::Aggregate) {
                            for (const Type& field : type.fields) {
                                if (!self(self, field)) {
                                    return false;
                                }
                            }
                            return true;
                        }
                        return type.kind != Type::Kind::Pointer;
                    };
                    require(operand_type(1).pointee &&
                                copy_type(copy_type, *operand_type(1).pointee),
                            "SSA aggregate.copy source is not Copy");
                }
                require(
                    inst.results.empty() && inst.operands.size() == 2 &&
                        inst.operands[0] != inst.operands[1] &&
                        operand_type(0).kind == Type::Kind::Pointer && operand_type(0).pointee &&
                        operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                        operand_type(1).kind == Type::Kind::Pointer && operand_type(1).pointee &&
                        sameType(*operand_type(1).pointee, *operand_type(0).pointee),
                    "SSA aggregate copy/move malformed");
                require_write_place(0);
                break;
            case Opcode::EnumMake: {
                require(inst.results.empty() && inst.operands.size() >= 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                            operand_type(0).pointee->is_enum &&
                            inst.variant < operand_type(0).pointee->fields.size() &&
                            operand_type(1).kind == Type::Kind::U32,
                        "SSA enum.make malformed");
                require_write_place(0);
                if (operand_type(0).pointee->fields[inst.variant].kind == Type::Kind::Unit) {
                    require(inst.operands.size() == 2, "SSA unit enum.make has payload");
                } else {
                    require(inst.operands.size() == 3 &&
                                sameType(operand_type(2),
                                         operand_type(0).pointee->fields[inst.variant]),
                            "SSA enum.make payload mismatch");
                }
                bool tag_constant = false;
                // Any block's Iconst for this value id is accepted; producer dominance is
                // not re-proved here (the enum.get fact is the tag check).
                for (const Block& tag_block : function.blocks) {
                    for (const Instruction& tag : tag_block.instructions) {
                        if (!tag.results.empty() && tag.results.front() == inst.operands[1] &&
                            tag.opcode == Opcode::Iconst) {
                            tag_constant = true;
                            require(tag.immediate == inst.variant,
                                    "SSA enum.make tag/variant mismatch");
                        }
                    }
                }
                require(tag_constant, "SSA enum.make requires a constant tag");
                break;
            }
            case Opcode::InsertValue:
                require(inst.results.empty() && inst.operands.size() == 2 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                            !operand_type(0).pointee->is_enum &&
                            inst.field_index < operand_type(0).pointee->fields.size() &&
                            sameType(operand_type(1),
                                     operand_type(0).pointee->fields[inst.field_index]),
                        "SSA insert.value malformed");
                require_write_place(0);
                break;
            case Opcode::ExtractValue: {
                const Type& aggregate_type = operand_type(0);
                const bool valid_aggregate =
                    aggregate_type.kind == Type::Kind::Pointer && aggregate_type.pointee &&
                    aggregate_type.pointee->kind == Type::Kind::Aggregate &&
                    !aggregate_type.pointee->is_enum &&
                    inst.field_index < aggregate_type.pointee->fields.size();
                const bool unit_field =
                    valid_aggregate &&
                    aggregate_type.pointee->fields[inst.field_index].kind == Type::Kind::Unit;
                require(inst.operands.size() == 1 && valid_aggregate &&
                            (unit_field
                                 ? inst.results.empty()
                                 : hasOneResult(inst) &&
                                       sameType(*inst.type,
                                                aggregate_type.pointee->fields[inst.field_index])),
                        "SSA extract.value malformed");
                break;
            }
            case Opcode::EnumTag:
                require(hasOneResult(inst) && inst.operands.size() == 1 &&
                            operand_type(0).kind == Type::Kind::Pointer &&
                            operand_type(0).pointee &&
                            operand_type(0).pointee->kind == Type::Kind::Aggregate &&
                            operand_type(0).pointee->is_enum && inst.type->kind == Type::Kind::U32,
                        "SSA enum.tag malformed");
                break;
            case Opcode::EnumPayload: {
                require(inst.operands.size() == 1, "SSA enum.payload malformed");
                const Type& enum_type = operand_type(0);
                require(enum_type.kind == Type::Kind::Pointer && enum_type.pointee &&
                            enum_type.pointee->kind == Type::Kind::Aggregate &&
                            enum_type.pointee->is_enum,
                        "SSA enum.payload expects aggregate pointer");
                const Type& enum_pointee = *enum_type.pointee;
                require(inst.proof != kNoValue && inst.proof < function.proofs.size(),
                        "SSA enum.payload proof out of range");
                const BoundsProof& enum_proof = function.proofs[inst.proof];
                require(enum_proof.id == inst.proof && enum_proof.enum_variant &&
                            enum_proof.base_token == inst.operands[0] &&
                            enum_proof.variant == inst.variant &&
                            enum_proof.guard < function.values.size(),
                        "SSA enum.payload lacks a variant guard");
                require(inst.variant < enum_pointee.fields.size(),
                        "SSA enum.payload variant out of range");
                const bool unit_payload =
                    enum_pointee.fields[inst.variant].kind == Type::Kind::Unit;
                require(
                    (unit_payload
                         ? inst.results.empty()
                         : hasOneResult(inst) && inst.type->kind == Type::Kind::Pointer &&
                               inst.type->pointee &&
                               sameType(*inst.type->pointee, enum_pointee.fields[inst.variant])),
                    "SSA enum.payload malformed or missing variant proof");
                break;
            }
            case Opcode::FatrefMake: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            inst.type->kind == Type::Kind::FatRef &&
                            type_of(inst.operands[0]).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[1]).kind == Type::Kind::Usize &&
                            carrier != nullptr && carrier->data == inst.operands[0] &&
                            carrier->length == inst.operands[1] && carrier->element &&
                            sameType(*inst.type,
                                     *fat_reference(carrier->element, carrier->mutable_reference)),
                        "SSA fatref.make malformed");
                break;
            }
            case Opcode::FatrefLoad: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(hasOneResult(inst) && inst.operands.size() == 1,
                        "SSA fatref.load operand count malformed");
                const Type& slot = type_of(inst.operands[0]);
                require(slot.kind == Type::Kind::Pointer && slot.pointee &&
                            slot.pointee->kind == Type::Kind::FatRef,
                        "SSA fatref.load descriptor slot malformed");
                require(inst.type->kind == Type::Kind::FatRef && inst.type->pointee,
                        "SSA fatref.load result type malformed");
                require(carrier != nullptr && carrier->element != nullptr,
                        "SSA fatref.load descriptor carrier missing");
                require(sameType(*inst.type->pointee, *carrier->element),
                        "SSA fatref.load malformed: carrier element mismatch");
                require(inst.type->mutable_qualifier == carrier->mutable_reference,
                        "SSA fatref.load carrier mutability mismatch");
                require(sameType(*type_of(inst.operands[0]).pointee, *inst.type),
                        "SSA fatref.load slot type mismatch");
                break;
            }
            case Opcode::FatrefStore: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(inst.results.empty() && inst.operands.size() == 3 &&
                            type_of(inst.operands[0]).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[0]).pointee &&
                            type_of(inst.operands[0]).pointee->kind == Type::Kind::FatRef &&
                            type_of(inst.operands[1]).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[2]).kind == Type::Kind::Usize &&
                            carrier != nullptr && carrier->element != nullptr &&
                            carrier->data == inst.operands[1] &&
                            carrier->length == inst.operands[2] &&
                            sameType(*type_of(inst.operands[0]).pointee,
                                     *fat_reference(carrier->element, carrier->mutable_reference)),
                        "SSA fatref.store malformed");
                require_write_place(0);
                break;
            }
            case Opcode::FatrefData:
            case Opcode::FatrefLength: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(hasOneResult(inst) && inst.operands.size() == 1 && carrier != nullptr &&
                            type_of(inst.operands[0]).kind == Type::Kind::FatRef &&
                            sameType(operand_type(0), *fat_reference(carrier->element,
                                                                     carrier->mutable_reference)) &&
                            (carrier_identity(inst.operands[0], inst.carrier) ||
                             ((carrier->data == kNoValue && carrier->length == kNoValue) &&
                              std::any_of(function.parameters.begin(), function.parameters.end(),
                                          [&](const Parameter& parameter) {
                                              return parameter.value == inst.operands[0];
                                          }))) &&
                            ((inst.opcode == Opcode::FatrefData
                                  ? inst.type->kind == Type::Kind::Pointer && carrier->element &&
                                        sameType(*inst.type, *pointer(carrier->element,
                                                                      carrier->mutable_reference))
                                  : inst.type->kind == Type::Kind::Usize)),
                        "SSA fat-reference component extraction malformed");
                break;
            }
            case Opcode::SliceFromArray: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            inst.type->kind == Type::Kind::FatRef && carrier != nullptr &&
                            carrier->element != nullptr && !carrier->is_string &&
                            type_of(inst.operands[0]).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[0]).pointee &&
                            sameType(*type_of(inst.operands[0]).pointee, *carrier->element) &&
                            type_of(inst.operands[1]).kind == Type::Kind::Usize &&
                            operand_made_by(1, Opcode::Iconst) &&
                            carrier->data == inst.operands[0] &&
                            carrier->length == inst.operands[1] &&
                            sameType(*inst.type,
                                     *fat_reference(carrier->element, carrier->mutable_reference)),
                        "SSA slice.from.array malformed");
                break;
            }
            case Opcode::StringLiteral: {
                const FatCarrier* carrier = findCarrier(function, inst.carrier);
                const TypePtr byte = scalar(Type::Kind::U8);
                require(hasOneResult(inst) && inst.operands.size() == 2 &&
                            inst.type->kind == Type::Kind::FatRef && carrier != nullptr &&
                            carrier->is_string && !carrier->mutable_reference && carrier->element &&
                            sameType(*carrier->element, *byte) &&
                            type_of(inst.operands[0]).kind == Type::Kind::Pointer &&
                            type_of(inst.operands[0]).pointee &&
                            !type_of(inst.operands[0]).mutable_qualifier &&
                            sameType(*type_of(inst.operands[0]).pointee, *byte) &&
                            type_of(inst.operands[1]).kind == Type::Kind::Usize &&
                            operand_made_by(0, Opcode::GlobalAddr) &&
                            operand_made_by(1, Opcode::Iconst) &&
                            carrier->data == inst.operands[0] &&
                            carrier->length == inst.operands[1] &&
                            sameType(*inst.type, *fat_reference(byte, false)),
                        "SSA string literal malformed");
                break;
            }
            default:
                break;
            }
        }
    }
    verifyProvenance(function, cfg);
}

void constructSsa(Function& function, const std::vector<Variable>& variables) {
    const auto placements = placePhis(function, variables);
    std::unordered_map<std::string, std::unordered_map<std::uint32_t, std::uint32_t>> definitions;
    for (const Variable& variable : variables) {
        for (const std::uint32_t block : variable.definitions) {
            require(block < function.blocks.size(), "SSA variable definition block out of range");
            const Block& definition_block = function.blocks[block];
            const auto explicit_definition = variable.definition_values.find(block);
            if (explicit_definition != variable.definition_values.end()) {
                definitions[variable.name][block] = explicit_definition->second;
            } else {
                for (auto it = definition_block.instructions.rbegin();
                     it != definition_block.instructions.rend(); ++it) {
                    if (!it->results.empty()) {
                        definitions[variable.name][block] = it->results.front();
                        break;
                    }
                }
            }
        }
    }
    std::unordered_map<std::string, std::unordered_map<std::uint32_t, std::uint32_t>> phis;
    std::unordered_map<std::string, std::unordered_map<std::uint32_t, std::size_t>> phi_indices;
    for (const PhiPlacement& placement : placements) {
        const auto found = definitions.find(placement.variable);
        if (found == definitions.end() || found->second.empty()) {
            continue;
        }
        const std::uint32_t type_value = found->second.begin()->second;
        Phi phi;
        phi.dest = static_cast<std::uint32_t>(function.values.size());
        function.values.push_back(function.values[type_value]);
        phi.type = function.values[type_value];
        phi_indices[placement.variable][placement.block] =
            function.blocks[placement.block].phis.size();
        function.blocks[placement.block].phis.push_back(phi);
        phis[placement.variable][placement.block] = phi.dest;
    }
    const CfgAnalysis cfg = analyzeCfg(function);
    std::vector<std::vector<std::uint32_t>> dominator_children(function.blocks.size());
    for (std::size_t block = 0; block < function.blocks.size(); ++block) {
        if (block == function.entry || !cfg.reachable[block]) {
            continue;
        }
        std::uint32_t idom = kNoValue;
        std::size_t best = 0;
        for (std::uint32_t candidate = 0; candidate < function.blocks.size(); ++candidate) {
            if (candidate == block || !cfg.dominators[block][candidate]) {
                continue;
            }
            std::size_t count = 0;
            for (const std::uint8_t dominates : cfg.dominators[candidate]) {
                count += dominates;
            }
            if (idom == kNoValue || count > best) {
                idom = candidate;
                best = count;
            }
        }
        if (idom != kNoValue) {
            dominator_children[idom].push_back(static_cast<std::uint32_t>(block));
        }
    }
    for (const Variable& variable : variables) {
        const auto definition_entry = definitions.find(variable.name);
        const auto phi_entry = phis.find(variable.name);
        std::set<std::uint32_t> definition_values;
        if (definition_entry != definitions.end()) {
            for (const auto& [block, value] : definition_entry->second) {
                static_cast<void>(block);
                definition_values.insert(value);
            }
        }
        std::vector<std::uint32_t> stack;
        const std::function<void(std::uint32_t)> visit = [&](std::uint32_t block_id) {
            const std::size_t base = stack.size();
            if (definition_entry != definitions.end() && block_id == function.entry) {
                const auto entry_definition = definition_entry->second.find(block_id);
                if (entry_definition != definition_entry->second.end()) {
                    stack.push_back(entry_definition->second);
                }
            }
            if (phi_entry != phis.end()) {
                const auto phi_for_block = phi_entry->second.find(block_id);
                if (phi_for_block != phi_entry->second.end()) {
                    stack.push_back(phi_for_block->second);
                }
            }
            if (false) {
                const auto entry_definition = definition_entry->second.find(block_id);
                if (entry_definition != definition_entry->second.end() &&
                    block_id == function.entry) {
                    stack.push_back(entry_definition->second);
                }
            }
            Block& block = function.blocks[block_id];
            for (Instruction& inst : block.instructions) {
                if (inst.opcode == Opcode::DbgValue || inst.opcode == Opcode::DbgDeclare) {
                    continue;
                }
                for (std::uint32_t& operand : inst.operands) {
                    if (definition_values.contains(operand)) {
                        require(!stack.empty(), "SSA variable has no reaching definition");
                        operand = stack.back();
                    }
                }
                for (const std::uint32_t result : inst.results) {
                    if (definition_values.contains(result)) {
                        stack.push_back(result);
                    }
                }
            }
            const auto rename_value = [&](std::uint32_t value) {
                if (!definition_values.contains(value)) {
                    return value;
                }
                require(!stack.empty(), "SSA variable has no reaching definition");
                return stack.back();
            };
            block.terminator.value = rename_value(block.terminator.value);
            block.terminator.condition = rename_value(block.terminator.condition);
            for (std::uint32_t& argument : block.terminator.arguments) {
                argument = rename_value(argument);
            }
            for (const std::uint32_t successor : cfg.successors[block_id]) {
                if (phi_entry == phis.end()) {
                    continue;
                }
                const auto successor_phi = phi_entry->second.find(successor);
                if (successor_phi == phi_entry->second.end()) {
                    continue;
                }
                require(!stack.empty(), "SSA phi input has no reaching definition");
                Phi& phi = function.blocks[successor].phis[phi_indices[variable.name][successor]];
                bool found = false;
                for (auto& [predecessor, incoming] : phi.incoming) {
                    if (predecessor == block_id) {
                        incoming = stack.back();
                        found = true;
                    }
                }
                if (!found) {
                    phi.incoming.emplace_back(block_id, stack.back());
                }
            }
            for (const std::uint32_t child : dominator_children[block_id]) {
                visit(child);
            }
            stack.resize(base);
        };
        if (function.entry < function.blocks.size()) {
            visit(function.entry);
        }
    }
}

void splitCriticalEdges(Function& function) {
    bool changed = true;
    while (changed) {
        changed = false;
        const CfgAnalysis cfg = analyzeCfg(function);
        for (std::size_t block_index = 0; block_index < function.blocks.size(); ++block_index) {
            if (cfg.successors[block_index].size() < 2) {
                continue;
            }
            for (const std::uint32_t target : cfg.successors[block_index]) {
                if (cfg.predecessors[target].size() < 2) {
                    continue;
                }
                const std::uint32_t new_id = static_cast<std::uint32_t>(function.blocks.size());
                Block split;
                split.id = new_id;
                split.terminator.kind = TerminatorKind::Br;
                split.terminator.target = target;
                function.blocks.push_back(split);
                for (Phi& phi : function.blocks[target].phis) {
                    for (auto& [predecessor, value] : phi.incoming) {
                        if (predecessor == static_cast<std::uint32_t>(block_index)) {
                            predecessor = new_id;
                        }
                    }
                }
                Terminator& terminator = function.blocks[block_index].terminator;
                switch (terminator.kind) {
                case TerminatorKind::Br:
                    terminator.target = new_id;
                    break;
                case TerminatorKind::CondBr:
                    if (terminator.true_target == target) {
                        terminator.true_target = new_id;
                    }
                    if (terminator.false_target == target) {
                        terminator.false_target = new_id;
                    }
                    break;
                case TerminatorKind::Switch:
                    for (auto& item : terminator.cases) {
                        if (item.second == target) {
                            item.second = new_id;
                        }
                    }
                    if (terminator.default_target == target) {
                        terminator.default_target = new_id;
                    }
                    break;
                default:
                    break;
                }
                changed = true;
                break;
            }
            if (changed) {
                break;
            }
        }
    }
}

void verify(const Program& program) {
    std::unordered_map<std::string, const Function*> functions;
    for (const Function& function : program.functions) {
        require(!function.name.empty(), "SSA function has no name");
        require(functions.emplace(function.name, &function).second, "SSA duplicate function name");
    }
    for (const Function& external : program.externals) {
        require(!external.name.empty(), "SSA external function has no name");
        require(external.signature != nullptr && external.signature->kind == Type::Kind::Function,
                "SSA external function has no signature");
        require(functions.emplace(external.name, &external).second, "SSA duplicate external name");
    }
    for (const Function& function : program.functions) {
        verify(function);
    }
    const auto verify_noreturn = [&](const Function& function, const Terminator& terminator) {
        if (terminator.kind != TerminatorKind::CallNoreturnDirect &&
            terminator.kind != TerminatorKind::CallNoreturnIndirect) {
            return;
        }
        const Type* signature = nullptr;
        if (terminator.kind == TerminatorKind::CallNoreturnDirect) {
            require(!terminator.callee_name.empty(), "SSA noreturn direct call has no callee");
            const auto found = functions.find(terminator.callee_name);
            require(found != functions.end(), "SSA noreturn call to unknown function");
            signature = found->second->signature.get();
        } else {
            require(terminator.callee < function.values.size(),
                    "SSA noreturn indirect callee out of range");
            require(function.values[terminator.callee] != nullptr, "SSA value has no type");
            const Type& callee_type = *function.values[terminator.callee];
            require(callee_type.kind == Type::Kind::Pointer && callee_type.pointee != nullptr &&
                        callee_type.pointee->kind == Type::Kind::Function,
                    "SSA noreturn indirect target is not a function");
            signature = callee_type.pointee.get();
        }
        require(signature != nullptr && signature->kind == Type::Kind::Function &&
                    signature->result != nullptr && signature->result->kind == Type::Kind::Never,
                "SSA noreturn target does not return never");
        require(signature->parameters.size() == terminator.arguments.size(),
                "SSA noreturn argument count mismatch");
        for (std::size_t index = 0; index < terminator.arguments.size(); ++index) {
            require(terminator.arguments[index] < function.values.size(),
                    "SSA noreturn argument out of range");
            require(sameType(*function.values[terminator.arguments[index]],
                             signature->parameters[index]),
                    "SSA noreturn argument type mismatch");
        }
    };
    for (const Function& function : program.functions) {
        for (const Block& block : function.blocks) {
            verify_noreturn(function, block.terminator);
            for (const Instruction& inst : block.instructions) {
                if (inst.opcode == Opcode::CallDirect || inst.opcode == Opcode::CallIndirect) {
                    const Type* signature = nullptr;
                    std::size_t first_argument = 0;
                    if (inst.opcode == Opcode::CallDirect) {
                        require(!inst.callee.empty(), "SSA direct call has no callee");
                        const auto found = functions.find(inst.callee);
                        require(found != functions.end(), "SSA call to unknown function");
                        signature = found->second->signature.get();
                        require(signature != nullptr && signature->kind == Type::Kind::Function,
                                "SSA direct call target is not a function");
                    } else {
                        require(inst.callee.empty(), "SSA indirect call has a callee name");
                        require(!inst.operands.empty(), "SSA indirect call has no callee value");
                        const Type& callee_type = *function.values[inst.operands.front()];
                        require((callee_type.kind == Type::Kind::Pointer && callee_type.pointee &&
                                 callee_type.pointee->kind == Type::Kind::Function) ||
                                    callee_type.kind == Type::Kind::Function,
                                "SSA indirect call callee is not a function pointer or function value");
                        signature = callee_type.kind == Type::Kind::Function
                                        ? &callee_type
                                        : callee_type.pointee.get();
                        first_argument = 1;
                    }
                    const bool indirect_result =
                        signature->result != nullptr &&
                        (signature->result->kind == Type::Kind::Aggregate ||
                         signature->result->kind == Type::Kind::FatRef);
                    if (indirect_result) {
                        require(inst.sret != kNoValue, "SSA indirect result has no sret");
                    } else {
                        require(inst.sret == kNoValue, "SSA scalar call has an sret");
                    }
                    if (inst.sret != kNoValue) {
                        require(inst.sret < function.values.size(), "SSA call sret out of range");
                        require(function.values[inst.sret] != nullptr, "SSA value has no type");
                        const Type& sret = *function.values[inst.sret];
                        require(sret.kind == Type::Kind::Pointer && sret.pointee != nullptr &&
                                    signature->result != nullptr &&
                                    sameType(*sret.pointee, *signature->result),
                                "SSA call sret type mismatch");
                    }
                    if (inst.environment != kNoValue) {
                        require(inst.environment < function.values.size(),
                                "SSA call environment out of range");
                    }
                    require(signature != nullptr && signature->result != nullptr,
                            "SSA call signature has no result");
                    require(inst.operands.size() - first_argument == signature->parameters.size(),
                            "SSA call arity mismatch for " + inst.callee);
                    for (std::size_t index = 0; index < signature->parameters.size(); ++index) {
                        require(sameType(*function.values[inst.operands[index + first_argument]],
                                         signature->parameters[index]),
                                "SSA call argument type mismatch");
                    }
                    if (!inst.results.empty()) {
                        require(
                            sameType(*function.values[inst.results.front()], *signature->result),
                            "SSA call result type mismatch");
                    } else {
                        require(signature->result->kind == Type::Kind::Unit ||
                                    signature->result->kind == Type::Kind::Never ||
                                    signature->result->kind == Type::Kind::Aggregate ||
                                    signature->result->kind == Type::Kind::FatRef,
                                "SSA call result missing");
                    }
                }
            }
        }
    }
}

std::vector<PhiPlacement> placePhis(const Function& function,
                                    const std::vector<Variable>& variables) {
    const CfgAnalysis cfg = analyzeCfg(function);
    std::vector<PhiPlacement> placements;
    for (const Variable& variable : variables) {
        std::vector<std::uint32_t> work;
        std::set<std::uint32_t> placed;
        for (const std::uint32_t definition : variable.definitions) {
            require(definition < function.blocks.size(),
                    "SSA variable definition block out of range");
            work.push_back(definition);
        }
        while (!work.empty()) {
            const std::uint32_t block = work.back();
            work.pop_back();
            for (const std::uint32_t frontier : cfg.dominance_frontier[block]) {
                if (placed.insert(frontier).second) {
                    placements.push_back(PhiPlacement{frontier, variable.name});
                    work.push_back(frontier);
                }
            }
        }
    }
    std::sort(placements.begin(), placements.end(), [](const auto& left, const auto& right) {
        return left.block != right.block ? left.block < right.block
                                         : left.variable < right.variable;
    });
    return placements;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>>
renameValues(Function& function, const std::vector<Variable>& variables) {
    constructSsa(function, variables);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> result;
    for (const Variable& variable : variables) {
        for (const std::uint32_t block : variable.definitions) {
            require(block < function.blocks.size(), "SSA rename definition block out of range");
            const auto explicit_definition = variable.definition_values.find(block);
            if (explicit_definition != variable.definition_values.end()) {
                result.emplace_back(block, explicit_definition->second);
                continue;
            }
            for (auto it = function.blocks[block].instructions.rbegin();
                 it != function.blocks[block].instructions.rend(); ++it) {
                if (!it->results.empty()) {
                    result.emplace_back(block, it->results.front());
                    break;
                }
            }
        }
    }
    verify(function);
    return result;
}

std::vector<ParallelCopy> destroyPhi(const std::string& destination, const std::string& source) {
    return destroyPhi(std::vector<std::pair<std::string, std::string>>{{destination, source}});
}

std::vector<ParallelCopy>
destroyPhi(const std::vector<std::pair<std::string, std::string>>& copies) {
    std::vector<ParallelCopy> result;
    std::vector<std::pair<std::string, std::string>> pending;
    std::set<std::string> seen_destinations;
    for (const auto& [destination, source] : copies) {
        require(seen_destinations.insert(destination).second,
                "SSA phi destruction has a duplicate destination");
        if (destination != source) {
            pending.emplace_back(destination, source);
        }
    }
    int temporary_index = 0;
    while (!pending.empty()) {
        std::set<std::string> destinations;
        for (const auto& copy : pending) {
            destinations.insert(copy.first);
        }
        std::size_t ready = pending.size();
        for (std::size_t index = 0; index < pending.size(); ++index) {
            if (!destinations.contains(pending[index].second)) {
                bool destinationNeeded = false;
                for (std::size_t other = 0; other < pending.size(); ++other) {
                    if (other != index && pending[other].second == pending[index].first) {
                        destinationNeeded = true;
                        break;
                    }
                }
                if (!destinationNeeded) {
                    ready = index;
                    break;
                }
            }
        }
        if (ready != pending.size()) {
            result.push_back(ParallelCopy{pending[ready].first, pending[ready].second, false});
            pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(ready));
            continue;
        }
        const std::string temporary = "$ssa_tmp" + std::to_string(temporary_index++);
        const std::string destination = pending.front().first;
        result.push_back(ParallelCopy{temporary, destination, true});
        for (auto& copy : pending) {
            if (copy.second == destination) {
                copy.second = temporary;
            }
        }
        result.push_back(ParallelCopy{pending.front().first, pending.front().second, false});
        pending.erase(pending.begin());
    }
    return result;
}

namespace {

TypePtr scalarFromSema(const sema::TypeKind kind) {
    switch (kind) {
    case sema::TypeKind::I8:
        return scalar(Type::Kind::I8);
    case sema::TypeKind::I16:
        return scalar(Type::Kind::I16);
    case sema::TypeKind::I32:
        return scalar(Type::Kind::I32);
    case sema::TypeKind::I64:
        return scalar(Type::Kind::I64);
    case sema::TypeKind::Isize:
        return scalar(Type::Kind::Isize);
    case sema::TypeKind::U8:
        return scalar(Type::Kind::U8);
    case sema::TypeKind::U16:
        return scalar(Type::Kind::U16);
    case sema::TypeKind::U32:
        return scalar(Type::Kind::U32);
    case sema::TypeKind::U64:
        return scalar(Type::Kind::U64);
    case sema::TypeKind::Usize:
        return scalar(Type::Kind::Usize);
    case sema::TypeKind::F32:
        return scalar(Type::Kind::F32);
    case sema::TypeKind::F64:
        return scalar(Type::Kind::F64);
    case sema::TypeKind::Bool:
        return scalar(Type::Kind::Bool);
    case sema::TypeKind::Unit:
        return scalar(Type::Kind::Unit);
    case sema::TypeKind::Never:
        return scalar(Type::Kind::Never);
    case sema::TypeKind::Error:
        break;
    }
    throw std::runtime_error("SSA-to-typed adapter cannot represent source type");
}

Opcode binaryOpcode(const sema::HirExpr::BinaryOp op, const Type& type) {
    switch (op) {
    case sema::HirExpr::BinaryOp::Add:
        return Opcode::IaddWrap;
    case sema::HirExpr::BinaryOp::Subtract:
        return Opcode::IsubWrap;
    case sema::HirExpr::BinaryOp::Multiply:
        return Opcode::ImulWrap;
    case sema::HirExpr::BinaryOp::Divide:
    case sema::HirExpr::BinaryOp::Remainder:
        return Opcode::CallDirect;
    case sema::HirExpr::BinaryOp::Equal:
        return type.kind == Type::Kind::Bool ? Opcode::BoolEq : Opcode::Icmp;
    case sema::HirExpr::BinaryOp::NotEqual:
        return type.kind == Type::Kind::Bool ? Opcode::BoolNe : Opcode::Icmp;
    case sema::HirExpr::BinaryOp::Less:
    case sema::HirExpr::BinaryOp::LessEqual:
    case sema::HirExpr::BinaryOp::Greater:
    case sema::HirExpr::BinaryOp::GreaterEqual:
        return Opcode::Icmp;
    case sema::HirExpr::BinaryOp::BitAnd:
        return Opcode::And;
    case sema::HirExpr::BinaryOp::BitOr:
        return Opcode::Or;
    case sema::HirExpr::BinaryOp::BitXor:
        return Opcode::Xor;
    case sema::HirExpr::BinaryOp::Shl:
        return Opcode::Shl;
    case sema::HirExpr::BinaryOp::Shr:
        return Opcode::Ashr;
    case sema::HirExpr::BinaryOp::LogicalAnd:
    case sema::HirExpr::BinaryOp::LogicalOr:
        return Opcode::IaddWrap;
    }
    return Opcode::IaddWrap;
}

Predicate intPredicate(const sema::HirExpr::BinaryOp op) {
    switch (op) {
    case sema::HirExpr::BinaryOp::Equal:
        return Predicate::Eq;
    case sema::HirExpr::BinaryOp::NotEqual:
        return Predicate::Ne;
    case sema::HirExpr::BinaryOp::Less:
        return Predicate::Slt;
    case sema::HirExpr::BinaryOp::LessEqual:
        return Predicate::Sle;
    case sema::HirExpr::BinaryOp::Greater:
        return Predicate::Sgt;
    case sema::HirExpr::BinaryOp::GreaterEqual:
        return Predicate::Sge;
    default:
        return Predicate::None;
    }
}

} // namespace

Program fromSsa(const langc::ssa::SsaProgram& program) {
    Program result;
    result.functions.reserve(program.functions.size());
    for (const langc::ssa::SsaFunction& source : program.functions) {
        Function function;
        function.name = source.name;
        function.is_extern = source.is_extern;
        function.is_c_abi = source.is_c_abi;
        function.is_unsafe = source.is_unsafe;
        function.is_declaration = source.is_declaration;
        function.link_name = source.link_name;
        std::vector<Type> parameter_types;
        function.parameters.reserve(source.parameters.size());
        for (std::size_t index = 0; index < source.parameters.size(); ++index) {
            const std::uint32_t value = source.parameters[index];
            if (value >= source.values.size()) {
                throw std::runtime_error("SSA source parameter value out of range");
            }
            function.parameters.push_back(Parameter{value, static_cast<std::uint32_t>(index)});
            parameter_types.push_back(*scalarFromSema(source.values[value]));
        }
        function.result = scalarFromSema(source.result);
        function.signature = function_type(std::move(parameter_types), *function.result);
        function.entry = source.entry;
        std::unordered_map<std::uint32_t, std::int64_t> constants;
        std::size_t split_blocks = 0;
        std::vector<std::uint32_t> block_map(source.blocks.size(), kNoValue);
        for (const langc::ssa::SsaBlock& source_block : source.blocks) {
            for (const langc::ssa::SsaInst& source_inst : source_block.instructions) {
                if ((source_inst.kind == langc::ssa::SsaInst::Kind::Cast &&
                     source_inst.cast_source != sema::TypeKind::Bool &&
                     source_inst.cast_target != sema::TypeKind::Bool &&
                     source_inst.cast_source != source_inst.cast_target &&
                     (source_inst.cast_source == sema::TypeKind::F32 ||
                      source_inst.cast_source == sema::TypeKind::F64 ||
                      source_inst.cast_target == sema::TypeKind::F32 ||
                      source_inst.cast_target == sema::TypeKind::F64)) ||
                    (source_inst.kind == langc::ssa::SsaInst::Kind::Binary &&
                     (source_inst.binary_op == sema::HirExpr::BinaryOp::Add ||
                      source_inst.binary_op == sema::HirExpr::BinaryOp::Subtract ||
                      source_inst.binary_op == sema::HirExpr::BinaryOp::Multiply ||
                      source_inst.binary_op == sema::HirExpr::BinaryOp::Divide ||
                      source_inst.binary_op == sema::HirExpr::BinaryOp::Remainder)) ||
                    (source_inst.kind == langc::ssa::SsaInst::Kind::Unary &&
                     source_inst.unary_op == sema::HirExpr::UnaryOp::Negate)) {
                    split_blocks += 2;
                }
            }
        }
        // M10b: typed aggregate types are built once per SsaAggregate and reused by every access.
        std::unordered_map<std::uint32_t, TypePtr> aggregate_types;
        const auto aggregate_type = [&](const std::uint32_t index) -> TypePtr {
            if (const auto found = aggregate_types.find(index); found != aggregate_types.end()) {
                return found->second;
            }
            std::vector<Type> fields;
            for (const langc::ssa::SsaField& field : source.aggregates[index].fields) {
                fields.push_back(*scalarFromSema(field.type));
            }
            TypePtr type = aggregate("ssa.aggregate." + std::to_string(index), std::move(fields));
            aggregate_types.emplace(index, type);
            return type;
        };
        const auto slot_type = [&](const langc::ssa::SsaSlot& slot) -> TypePtr {
            return slot.aggregate == langc::ssa::kNoValue ? scalarFromSema(slot.element)
                                                          : aggregate_type(slot.aggregate);
        };
        function.values.reserve(source.values.size());
        function.blocks.reserve(source.blocks.size() + split_blocks);
        for (const sema::TypeKind type : source.values) {
            function.values.push_back(scalarFromSema(type));
        }
        for (const langc::ssa::SsaBlock& source_block : source.blocks) {
            for (const langc::ssa::SsaInst& source_inst : source_block.instructions) {
                if (source_inst.kind != langc::ssa::SsaInst::Kind::Alloca) {
                    continue;
                }
                if (source_inst.slot >= source.slots.size()) {
                    throw std::runtime_error("SSA alloca slot out of range");
                }
                function.values[source_inst.dest] =
                    pointer(slot_type(source.slots[source_inst.slot]), true);
            }
        }
        function.blocks.resize(source.blocks.size());
        for (std::size_t index = 0; index < source.blocks.size(); ++index) {
            const langc::ssa::SsaBlock& source_block = source.blocks[index];
            Block& block = function.blocks[index];
            block.id = source_block.id;
            for (const langc::ssa::SsaPhi& source_phi : source_block.phis) {
                Phi phi;
                phi.dest = source_phi.dest;
                phi.type = scalarFromSema(source_phi.type);
                phi.incoming = source_phi.incoming;
                block.phis.push_back(std::move(phi));
            }
            Block* insertion = &block;
            for (const langc::ssa::SsaInst& source_inst : source_block.instructions) {
                Instruction inst;
                std::uint32_t split_success = kNoValue;
                const auto add_checked_guard = [&](GuardKind kind) {
                    const std::uint32_t valid = static_cast<std::uint32_t>(function.values.size());
                    function.values.push_back(scalar(Type::Kind::Bool));
                    inst.results = {source_inst.dest, valid};
                    const std::uint32_t guard_id =
                        static_cast<std::uint32_t>(function.guards.size());
                    const std::uint32_t success =
                        static_cast<std::uint32_t>(function.blocks.size());
                    const std::uint32_t trap = success + 1;
                    Block success_block;
                    success_block.id = success;
                    Block trap_block;
                    trap_block.id = trap;
                    trap_block.terminator.kind = TerminatorKind::Trap;
                    trap_block.terminator.trap_kind = kind;
                    function.blocks.push_back(std::move(success_block));
                    function.blocks.push_back(std::move(trap_block));
                    insertion->terminator.kind = TerminatorKind::CondBr;
                    insertion->terminator.condition = valid;
                    insertion->terminator.true_target = success;
                    insertion->terminator.false_target = trap;
                    function.guards.push_back(Guard{guard_id, kind, valid, insertion->id, success});
                    split_success = success;
                    return guard_id;
                };
                if (source_inst.dest != langc::ssa::kNoValue) {
                    inst.results = {source_inst.dest};
                }
                inst.type = source_inst.kind == langc::ssa::SsaInst::Kind::Cast
                                ? scalarFromSema(source_inst.cast_target)
                                : scalarFromSema(source_inst.type);
                if (source_inst.kind == langc::ssa::SsaInst::Kind::Cast &&
                    source_inst.cast_source == sema::TypeKind::Bool &&
                    source_inst.cast_target != sema::TypeKind::Bool) {
                    inst.type = scalar(Type::Kind::I32);
                }

                switch (source_inst.kind) {
                case langc::ssa::SsaInst::Kind::ConstInt:
                    inst.opcode = Opcode::Iconst;
                    inst.immediate =
                        static_cast<std::uint64_t>(static_cast<std::uint32_t>(source_inst.integer));
                    constants[source_inst.dest] = source_inst.integer;
                    break;
                case langc::ssa::SsaInst::Kind::ConstBool:
                    inst.opcode = Opcode::Bconst;
                    inst.immediate = source_inst.boolean ? 1U : 0U;
                    break;
                case langc::ssa::SsaInst::Kind::ConstFloat: {
                    inst.opcode = Opcode::Fconst;
                    const bool single = source_inst.type == sema::TypeKind::F32;
                    const std::uint64_t bits =
                        single ? std::bit_cast<std::uint32_t>(static_cast<float>(source_inst.floating))
                               : std::bit_cast<std::uint64_t>(source_inst.floating);
                    inst.immediate = bits;
                    break;
                }
                case langc::ssa::SsaInst::Kind::Unary:
                    if (source_inst.unary_op == sema::HirExpr::UnaryOp::Negate &&
                        (source_inst.type == sema::TypeKind::F32 ||
                         source_inst.type == sema::TypeKind::F64)) {
                        inst.opcode = Opcode::Fneg;
                        inst.operands = {source_inst.lhs};
                        break;
                    }
                    if (source_inst.unary_op == sema::HirExpr::UnaryOp::Negate &&
                        constants.contains(source_inst.lhs) &&
                        -constants[source_inst.lhs] >= std::numeric_limits<std::int32_t>::min() &&
                        -constants[source_inst.lhs] <= std::numeric_limits<std::int32_t>::max()) {
                        const std::int64_t folded = -constants[source_inst.lhs];
                        constants[source_inst.dest] = folded;
                        inst.opcode = Opcode::Iconst;
                        inst.immediate =
                            static_cast<std::uint64_t>(static_cast<std::uint32_t>(folded));
                        break;
                    }
                    if (source_inst.unary_op == sema::HirExpr::UnaryOp::Negate) {
                        inst.opcode = Opcode::InegChecked;
                        inst.effects = Effect::MayTrap;
                        inst.may_trap = true;
                        inst.operands = {source_inst.lhs};
                        inst.guard = add_checked_guard(GuardKind::Overflow);
                        break;
                    }
                    inst.opcode =
                        source_inst.type == sema::TypeKind::Bool ? Opcode::BoolNot : Opcode::Not;
                    inst.operands = {source_inst.lhs};
                    break;
                case langc::ssa::SsaInst::Kind::Binary: {
                    const TypePtr operand_type =
                        source_inst.lhs < source.values.size()
                            ? scalarFromSema(source.values[source_inst.lhs])
                            : scalar(Type::Kind::I32);
                    inst.opcode = binaryOpcode(source_inst.binary_op, *operand_type);
                    const bool operand_float = operand_type->kind == Type::Kind::F32 ||
                                               operand_type->kind == Type::Kind::F64;
                    if (operand_float) {
                        switch (source_inst.binary_op) {
                        case sema::HirExpr::BinaryOp::Add:
                            inst.opcode = Opcode::Fadd;
                            break;
                        case sema::HirExpr::BinaryOp::Subtract:
                            inst.opcode = Opcode::Fsub;
                            break;
                        case sema::HirExpr::BinaryOp::Multiply:
                            inst.opcode = Opcode::Fmul;
                            break;
                        case sema::HirExpr::BinaryOp::Divide:
                            inst.opcode = Opcode::Fdiv;
                            break;
                        default:
                            break;
                        }
                        if (inst.opcode == Opcode::Fadd || inst.opcode == Opcode::Fsub ||
                            inst.opcode == Opcode::Fmul || inst.opcode == Opcode::Fdiv) {
                            inst.operands = {source_inst.lhs, source_inst.rhs};
                            inst.predicate = Predicate::None;
                            break;
                        }
                        if (source_inst.binary_op == sema::HirExpr::BinaryOp::Equal ||
                            source_inst.binary_op == sema::HirExpr::BinaryOp::NotEqual ||
                            source_inst.binary_op == sema::HirExpr::BinaryOp::Less ||
                            source_inst.binary_op == sema::HirExpr::BinaryOp::LessEqual ||
                            source_inst.binary_op == sema::HirExpr::BinaryOp::Greater ||
                            source_inst.binary_op == sema::HirExpr::BinaryOp::GreaterEqual) {
                            inst.opcode = Opcode::Fcmp;
                            inst.predicate = source_inst.binary_op ==
                                                     sema::HirExpr::BinaryOp::Equal
                                                 ? Predicate::Oeq
                                             : source_inst.binary_op ==
                                                     sema::HirExpr::BinaryOp::NotEqual
                                                 ? Predicate::Une
                                             : source_inst.binary_op ==
                                                     sema::HirExpr::BinaryOp::Less
                                                 ? Predicate::Olt
                                             : source_inst.binary_op ==
                                                     sema::HirExpr::BinaryOp::LessEqual
                                                 ? Predicate::Ole
                                             : source_inst.binary_op ==
                                                     sema::HirExpr::BinaryOp::Greater
                                                 ? Predicate::Ogt
                                                 : Predicate::Oge;
                            inst.type = scalar(Type::Kind::Bool);
                            inst.operands = {source_inst.lhs, source_inst.rhs};
                            break;
                        }
                    }
                    if ((source_inst.binary_op == sema::HirExpr::BinaryOp::Add ||
                         source_inst.binary_op == sema::HirExpr::BinaryOp::Subtract ||
                         source_inst.binary_op == sema::HirExpr::BinaryOp::Multiply) &&
                        constants.contains(source_inst.lhs) &&
                        constants.contains(source_inst.rhs)) {
                        const std::int64_t left = constants[source_inst.lhs];
                        const std::int64_t right = constants[source_inst.rhs];
                        const std::int64_t folded =
                            source_inst.binary_op == sema::HirExpr::BinaryOp::Add ? left + right
                            : source_inst.binary_op == sema::HirExpr::BinaryOp::Subtract
                                ? left - right
                                : left * right;
                        if (folded >= std::numeric_limits<std::int32_t>::min() &&
                            folded <= std::numeric_limits<std::int32_t>::max()) {
                            constants[source_inst.dest] = folded;
                            inst.opcode = Opcode::Iconst;
                            inst.immediate =
                                static_cast<std::uint64_t>(static_cast<std::uint32_t>(folded));
                            break;
                        }
                    }
                    if (source_inst.binary_op == sema::HirExpr::BinaryOp::Add) {
                        inst.opcode = Opcode::IaddChecked;
                    } else if (source_inst.binary_op == sema::HirExpr::BinaryOp::Subtract) {
                        inst.opcode = Opcode::IsubChecked;
                    } else if (source_inst.binary_op == sema::HirExpr::BinaryOp::Multiply) {
                        inst.opcode = Opcode::ImulChecked;
                    } else if (source_inst.binary_op == sema::HirExpr::BinaryOp::Divide) {
                        inst.opcode = Opcode::SdivChecked;
                    } else if (source_inst.binary_op == sema::HirExpr::BinaryOp::Remainder) {
                        inst.opcode = Opcode::SremChecked;
                    }
                    if (inst.opcode == Opcode::IaddChecked || inst.opcode == Opcode::IsubChecked ||
                        inst.opcode == Opcode::ImulChecked || inst.opcode == Opcode::SdivChecked ||
                        inst.opcode == Opcode::SremChecked) {
                        inst.effects = Effect::MayTrap;
                        inst.may_trap = true;
                        GuardKind kind = GuardKind::Overflow;
                        if (inst.opcode == Opcode::SdivChecked ||
                            inst.opcode == Opcode::SremChecked) {
                            const bool overflow = constants.contains(source_inst.lhs) &&
                                                  constants.contains(source_inst.rhs) &&
                                                  constants[source_inst.lhs] ==
                                                      std::numeric_limits<std::int32_t>::min() &&
                                                  constants[source_inst.rhs] == -1;
                            kind =
                                overflow ? GuardKind::DivisionOverflow : GuardKind::DivisionByZero;
                        }
                        inst.guard = add_checked_guard(kind);
                    }
                    inst.operands = {source_inst.lhs, source_inst.rhs};
                    inst.predicate = intPredicate(source_inst.binary_op);
                    break;
                }
                case langc::ssa::SsaInst::Kind::Call:
                    inst.opcode = Opcode::CallDirect;
                    inst.callee = source_inst.callee;
                    inst.operands = source_inst.arguments;
                    inst.effects = Effect::ReadMemory | Effect::WriteMemory | Effect::MayTrap |
                                   Effect::UnknownExternal;
                    break;
                case langc::ssa::SsaInst::Kind::Alloca: {
                    const langc::ssa::SsaSlot& slot = source.slots[source_inst.slot];
                    inst.opcode = Opcode::StackAddr;
                    inst.allocation = slot.id;
                    inst.type = pointer(slot_type(slot), true);
                    inst.effects = Effect::None;
                    break;
                }
                case langc::ssa::SsaInst::Kind::Load:
                case langc::ssa::SsaInst::Kind::Store: {
                    const langc::ssa::SsaSlot& slot = source.slots[source_inst.slot];
                    std::uint32_t address = source_inst.address;
                    sema::TypeKind accessed = slot.element;
                    if (slot.aggregate != langc::ssa::kNoValue) {
                        const langc::ssa::SsaAggregate& layout = source.aggregates[slot.aggregate];
                        std::uint32_t field = langc::ssa::kNoValue;
                        for (std::uint32_t position = 0; position < layout.fields.size();
                             ++position) {
                            if (layout.fields[position].offset == source_inst.offset &&
                                layout.fields[position].byte_size == source_inst.width) {
                                field = position;
                                break;
                            }
                        }
                        if (field == langc::ssa::kNoValue) {
                            throw std::runtime_error("SSA memory access is not an exact field");
                        }
                        const TypePtr field_type = scalarFromSema(layout.fields[field].type);
                        const std::uint32_t projected =
                            static_cast<std::uint32_t>(function.values.size());
                        function.values.push_back(pointer(field_type, true));
                        Instruction project;
                        project.opcode = Opcode::FieldAddr;
                        project.results = {projected};
                        project.type = pointer(field_type, true);
                        project.operands = {source_inst.address};
                        project.field_index = field;
                        project.effects = Effect::None;
                        insertion->instructions.push_back(std::move(project));
                        address = projected;
                        accessed = layout.fields[field].type;
                    }
                    if (source_inst.kind == langc::ssa::SsaInst::Kind::Load) {
                        inst.opcode = Opcode::Load;
                        inst.type = scalarFromSema(accessed);
                        inst.effects = Effect::ReadMemory;
                        inst.operands = {address};
                    } else {
                        inst.opcode = Opcode::Store;
                        // The typed store rule compares the instruction type with the pointee.
                        inst.type = scalarFromSema(accessed);
                        inst.effects = Effect::WriteMemory;
                        inst.operands = {address, source_inst.lhs};
                    }
                    break;
                }
                case langc::ssa::SsaInst::Kind::Cast: {
                    const TypePtr source_type = scalarFromSema(source_inst.cast_source);
                    const TypePtr target_type = scalarFromSema(source_inst.cast_target);
                    const bool source_float = source_type->kind == Type::Kind::F32 ||
                                              source_type->kind == Type::Kind::F64;
                    const bool target_float = target_type->kind == Type::Kind::F32 ||
                                              target_type->kind == Type::Kind::F64;
                    const bool source_signed = source_type->kind == Type::Kind::I8 ||
                                               source_type->kind == Type::Kind::I16 ||
                                               source_type->kind == Type::Kind::I32 ||
                                               source_type->kind == Type::Kind::I64 ||
                                               source_type->kind == Type::Kind::Isize;
                    if (source_inst.cast_source == source_inst.cast_target) {
                        const std::uint32_t zero =
                            static_cast<std::uint32_t>(function.values.size());
                        function.values.push_back(source_type);
                        Instruction constant;
                        constant.results = {zero};
                        constant.type = source_type;
                        if (source_float) {
                            constant.opcode = Opcode::Fconst;
                            inst.opcode = Opcode::Fadd;
                            inst.operands = {source_inst.lhs, zero};
                        } else if (source_type->kind == Type::Kind::Bool) {
                            constant.opcode = Opcode::Bconst;
                            inst.opcode = Opcode::Select;
                            inst.operands = {source_inst.lhs, source_inst.lhs, zero};
                        } else {
                            constant.opcode = Opcode::Iconst;
                            inst.opcode = Opcode::IaddWrap;
                            inst.operands = {source_inst.lhs, zero};
                        }
                        block.instructions.push_back(std::move(constant));
                        break;
                    }
                    if (source_float && target_float) {
                        inst.opcode = source_type->kind == Type::Kind::F32 &&
                                              target_type->kind == Type::Kind::F64
                                          ? Opcode::Fpext
                                          : Opcode::Fptrunc;
                    } else if (source_float) {
                        inst.opcode = source_signed ? Opcode::FptosiChecked
                                                    : Opcode::FptouiChecked;
                        inst.effects = Effect::MayTrap;
                        inst.may_trap = true;
                        inst.guard = add_checked_guard(GuardKind::InvalidCast);
                    } else if (target_float) {
                        inst.opcode = source_signed ? Opcode::Sitofp : Opcode::Uitofp;
                    } else if (source_inst.cast_source == sema::TypeKind::Bool) {
                        inst.opcode = Opcode::Zext;
                        inst.operands = {source_inst.lhs};
                        inst.type = scalar(Type::Kind::I32);
                        function.values[source_inst.dest] = inst.type;
                    } else {
                        const auto source_width = integerWidth(*source_type);
                        const auto target_width = integerWidth(*target_type);
                        if (target_width > source_width) {
                            inst.opcode = source_signed ? Opcode::Sext : Opcode::Zext;
                        } else {
                            inst.opcode = Opcode::Trunc;
                        }
                    }
                    if (inst.opcode != Opcode::BoolEq) {
                        inst.operands = {source_inst.lhs};
                    }
                    break;
                }
                }
                if (inst.opcode == Opcode::CallDirect) {
                    inst.effects = inst.effects | Effect::MayTrap | Effect::UnknownExternal |
                                   Effect::ReadMemory | Effect::WriteMemory;
                    inst.may_trap = true;
                }
                insertion->instructions.push_back(std::move(inst));
                if (split_success != kNoValue) {
                    insertion = &function.blocks[split_success];
                }
            }
            Terminator terminator;
            switch (source_block.terminator.kind) {
            case langc::ssa::SsaTerminator::Kind::Return:
                terminator.kind = TerminatorKind::Ret;
                terminator.value =
                    source_block.terminator.has_value ? source_block.terminator.value : kNoValue;
                break;
            case langc::ssa::SsaTerminator::Kind::Jump:
                terminator.kind = TerminatorKind::Br;
                terminator.target = source_block.terminator.target;
                break;
            case langc::ssa::SsaTerminator::Kind::Branch:
                terminator.kind = TerminatorKind::CondBr;
                terminator.condition = source_block.terminator.condition;
                terminator.true_target = source_block.terminator.true_target;
                terminator.false_target = source_block.terminator.false_target;
                break;
            case langc::ssa::SsaTerminator::Kind::Unreachable:
                terminator.kind = TerminatorKind::Trap;
                terminator.trap_kind = GuardKind::None;
                break;
            case langc::ssa::SsaTerminator::Kind::None:
                terminator.kind = TerminatorKind::None;
                break;
            }
            insertion->terminator = std::move(terminator);
            if (source_block.id < block_map.size()) {
                block_map[source_block.id] = insertion->id;
            }
        }
        for (Block& final_block : function.blocks) {
            auto remap = [&](std::uint32_t value) {
                return value < block_map.size() && block_map[value] != kNoValue ? block_map[value]
                                                                                : value;
            };
            for (Phi& phi : final_block.phis) {
                for (auto& [predecessor, incoming] : phi.incoming) {
                    static_cast<void>(incoming);
                    predecessor = remap(predecessor);
                }
            }
        }
        if (source.is_extern) {
            result.externals.push_back(std::move(function));
        } else {
            result.functions.push_back(std::move(function));
        }
    }
    return result;
}

} // namespace langc::typed_ssa
