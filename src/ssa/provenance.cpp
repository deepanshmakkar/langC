#include "langc/ssa/provenance.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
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

bool addOverflow(std::int64_t left, std::int64_t right, std::int64_t& result) {
    return __builtin_add_overflow(left, right, &result);
}

bool endOf(std::int64_t start, std::uint64_t size, std::int64_t& end) {
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return false;
    }
    return !__builtin_add_overflow(start, static_cast<std::int64_t>(size), &end);
}

bool alignUp(std::int64_t value, std::int64_t align, std::int64_t& result) {
    if (align <= 0 || value < 0) {
        return false;
    }
    const std::int64_t remainder = value % align;
    if (remainder == 0) {
        result = value;
        return true;
    }
    return !__builtin_add_overflow(value, align - remainder, &result);
}

struct Root {
    enum class Kind : std::uint8_t { Allocation, Global, Symbolic };
    Kind kind = Kind::Symbolic;
    std::uint32_t id = 0;

    bool operator==(const Root& other) const {
        return kind == other.kind && id == other.id;
    }
};

struct Provenance {
    Root root;
    bool known = false;
    std::int64_t offset = 0;
};

struct AccessRange {
    Root root;
    bool known = false;
    std::int64_t offset = 0;
    std::uint64_t size = 0;
};

struct Key {
    Root root;
    std::int64_t offset = 0;
    std::uint64_t size = 0;

    bool operator==(const Key& other) const {
        return root == other.root && offset == other.offset && size == other.size;
    }
};

struct KeyHash {
    std::size_t operator()(const Key& key) const {
        std::size_t hash = static_cast<std::size_t>(key.root.kind) + 0x9e3779b9U;
        hash ^= static_cast<std::size_t>(key.root.id) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= static_cast<std::size_t>(key.offset) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= static_cast<std::size_t>(key.size) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        return hash;
    }
};

enum class CellState : std::uint8_t { NotWritten, Unknown, Definite };

struct Cell {
    CellState state = CellState::NotWritten;
    std::uint32_t variant = 0;
    TypePtr enum_type;
    bool has_origin = false;
    Key origin;
    // Set when contributing paths wrote different enum types to these bytes; such
    // a cell carries no type fact and must never be refined by a tag guard.
    bool type_conflict = false;

    bool operator==(const Cell& other) const {
        if (state != other.state) {
            return false;
        }
        if (type_conflict != other.type_conflict) {
            return false;
        }
        if (state != CellState::Definite) {
            if (enum_type == nullptr || other.enum_type == nullptr) {
                return enum_type == other.enum_type;
            }
            return sameType(*enum_type, *other.enum_type);
        }
        return variant == other.variant && enum_type && other.enum_type &&
               sameType(*enum_type, *other.enum_type) && has_origin == other.has_origin &&
               (!has_origin || origin == other.origin);
    }
};

using State = std::unordered_map<Key, Cell, KeyHash>;

Cell unknownCell(TypePtr type = nullptr) {
    return Cell{CellState::Unknown, 0, std::move(type), false, Key{}, false};
}

// An unknown cell keeps the written enum type only when every contributing
// branch agrees on it; a type-less unknown is never refined by a tag guard.
TypePtr joinedType(const Cell& left, const Cell& right) {
    if (left.enum_type && right.enum_type && sameType(*left.enum_type, *right.enum_type)) {
        return left.enum_type;
    }
    if (left.enum_type && right.state == CellState::NotWritten) {
        return left.enum_type;
    }
    if (right.enum_type && left.state == CellState::NotWritten) {
        return right.enum_type;
    }
    return nullptr;
}

Cell joinedCell(const Cell& left, const Cell& right) {
    Cell result = unknownCell(joinedType(left, right));
    if ((left.enum_type && right.enum_type && !sameType(*left.enum_type, *right.enum_type)) ||
        left.type_conflict || right.type_conflict) {
        result.type_conflict = true;
    }
    return result;
}

Cell definiteCell(std::uint32_t variant, TypePtr type, Key origin) {
    Cell cell{CellState::Definite, variant, std::move(type), false, Key{}};
    cell.has_origin = true;
    cell.origin = origin;
    return cell;
}

class Prover {
  public:
    explicit Prover(const Function& function) : function_(function) {
        for (const Parameter& parameter : function.parameters) {
            parameters_.insert(parameter.value);
        }
        for (const Block& block : function.blocks) {
            for (const Instruction& inst : block.instructions) {
                for (const std::uint32_t result : inst.results) {
                    definitions_[result] = &inst;
                }
            }
        }
    }

    [[nodiscard]] const Instruction* definition(std::uint32_t value) const {
        const auto found = definitions_.find(value);
        return found == definitions_.end() ? nullptr : found->second;
    }

    [[nodiscard]] const Type* typeOf(std::uint32_t value) const {
        return value < function_.values.size() ? function_.values[value].get() : nullptr;
    }

    [[nodiscard]] const Type* pointeeOf(std::uint32_t value) const {
        const Type* type = typeOf(value);
        return type != nullptr && type->pointee ? type->pointee.get() : nullptr;
    }

    [[nodiscard]] std::optional<std::uint64_t> constantOf(std::uint32_t value) const {
        const Instruction* inst = definition(value);
        if (inst == nullptr || inst->opcode != Opcode::Iconst) {
            return std::nullopt;
        }
        return inst->immediate;
    }

    Provenance get(std::uint32_t value) {
        const auto cached = memo_.find(value);
        if (cached != memo_.end()) {
            return cached->second;
        }
        if (!visiting_.insert(value).second) {
            fail("SSA pointer provenance cycle");
        }
        Provenance result = compute(value);
        visiting_.erase(value);
        memo_[value] = result;
        return result;
    }

    [[nodiscard]] bool isParameter(std::uint32_t value) const {
        return parameters_.count(value) != 0;
    }

  private:
    Provenance compute(std::uint32_t value) {
        if (isParameter(value)) {
            return Provenance{Root{Root::Kind::Symbolic, value}, true, 0};
        }
        const Instruction* inst = definition(value);
        if (inst == nullptr) {
            return Provenance{Root{Root::Kind::Symbolic, value}, false, 0};
        }
        const auto symbolic = [&]() {
            return Provenance{Root{Root::Kind::Symbolic, value}, false, 0};
        };
        switch (inst->opcode) {
        case Opcode::StackAddr:
            return Provenance{Root{Root::Kind::Allocation, inst->allocation}, true, 0};
        case Opcode::GlobalAddr:
            return Provenance{
                Root{Root::Kind::Global, inst->operands.empty() ? 0 : inst->operands[0]}, true, 0};
        case Opcode::RefToRaw:
        case Opcode::PtrQualify:
            return inst->operands.empty() ? symbolic() : get(inst->operands[0]);
        case Opcode::PtrReinterpretUnsafe: {
            Provenance base = inst->operands.empty() ? symbolic() : get(inst->operands[0]);
            base.known = false;
            base.offset = 0;
            return base;
        }
        case Opcode::PtrOffsetUnsafe: {
            if (inst->operands.size() != 2) {
                return symbolic();
            }
            Provenance base = get(inst->operands[0]);
            const std::optional<std::uint64_t> delta = constantOf(inst->operands[1]);
            if (!delta || !inst->type || !inst->type->pointee) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            const Type* delta_type = typeOf(inst->operands[1]);
            std::int64_t delta_signed = 0;
            if (delta_type == nullptr || extendSigned(*delta, *delta_type, delta_signed)) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            const Layout pointee = layoutOf(*inst->type->pointee);
            if (!pointee.known || !base.known) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            std::int64_t scaled = 0;
            std::int64_t next = 0;
            if (__builtin_mul_overflow(delta_signed, pointee.size, &scaled) ||
                addOverflow(base.offset, scaled, next)) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            base.offset = next;
            return base;
        }
        case Opcode::FieldAddr: {
            Provenance base = inst->operands.empty() ? symbolic() : get(inst->operands[0]);
            const Type* aggregate_type =
                inst->operands.empty() ? nullptr : pointeeOf(inst->operands[0]);
            if (!base.known || aggregate_type == nullptr ||
                aggregate_type->kind != Type::Kind::Aggregate ||
                inst->field_index >= aggregate_type->fields.size()) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            const Layout type_layout = layoutOf(*aggregate_type);
            if (!type_layout.known || inst->field_index >= type_layout.field_offsets.size()) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            std::int64_t next = 0;
            if (addOverflow(base.offset, type_layout.field_offsets[inst->field_index], next)) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            base.offset = next;
            return base;
        }
        case Opcode::ElementAddr: {
            Provenance base = inst->operands.empty() ? symbolic() : get(inst->operands[0]);
            const Type* element_type = pointeeOf(inst->operands[0]);
            const std::optional<std::uint64_t> index =
                inst->operands.size() == 2 ? constantOf(inst->operands[1]) : std::nullopt;
            if (!index || !base.known || element_type == nullptr ||
                *index > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            const Layout element = layoutOf(*element_type);
            if (!element.known) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            std::int64_t scaled = 0;
            std::int64_t next = 0;
            if (__builtin_mul_overflow(static_cast<std::int64_t>(*index), element.size, &scaled) ||
                addOverflow(base.offset, scaled, next)) {
                base.known = false;
                base.offset = 0;
                return base;
            }
            base.offset = next;
            return base;
        }
        default:
            return symbolic();
        }
    }

    static bool extendSigned(std::uint64_t immediate, const Type& type, std::int64_t& result) {
        unsigned bits = 64;
        switch (type.kind) {
        case Type::Kind::U8:
            bits = 8;
            break;
        case Type::Kind::I32:
        case Type::Kind::U32:
        case Type::Kind::Char:
            bits = 32;
            break;
        default:
            bits = 64;
            break;
        }
        if (bits < 64) {
            const std::uint64_t mask = (std::uint64_t{1} << bits) - 1;
            std::uint64_t value = immediate & mask;
            if (type.kind == Type::Kind::I32 && (value & (std::uint64_t{1} << (bits - 1))) != 0) {
                value |= ~mask;
            }
            result = static_cast<std::int64_t>(value);
            return false;
        }
        result = static_cast<std::int64_t>(immediate);
        return false;
    }

    const Function& function_;
    std::unordered_set<std::uint32_t> parameters_;
    std::unordered_map<std::uint32_t, const Instruction*> definitions_;
    std::unordered_map<std::uint32_t, Provenance> memo_;
    std::unordered_set<std::uint32_t> visiting_;
};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
AccessRange rangeOf(Prover& prover, std::uint32_t value, std::uint64_t size) {
    const Provenance provenance = prover.get(value);
    return AccessRange{provenance.root, provenance.known, provenance.offset, size};
}

struct Writes {
    bool whole = false;
    bool dynamic_count = false;
    bool has_dynamic_root = false;
    Root dynamic_root;
    std::vector<AccessRange> ranges;
    std::vector<AccessRange> reads;
};

Writes writesOf(const Instruction& inst, Prover& prover) {
    Writes writes;
    const auto sizeOf = [](const Type* type, bool& known) {
        if (type == nullptr) {
            known = false;
            return std::uint64_t{0};
        }
        const Layout layout = layoutOf(*type);
        known = layout.known;
        return layout.known ? static_cast<std::uint64_t>(layout.size) : 0;
    };
    switch (inst.opcode) {
    case Opcode::Store:
    case Opcode::AggregateMake:
    case Opcode::EnumMake: {
        bool known = false;
        const std::uint64_t size =
            sizeOf(inst.operands.empty() ? nullptr : prover.pointeeOf(inst.operands[0]), known);
        if (!known) {
            writes.ranges.push_back(AccessRange{Root{Root::Kind::Symbolic, 0}, false, 0, 0});
            break;
        }
        writes.ranges.push_back(rangeOf(prover, inst.operands[0], size));
        break;
    }
    case Opcode::AggregateCopy:
    case Opcode::AggregateMove: {
        bool known = false;
        const std::uint64_t size =
            sizeOf(inst.operands.empty() ? nullptr : prover.pointeeOf(inst.operands[0]), known);
        if (!known) {
            writes.ranges.push_back(AccessRange{Root{Root::Kind::Symbolic, 0}, false, 0, 0});
            break;
        }
        writes.ranges.push_back(rangeOf(prover, inst.operands[0], size));
        writes.reads.push_back(rangeOf(prover, inst.operands[1], size));
        break;
    }
    case Opcode::InsertValue: {
        if (inst.operands.empty()) {
            writes.ranges.push_back(AccessRange{Root{Root::Kind::Symbolic, 0}, false, 0, 0});
            break;
        }
        const Provenance base = prover.get(inst.operands[0]);
        const Type* aggregate_type = prover.pointeeOf(inst.operands[0]);
        if (!base.known || aggregate_type == nullptr ||
            aggregate_type->kind != Type::Kind::Aggregate ||
            inst.field_index >= aggregate_type->fields.size()) {
            writes.ranges.push_back(AccessRange{base.root, false, 0, 0});
            break;
        }
        const Layout aggregate_layout = layoutOf(*aggregate_type);
        bool known = aggregate_layout.known;
        const std::uint64_t field_size = sizeOf(&aggregate_type->fields[inst.field_index], known);
        if (!known || inst.field_index >= aggregate_layout.field_offsets.size()) {
            writes.ranges.push_back(AccessRange{base.root, false, 0, 0});
            break;
        }
        std::int64_t offset = 0;
        if (addOverflow(base.offset, aggregate_layout.field_offsets[inst.field_index], offset)) {
            writes.ranges.push_back(AccessRange{base.root, false, 0, 0});
            break;
        }
        writes.ranges.push_back(AccessRange{base.root, true, offset, field_size});
        break;
    }
    case Opcode::FatrefStore:
        writes.ranges.push_back(rangeOf(prover, inst.operands[0], 16));
        break;
    case Opcode::Memcpy:
    case Opcode::Memmove:
    case Opcode::Memset: {
        const std::optional<std::uint64_t> count =
            inst.operands.size() >= 3 ? prover.constantOf(inst.operands[2]) : std::nullopt;
        if (!count) {
            writes.dynamic_count = true;
            if (!inst.operands.empty()) {
                writes.dynamic_root = prover.get(inst.operands[0]).root;
                writes.has_dynamic_root = true;
            }
            break;
        }
        writes.ranges.push_back(rangeOf(prover, inst.operands[0], *count));
        if (inst.opcode != Opcode::Memset) {
            writes.reads.push_back(rangeOf(prover, inst.operands[1], *count));
        }
        break;
    }
    case Opcode::CallDirect:
    case Opcode::CallIndirect:
        writes.whole = hasEffect(inst.effects, Effect::WriteMemory);
        break;
    default:
        if (hasEffect(inst.effects, Effect::WriteMemory)) {
            writes.whole = true;
        }
        break;
    }
    return writes;
}

bool overlaps(const Key& key, const AccessRange& range) {
    if (!range.known) {
        return true;
    }
    if (range.size == 0) {
        return false;
    }
    if (key.root == range.root) {
        std::int64_t key_end = 0;
        std::int64_t range_end = 0;
        if (!endOf(key.offset, key.size, key_end) || !endOf(range.offset, range.size, range_end)) {
            return true;
        }
        return key.offset < range_end && range.offset < key_end;
    }
    if (range.root.kind == Root::Kind::Symbolic) {
        return true;
    }
    return key.root.kind == Root::Kind::Symbolic;
}

void kill(State& state, const AccessRange& range, const std::vector<Key>& keys) {
    for (const Key& key : keys) {
        if (overlaps(key, range)) {
            state[key] = unknownCell();
        }
    }
}

Cell lookup(const State& state, const Key& key) {
    const auto found = state.find(key);
    return found == state.end() ? Cell{} : found->second;
}

void apply(State& state, const Instruction& inst, Prover& prover, const std::vector<Key>& keys) {
    const State before = state;
    const Writes writes = writesOf(inst, prover);
    if (writes.whole) {
        for (const Key& key : keys) {
            state[key] = unknownCell();
        }
        return;
    }
    if (writes.dynamic_count) {
        for (const Key& key : keys) {
            if (!writes.has_dynamic_root || writes.dynamic_root.kind == Root::Kind::Symbolic ||
                key.root.kind == Root::Kind::Symbolic || key.root == writes.dynamic_root) {
                state[key] = unknownCell();
            }
        }
        return;
    }
    for (const AccessRange& range : writes.ranges) {
        kill(state, range, keys);
    }
    if (inst.opcode == Opcode::EnumMake && !inst.operands.empty()) {
        const Type* enum_type = prover.pointeeOf(inst.operands[0]);
        const Provenance provenance = prover.get(inst.operands[0]);
        if (enum_type != nullptr && enum_type->is_enum && provenance.known) {
            const Layout layout = layoutOf(*enum_type);
            if (layout.known && layout.size > 0) {
                const Key key{provenance.root, provenance.offset,
                              static_cast<std::uint64_t>(layout.size)};
                state[key] = definiteCell(inst.variant, std::make_shared<Type>(*enum_type), key);
            }
        }
    }
    if (inst.opcode == Opcode::AggregateCopy || inst.opcode == Opcode::AggregateMove) {
        if (inst.operands.size() < 2) {
            return;
        }
        const Type* destination_type = prover.pointeeOf(inst.operands[0]);
        const Provenance destination = prover.get(inst.operands[0]);
        const Provenance source = prover.get(inst.operands[1]);
        if (destination_type == nullptr || !destination_type->is_enum || !destination.known ||
            !source.known) {
            return;
        }
        const Layout layout = layoutOf(*destination_type);
        if (!layout.known || layout.size <= 0) {
            return;
        }
        const std::uint64_t size = static_cast<std::uint64_t>(layout.size);
        for (const Key& key : keys) {
            if (!(key.root == source.root) || key.size != size || key.offset < source.offset) {
                continue;
            }
            std::int64_t key_end = 0;
            std::int64_t source_end = 0;
            if (!endOf(key.offset, key.size, key_end) || !endOf(source.offset, size, source_end) ||
                key_end > source_end) {
                continue;
            }
            const Cell cell = lookup(before, key);
            if (cell.state != CellState::Definite || !cell.enum_type ||
                !sameType(*cell.enum_type, *destination_type)) {
                continue;
            }
            std::int64_t shifted = 0;
            if (addOverflow(destination.offset, key.offset - source.offset, shifted)) {
                continue;
            }
            // The move invalidates the source bytes (the kill above) but not the
            // source's old variant fact; the destination is a fresh key with an
            // origin link, so a later guard on the source cannot prove the copy.
            Cell moved = cell;
            if (!moved.has_origin) {
                moved.has_origin = true;
                moved.origin = key;
            }
            state[Key{destination.root, shifted, size}] = moved;
        }
    }
}

State joinStates(const State& left, const State& right, const std::vector<Key>& keys) {
    State result;
    for (const Key& key : keys) {
        const Cell a = lookup(left, key);
        const Cell b = lookup(right, key);
        if (a.state == CellState::NotWritten && b.state == CellState::NotWritten) {
            continue;
        }
        if (a.state == CellState::Definite && b.state == CellState::Definite && a == b) {
            result[key] = a;
            continue;
        }
        result[key] = joinedCell(a, b);
    }
    return result;
}

struct TagGuard {
    bool valid = false;
    std::uint32_t variant = 0;
    std::uint32_t tag_operand = 0;
    const Type* enum_type = nullptr;
    std::uint32_t guard_block = 0;
    std::uint32_t read_block = 0;
    std::size_t read_index = 0;
    std::size_t compare_index = 0;
};

TagGuard tagGuardOf(const Function& function, const Prover& prover, const Block& guard_block) {
    TagGuard result;
    result.guard_block = guard_block.id;
    if (guard_block.terminator.kind != TerminatorKind::CondBr) {
        return result;
    }
    const Instruction* compare = prover.definition(guard_block.terminator.condition);
    if (compare == nullptr || compare->results.empty() ||
        compare->results[0] != guard_block.terminator.condition ||
        !((compare->opcode == Opcode::Icmp && compare->predicate == Predicate::Eq) ||
          compare->opcode == Opcode::BoolEq) ||
        compare->operands.size() != 2) {
        return result;
    }
    const Instruction* tag = nullptr;
    const Instruction* constant = nullptr;
    for (const std::uint32_t operand : compare->operands) {
        const Instruction* definition = prover.definition(operand);
        if (definition != nullptr && definition->opcode == Opcode::EnumTag) {
            if (tag != nullptr) {
                return result;
            }
            tag = definition;
        } else if (definition != nullptr && definition->opcode == Opcode::Iconst) {
            if (constant != nullptr) {
                return result;
            }
            constant = definition;
        }
    }
    if (tag == nullptr || constant == nullptr || tag->operands.size() != 1) {
        return result;
    }
    const Type* tag_type = prover.pointeeOf(tag->operands[0]);
    if (tag_type == nullptr || !tag_type->is_enum ||
        constant->immediate > std::numeric_limits<std::uint32_t>::max()) {
        return result;
    }
    std::size_t compare_index = 0;
    bool compare_found = false;
    for (std::size_t index = 0; index < guard_block.instructions.size(); ++index) {
        if (&guard_block.instructions[index] == compare) {
            compare_index = index;
            compare_found = true;
            break;
        }
    }
    if (!compare_found) {
        return result;
    }
    for (const Block& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            if (&block.instructions[index] == tag) {
                result.read_block = block.id;
                result.read_index = index;
                result.compare_index = compare_index;
                result.variant = static_cast<std::uint32_t>(constant->immediate);
                result.tag_operand = tag->operands[0];
                result.enum_type = tag_type;
                result.valid = true;
                return result;
            }
        }
    }
    return result;
}

bool keyOf(Prover& prover, std::uint32_t value, const Type& enum_type, Key& key) {
    const Provenance provenance = prover.get(value);
    const Layout layout = layoutOf(enum_type);
    if (!provenance.known || !layout.known || layout.size <= 0) {
        return false;
    }
    key = Key{provenance.root, provenance.offset, static_cast<std::uint64_t>(layout.size)};
    return true;
}

void collectKeys(const Function& function, Prover& prover, std::vector<Key>& keys,
                 std::unordered_set<Key, KeyHash>& seen) {
    const auto add = [&](std::uint32_t value, const Type& enum_type) {
        Key key;
        if (keyOf(prover, value, enum_type, key) && seen.insert(key).second) {
            keys.push_back(key);
        }
    };
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if ((inst.opcode == Opcode::EnumMake || inst.opcode == Opcode::EnumTag ||
                 inst.opcode == Opcode::EnumPayload) &&
                !inst.operands.empty()) {
                const Type* type = prover.pointeeOf(inst.operands[0]);
                if (type != nullptr && type->is_enum) {
                    add(inst.operands[0], *type);
                }
            }
            if ((inst.opcode == Opcode::AggregateCopy || inst.opcode == Opcode::AggregateMove) &&
                inst.operands.size() >= 2) {
                for (std::size_t index = 0; index < 2; ++index) {
                    const Type* type = prover.pointeeOf(inst.operands[index]);
                    if (type != nullptr && type->is_enum) {
                        add(inst.operands[index], *type);
                    }
                }
            }
        }
    }
}

bool dominatesBlock(const CfgAnalysis& cfg, std::uint32_t dominator, std::uint32_t block) {
    return block < cfg.dominators.size() && dominator < cfg.dominators[block].size() &&
           cfg.dominators[block][dominator] != 0;
}

bool scanClean(const Function& function, const CfgAnalysis& cfg, Prover& prover,
               const TagGuard& guard, const Key& key) {
    std::vector<bool> forward(function.blocks.size(), false);
    std::vector<bool> backward(function.blocks.size(), false);
    std::queue<std::uint32_t> work;
    for (const std::uint32_t successor : cfg.successors[guard.read_block]) {
        if (successor != guard.read_block && !forward[successor]) {
            forward[successor] = true;
            work.push(successor);
        }
    }
    while (!work.empty()) {
        const std::uint32_t block = work.front();
        work.pop();
        for (const std::uint32_t successor : cfg.successors[block]) {
            if (successor != guard.read_block && !forward[successor]) {
                forward[successor] = true;
                work.push(successor);
            }
        }
    }
    backward[guard.guard_block] = true;
    work.push(guard.guard_block);
    while (!work.empty()) {
        const std::uint32_t block = work.front();
        work.pop();
        for (const std::uint32_t predecessor : cfg.predecessors[block]) {
            if (predecessor != guard.read_block && !backward[predecessor]) {
                backward[predecessor] = true;
                work.push(predecessor);
            }
        }
    }
    const auto dirty = [&](const Instruction& inst) {
        const Writes writes = writesOf(inst, prover);
        if (writes.whole) {
            return true;
        }
        if (writes.dynamic_count &&
            (!writes.has_dynamic_root || writes.dynamic_root.kind == Root::Kind::Symbolic ||
             key.root.kind == Root::Kind::Symbolic || key.root == writes.dynamic_root)) {
            return true;
        }
        for (const AccessRange& range : writes.ranges) {
            if (range.known) {
                if (range.size != 0 && overlaps(key, range)) {
                    return true;
                }
            } else if (range.root.kind == Root::Kind::Symbolic || range.root == key.root ||
                       key.root.kind == Root::Kind::Symbolic) {
                return true;
            }
        }
        return false;
    };
    for (std::uint32_t block = 0; block < function.blocks.size(); ++block) {
        const bool read_block = block == guard.read_block;
        if (!read_block && !(forward[block] && backward[block])) {
            continue;
        }
        const Block& current = function.blocks[block];
        for (std::size_t index = 0; index < current.instructions.size(); ++index) {
            if (read_block && index <= guard.read_index) {
                continue;
            }
            if (dirty(current.instructions[index])) {
                return false;
            }
        }
    }
    return true;
}

bool tagReadBeforeGuard(const CfgAnalysis& cfg, const TagGuard& guard, std::uint32_t guard_block) {
    if (guard.read_block == guard_block) {
        return guard.read_index < guard.compare_index;
    }
    return dominatesBlock(cfg, guard.read_block, guard_block);
}

State applyBlock(const Block& block, const State& input, Prover& prover,
                 const std::vector<Key>& keys) {
    State state = input;
    for (const Instruction& inst : block.instructions) {
        apply(state, inst, prover, keys);
    }
    return state;
}

} // namespace

Layout layoutOf(const Type& type) {
    Layout layout;
    layout.known = true;
    layout.align = 1;
    layout.size = 0;
    switch (type.kind) {
    case Type::Kind::I8:
    case Type::Kind::U8:
    case Type::Kind::Bool:
        layout.size = 1;
        layout.align = 1;
        return layout;
    case Type::Kind::I16:
    case Type::Kind::U16:
        layout.size = 2;
        layout.align = 2;
        return layout;
    case Type::Kind::I32:
    case Type::Kind::U32:
    case Type::Kind::F32:
    case Type::Kind::Char:
        layout.size = 4;
        layout.align = 4;
        return layout;
    case Type::Kind::I64:
    case Type::Kind::Isize:
    case Type::Kind::U64:
    case Type::Kind::Usize:
    case Type::Kind::F64:
    case Type::Kind::Pointer:
    case Type::Kind::Function:
        layout.size = 8;
        layout.align = 8;
        return layout;
    case Type::Kind::FatRef:
        layout.size = 16;
        layout.align = 8;
        return layout;
    case Type::Kind::Unit:
    case Type::Kind::Never:
        layout.size = 0;
        layout.align = 1;
        return layout;
    case Type::Kind::Aggregate:
        break;
    }
    if (!type.is_enum) {
        std::int64_t offset = 0;
        std::int64_t align = 1;
        for (const Type& field : type.fields) {
            const Layout field_layout = layoutOf(field);
            if (!field_layout.known) {
                layout.known = false;
                return layout;
            }
            std::int64_t aligned = offset;
            if (!alignUp(offset, field_layout.align, aligned)) {
                layout.known = false;
                return layout;
            }
            std::int64_t end = 0;
            if (addOverflow(aligned, field_layout.size, end)) {
                layout.known = false;
                return layout;
            }
            layout.field_offsets.push_back(aligned);
            offset = end;
            align = std::max(align, field_layout.align);
        }
        std::int64_t size = offset;
        if (!alignUp(offset, align, size)) {
            layout.known = false;
            return layout;
        }
        layout.size = size;
        layout.align = align;
        return layout;
    }
    std::int64_t max_payload = 0;
    std::int64_t max_align = 1;
    for (const Type& variant : type.fields) {
        if (variant.kind == Type::Kind::Unit) {
            continue;
        }
        const Layout variant_layout = layoutOf(variant);
        if (!variant_layout.known) {
            layout.known = false;
            return layout;
        }
        max_payload = std::max(max_payload, variant_layout.size);
        max_align = std::max(max_align, variant_layout.align);
    }
    std::int64_t payload_offset = 0;
    if (!alignUp(4, max_align, payload_offset)) {
        layout.known = false;
        return layout;
    }
    const std::int64_t enum_align = std::max<std::int64_t>(4, max_align);
    std::int64_t unaligned_size = 0;
    std::int64_t size = 0;
    if (addOverflow(payload_offset, max_payload, unaligned_size) ||
        !alignUp(unaligned_size, enum_align, size)) {
        layout.known = false;
        return layout;
    }
    layout.size = size;
    layout.align = enum_align;
    layout.field_offsets.assign(type.fields.size(), payload_offset);
    return layout;
}

bool disjointRanges(const AccessRange& destination, const AccessRange& source) {
    if (!destination.known || !source.known || destination.size == 0 || source.size == 0) {
        return false;
    }
    if (destination.root == source.root) {
        std::int64_t destination_end = 0;
        std::int64_t source_end = 0;
        return endOf(destination.offset, destination.size, destination_end) &&
               endOf(source.offset, source.size, source_end) &&
               (destination_end <= source.offset || source_end <= destination.offset);
    }
    return destination.root.kind != Root::Kind::Symbolic &&
           source.root.kind != Root::Kind::Symbolic;
}

const FatCarrier* carrierById(const Function& function, std::uint32_t id) {
    for (const FatCarrier& carrier : function.fat_carriers) {
        if (carrier.id == id) {
            return &carrier;
        }
    }
    return nullptr;
}

void descriptorKey(Prover& prover, std::uint32_t pointer, const char* what, Key& key) {
    const Provenance provenance = prover.get(pointer);
    if (!provenance.known) {
        fail(std::string("SSA ") + what + " requires a known, aligned descriptor slot");
    }
    // Defensive: every typed FatRef field is already 8-aligned by layoutOf, but
    // pooled/union storage may not be; a misaligned slot must never be trusted.
    if (provenance.offset % 8 != 0) {
        fail(std::string("SSA ") + what + " requires an 8-byte aligned descriptor slot");
    }
    key = Key{provenance.root, provenance.offset, 16};
}

void verifyDescriptors(const Function& function, const CfgAnalysis& cfg, Prover& prover) {
    const std::size_t block_count = function.blocks.size();
    using DescriptorState = std::unordered_map<Key, std::uint32_t, KeyHash>;
    std::vector<DescriptorState> in(block_count);
    std::vector<DescriptorState> out(block_count);

    const auto transfer = [&](const Instruction& inst, DescriptorState& state) {
        if (inst.opcode == Opcode::FatrefStore) {
            if (inst.operands.empty()) {
                return;
            }
            Key key;
            descriptorKey(prover, inst.operands[0], "fatref.store", key);
            const FatCarrier* carrier = carrierById(function, inst.carrier);
            if (carrier == nullptr) {
                fail("SSA fatref.store malformed");
            }
            // An explicit transfer must name the fresh destination carrier (03:124).
            // Copy mode leaves the source slot live; move mode transfers identity
            // and invalidates every slot that recorded the source carrier.
            if (inst.copy_transfer || inst.source_carrier != kNoValue ||
                inst.destination_carrier != kNoValue) {
                if (inst.source_carrier == kNoValue || inst.destination_carrier == kNoValue ||
                    inst.destination_carrier != inst.carrier) {
                    fail("SSA fatref.store transfer metadata is malformed");
                }
                if (!inst.copy_transfer) {
                    for (auto it = state.begin(); it != state.end();) {
                        if (it->second == inst.source_carrier) {
                            it = state.erase(it);
                        } else {
                            ++it;
                        }
                    }
                }
            }
            if (key.root.kind == Root::Kind::Symbolic) {
                state.clear();
            } else {
                for (auto it = state.begin(); it != state.end();) {
                    if (overlaps(it->first, AccessRange{key.root, true, key.offset, 16})) {
                        it = state.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            state[key] = carrier->id;
            return;
        }
        const Writes writes = writesOf(inst, prover);
        if (writes.whole || writes.dynamic_count) {
            state.clear();
            return;
        }
        for (const AccessRange& range : writes.ranges) {
            for (auto it = state.begin(); it != state.end();) {
                if (overlaps(it->first, range)) {
                    it = state.erase(it);
                } else {
                    ++it;
                }
            }
        }
    };

    bool changed = true;
    std::size_t rounds = 0;
    while (changed) {
        changed = false;
        if (++rounds > 10000) {
            fail("SSA descriptor dataflow does not converge");
        }
        for (const Block& block : function.blocks) {
            DescriptorState incoming;
            if (block.id != function.entry && !cfg.predecessors[block.id].empty()) {
                bool first = true;
                for (const std::uint32_t predecessor : cfg.predecessors[block.id]) {
                    if (!cfg.reachable[predecessor]) {
                        continue;
                    }
                    if (first) {
                        incoming = out[predecessor];
                        first = false;
                    } else {
                        for (auto it = incoming.begin(); it != incoming.end();) {
                            const auto found = out[predecessor].find(it->first);
                            if (found == out[predecessor].end() || found->second != it->second) {
                                it = incoming.erase(it);
                            } else {
                                ++it;
                            }
                        }
                    }
                }
            }
            DescriptorState outgoing = incoming;
            for (const Instruction& inst : block.instructions) {
                transfer(inst, outgoing);
            }
            if (incoming != in[block.id] || outgoing != out[block.id]) {
                in[block.id] = std::move(incoming);
                out[block.id] = std::move(outgoing);
                changed = true;
            }
        }
    }

    for (const Block& block : function.blocks) {
        DescriptorState state = in[block.id];
        for (const Instruction& inst : block.instructions) {
            if (inst.opcode == Opcode::FatrefLoad && !inst.operands.empty()) {
                Key key;
                descriptorKey(prover, inst.operands[0], "fatref.load", key);
                const auto found = state.find(key);
                if (found == state.end() || found->second != inst.carrier) {
                    fail("SSA fatref.load malformed, uninitialized, or type-mismatched descriptor");
                }
            }
            if (inst.opcode == Opcode::FatrefStore) {
                transfer(inst, state);
            } else {
                const Writes writes = writesOf(inst, prover);
                if (writes.whole || writes.dynamic_count) {
                    state.clear();
                } else {
                    for (const AccessRange& range : writes.ranges) {
                        for (auto it = state.begin(); it != state.end();) {
                            if (overlaps(it->first, range)) {
                                it = state.erase(it);
                            } else {
                                ++it;
                            }
                        }
                    }
                }
            }
        }
    }
}

void verifyProvenance(const Function& function, const CfgAnalysis& cfg) {
    // Provenance reads instruction types (pointees, layouts) before the typed pass reaches its
    // own missing-type diagnostic, so reject missing types up front instead of dereferencing null.
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            if (inst.type == nullptr) {
                fail("SSA instruction type is missing");
            }
        }
    }
    Prover prover(function);
    std::vector<Key> keys;
    std::unordered_set<Key, KeyHash> seen;
    collectKeys(function, prover, keys, seen);

    const std::size_t block_count = function.blocks.size();
    for (const Block& block : function.blocks) {
        for (const Instruction& inst : block.instructions) {
            const Writes writes = writesOf(inst, prover);
            if (writes.dynamic_count && inst.opcode == Opcode::Memcpy) {
                fail("SSA memory intrinsic requires a constant byte count");
            }
            if (writes.ranges.size() == 1 && writes.reads.size() == 1) {
                const AccessRange& destination = writes.ranges[0];
                const AccessRange& source = writes.reads[0];
                if (inst.opcode == Opcode::Memcpy) {
                    if (destination.size != 0 && !disjointRanges(destination, source)) {
                        fail("SSA memcpy may overlap");
                    }
                } else if ((inst.opcode == Opcode::AggregateCopy ||
                            inst.opcode == Opcode::AggregateMove) &&
                           !disjointRanges(destination, source)) {
                    fail("SSA aggregate copy/move may overlap");
                }
            }
        }
    }

    std::vector<State> in(block_count);
    std::vector<State> out(block_count);
    const auto unknownState = [&]() {
        State state;
        for (const Key& key : keys) {
            state[key] = unknownCell();
        }
        return state;
    };
    for (std::uint32_t block = 0; block < block_count; ++block) {
        if (!cfg.reachable[block]) {
            in[block] = unknownState();
            out[block] = applyBlock(function.blocks[block], in[block], prover, keys);
        }
    }
    bool changed = true;
    std::size_t rounds = 0;
    while (changed) {
        changed = false;
        if (++rounds > 10000) {
            fail("SSA enum dataflow does not converge");
        }
        for (std::uint32_t block = 0; block < block_count; ++block) {
            if (!cfg.reachable[block]) {
                continue;
            }
            State next_in;
            if (block == function.entry) {
                next_in = State{};
            } else {
                bool any = false;
                for (const std::uint32_t predecessor : cfg.predecessors[block]) {
                    if (!cfg.reachable[predecessor]) {
                        continue;
                    }
                    State edge = out[predecessor];
                    const Block& guard_block = function.blocks[predecessor];
                    if (guard_block.terminator.kind == TerminatorKind::CondBr &&
                        guard_block.terminator.true_target == block &&
                        guard_block.terminator.false_target != block) {
                        const TagGuard guard = tagGuardOf(function, prover, guard_block);
                        if (guard.valid && tagReadBeforeGuard(cfg, guard, predecessor)) {
                            Key key;
                            if (keyOf(prover, guard.tag_operand, *guard.enum_type, key)) {
                                const Cell prior = lookup(edge, key);
                                // A guard may refine an unwritten or same-typed cell.
                                // A different written enum at the same bytes must not
                                // be laundered into the guard's type.
                                const bool type_matches =
                                    !prior.type_conflict &&
                                    (!prior.enum_type ||
                                     sameType(*prior.enum_type, *guard.enum_type));
                                const bool variant_matches = prior.state != CellState::Definite ||
                                                             prior.variant == guard.variant;
                                if (type_matches && variant_matches &&
                                    scanClean(function, cfg, prover, guard, key)) {
                                    edge[key] =
                                        definiteCell(guard.variant,
                                                     std::make_shared<Type>(*guard.enum_type), key);
                                }
                            }
                        }
                    }
                    if (any) {
                        next_in = joinStates(next_in, edge, keys);
                    } else {
                        next_in = std::move(edge);
                        any = true;
                    }
                }
                if (!any) {
                    next_in = unknownState();
                }
            }
            State next_out = applyBlock(function.blocks[block], next_in, prover, keys);
            if (!(next_in == in[block]) || !(next_out == out[block])) {
                in[block] = std::move(next_in);
                out[block] = std::move(next_out);
                changed = true;
            }
        }
    }

    for (const Block& block : function.blocks) {
        for (std::size_t index = 0; index < block.instructions.size(); ++index) {
            const Instruction& inst = block.instructions[index];
            if (inst.opcode != Opcode::EnumPayload || inst.operands.empty()) {
                continue;
            }
            const Type* payload_type = prover.pointeeOf(inst.operands[0]);
            if (payload_type == nullptr || !payload_type->is_enum) {
                fail("SSA enum.payload expects an enum pointer");
            }
            Key key;
            if (!keyOf(prover, inst.operands[0], *payload_type, key)) {
                fail("SSA enum.payload requires a known provenance range");
            }
            if (inst.proof >= function.proofs.size()) {
                fail("SSA enum.payload proof out of range");
            }
            const BoundsProof& proof = function.proofs[inst.proof];
            if (proof.block >= block_count || proof.block == block.id) {
                fail("SSA enum.payload guard block is invalid");
            }
            const Block& guard_block = function.blocks[proof.block];
            if (cfg.predecessors[block.id].size() != 1 ||
                cfg.predecessors[block.id].front() != proof.block ||
                guard_block.terminator.kind != TerminatorKind::CondBr ||
                guard_block.terminator.condition != proof.guard ||
                guard_block.terminator.true_target != block.id ||
                guard_block.terminator.false_target == block.id ||
                !dominatesBlock(cfg, proof.block, block.id)) {
                fail("SSA enum.payload block has bypass predecessors");
            }
            const TagGuard guard = tagGuardOf(function, prover, guard_block);
            if (!guard.valid || guard.variant != inst.variant ||
                !tagReadBeforeGuard(cfg, guard, proof.block)) {
                fail("SSA enum.payload lacks a matching tag guard");
            }
            State state = in[block.id];
            for (std::size_t prior = 0; prior < index; ++prior) {
                apply(state, block.instructions[prior], prover, keys);
            }
            const Cell cell = lookup(state, key);
            Key guard_key;
            if (!keyOf(prover, guard.tag_operand, *guard.enum_type, guard_key) ||
                !(guard_key == key || (cell.has_origin && guard_key == cell.origin)) ||
                !sameType(*guard.enum_type, *payload_type)) {
                fail("SSA enum.payload tag guard does not match the payload location");
            }
            if (!scanClean(function, cfg, prover, guard, guard_key == key ? key : guard_key)) {
                fail("SSA enum.payload tag guard is invalidated before the payload");
            }
            if (cell.state != CellState::Definite || !cell.enum_type ||
                cell.variant != inst.variant || !sameType(*cell.enum_type, *payload_type)) {
                fail("SSA enum.payload lacks a definite matching variant");
            }
        }
    }
    verifyDescriptors(function, cfg, prover);
}

} // namespace langc::typed_ssa
