#include "langc/backend/x86_64.h"

#include "langc/ssa/provenance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace langc::backend {

using namespace machine;
using typed_ssa::Type;

namespace {

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::uint32_t bytes(const Type& type) {
    switch (type.kind) {
    case Type::Kind::I32:
    case Type::Kind::U32:
    case Type::Kind::F32:
        return 4;
    case Type::Kind::U8:
    case Type::Kind::Bool:
    case Type::Kind::Char:
        return 1;
    case Type::Kind::U64:
    case Type::Kind::Usize:
    case Type::Kind::F64:
    case Type::Kind::Pointer:
    case Type::Kind::Function:
        return 8;
    case Type::Kind::FatRef:
        return 16;
    case Type::Kind::Unit:
    case Type::Kind::Never:
        return 0;
    default: {
        const auto layout = typed_ssa::layoutOf(type);
        if (layout.known && layout.size > 0 &&
            layout.size <= static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max()))
            return static_cast<std::uint32_t>(layout.size);
        throw Unsupported("unknown aggregate layout");
    }
    }
}

Width width(const Type& type) {
    return scalarWidth(static_cast<std::uint8_t>(bytes(type)));
}
bool integer(const Type& type) {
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
    case Type::Kind::Bool:
    case Type::Kind::Char:
        return true;
    default:
        return false;
    }
}
bool supportedScalar(const Type& type) {
    return integer(type) || type.kind == Type::Kind::Pointer || type.kind == Type::Kind::Function ||
           type.kind == Type::Kind::F32 || type.kind == Type::Kind::F64;
}
bool floating(const Type& type) {
    return type.kind == Type::Kind::F32 || type.kind == Type::Kind::F64;
}
std::uint64_t floatingBits(const double value, const bool single) {
    if (single) {
        const auto narrowed = static_cast<float>(value);
        std::uint32_t bits = 0;
        std::memcpy(&bits, &narrowed, sizeof(bits));
        return bits;
    }
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}
Operand reg(std::uint32_t id) {
    return Operand{Operand::Kind::VReg, id};
}
Operand imm(std::int64_t value) {
    return Operand{Operand::Kind::Immediate, 0, value};
}
Operand mem(std::uint32_t base, Width access_width, std::int32_t offset = 0) {
    return Operand{Operand::Kind::Memory, 0, 0, base, 0, offset, access_width};
}
Operand frame(std::uint32_t id) {
    return Operand{Operand::Kind::FrameAddress, 0, 0, 0, id};
}

Cond predicate(typed_ssa::Predicate value) {
    switch (value) {
    case typed_ssa::Predicate::Eq:
        return Cond::E;
    case typed_ssa::Predicate::Ne:
        return Cond::Ne;
    case typed_ssa::Predicate::Slt:
        return Cond::L;
    case typed_ssa::Predicate::Sle:
        return Cond::Le;
    case typed_ssa::Predicate::Sgt:
        return Cond::G;
    case typed_ssa::Predicate::Sge:
        return Cond::Ge;
    case typed_ssa::Predicate::Ult:
        return Cond::B;
    case typed_ssa::Predicate::Ule:
        return Cond::Be;
    case typed_ssa::Predicate::Ugt:
        return Cond::A;
    case typed_ssa::Predicate::Uge:
        return Cond::Ae;
    default:
        throw Unsupported("non-integer predicate is deferred to M12");
    }
}

std::string hex(const std::string& value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        result += digits[byte >> 4U];
        result += digits[byte & 15U];
    }
    return result;
}
std::string mangle(const std::string& name) {
    return "_L1M1_" + std::to_string(5) + "_" + hex("crate") + "F" +
           std::to_string(name.size()) + "_" + hex(name);
}

class Selector {
  public:
    explicit Selector(const typed_ssa::Program& source) : source_(source) {}

    Program run() {
        Program result;
        for (const auto& function : source_.functions)
            result.functions.push_back(lower(function));
        return result;
    }

  private:
    const typed_ssa::Program& source_;
    std::unordered_map<std::uint32_t, std::uint32_t> bundles_;
    std::unordered_map<std::uint32_t, std::uint32_t> carrier_bundle_;
    std::unordered_map<std::uint32_t, std::uint32_t> value_bundle_;
    std::unordered_map<std::uint32_t, std::uint32_t> fat_addresses_;
    std::uint32_t sret_reg_ = typed_ssa::kNoValue;

    std::uint32_t newReg(Function& out, RegClass reg_class, Width reg_width,
                         std::uint32_t bundle = 0) {
        const auto id = static_cast<std::uint32_t>(out.vregs.size());
        out.vregs.push_back(VReg{id, reg_class, reg_width, bundle});
        return id;
    }
    Operand valueReg(const typed_ssa::Function& source, Function& out, std::uint32_t id) {
        const auto found = value_bundle_.find(id);
        if (found == value_bundle_.end())
            return reg(id);
        const auto& bundle = out.bundles.at(found->second);
        return reg(source.values.at(id)->kind == typed_ssa::Type::Kind::Pointer ? bundle.data
                                                                                : bundle.length);
    }
    void emit(Function& out, std::uint32_t block, Instruction inst) {
        out.blocks.at(block).instructions.push_back(std::move(inst));
    }
    void copy(Function& out, std::uint32_t block, std::uint32_t dest, Operand value) {
        emit(out, block, Instruction{Opcode::Copy, {dest}, {std::move(value)}});
    }
    std::uint32_t fatAddress(Function& out, std::uint32_t id) {
        if (const auto found = fat_addresses_.find(id); found != fat_addresses_.end())
            return found->second;
        const auto home = static_cast<std::uint32_t>(out.frame.size());
        out.frame.push_back(FrameObject{home, 16, 8});
        const auto address = newReg(out, machine::RegClass::Gpr, Width::B64);
        emit(out, out.entry, Instruction{Opcode::FrameAddr, {address}, {frame(home)}});
        fat_addresses_[id] = address;
        return address;
    }
    Operand fatOperand(std::uint32_t id) {
        if (const auto found = fat_addresses_.find(id); found != fat_addresses_.end())
            return reg(found->second);
        return reg(id);
    }
    void copyMemory(Function& out, std::uint32_t block, std::uint32_t destination,
                    std::uint32_t source, std::uint32_t size, std::int32_t destination_offset = 0,
                    std::int32_t source_offset = 0) {
        for (std::uint32_t offset = 0; offset < size;) {
            const Width access = size - offset >= 8   ? Width::B64
                                 : size - offset >= 4 ? Width::B32
                                 : size - offset >= 2 ? Width::B16
                                                      : Width::B8;
            const auto amount = access == Width::B64   ? 8U
                                : access == Width::B32 ? 4U
                                : access == Width::B16 ? 2U
                                                     : 1U;
            const auto scratch = newReg(out, machine::RegClass::Gpr, access);
            emit(out, block,
                 Instruction{Opcode::Load, {scratch}, {mem(source, access, source_offset)}});
            emit(out, block,
                 Instruction{Opcode::Store, {}, {reg(scratch), mem(destination, access,
                                                                   destination_offset)}});
            offset += amount;
            source_offset += static_cast<std::int32_t>(amount);
            destination_offset += static_cast<std::int32_t>(amount);
        }
    }
    void jump(Function& out, std::uint32_t block, std::uint32_t target) {
        out.blocks.at(block).terminator = Terminator{Terminator::Kind::Jump, target};
    }
    void branch(Function& out, std::uint32_t block, Operand condition, Cond cc, std::uint32_t yes,
                std::uint32_t no) {
        out.blocks.at(block).terminator =
            Terminator{Terminator::Kind::Branch, 0, yes, no, std::move(condition), cc};
    }
    std::uint32_t makeBundle(Function& out, std::uint32_t data, std::uint32_t length) {
        const auto id = static_cast<std::uint32_t>(out.bundles.size());
        out.bundles.push_back(FatBundle{id, data, length});
        for (const auto component : {data, length}) {
            auto& value = out.vregs.at(component);
            value.reg_class = machine::RegClass::Gpr;
            value.width = Width::B64;
            value.bundle = id;
        }
        return id;
    }
    std::uint32_t carrierBundle(const typed_ssa::Function& source, Function& out,
                                std::uint32_t carrier, bool fresh = false) {
        if (carrier == typed_ssa::kNoValue)
            fail("native fat reference lacks its carrier");
        if (!fresh) {
            if (const auto found = carrier_bundle_.find(carrier); found != carrier_bundle_.end())
                return found->second;
        }
        const auto found =
            std::find_if(source.fat_carriers.begin(), source.fat_carriers.end(),
                         [&](const typed_ssa::FatCarrier& value) { return value.id == carrier; });
        if (found == source.fat_carriers.end())
            fail("native fat reference lacks its carrier");
        const auto id = fresh ? makeBundle(out, newReg(out, machine::RegClass::Gpr, Width::B64),
                                           newReg(out, machine::RegClass::Gpr, Width::B64))
                              : makeBundle(out, found->data, found->length);
        carrier_bundle_[carrier] = id;
        return id;
    }

    const typed_ssa::Function* functionNamed(const std::string& name) const {
        for (const auto& function : source_.functions) {
            if (function.name == name)
                return &function;
        }
        for (const auto& function : source_.externals) {
            if (function.name == name)
                return &function;
        }
        return nullptr;
    }
    std::vector<CallArgument> argumentLocations(const typed_ssa::Function& callee,
                                                bool sret = false, bool c_abi = false) const {
        std::vector<CallArgument> locations;
        std::size_t gp = 0;
        std::size_t xmm = 0;
        std::int32_t stack = 0;
        if (sret) {
            CallArgument location;
            location.register_index = static_cast<std::uint8_t>(gp++);
            locations.push_back(location);
        }
        for (const auto& parameter : callee.signature->parameters) {
            CallArgument location;
            if (c_abi && (parameter.kind == typed_ssa::Type::Kind::Unit ||
                          parameter.kind == typed_ssa::Type::Kind::Never ||
                          parameter.kind == typed_ssa::Type::Kind::Char ||
                          parameter.kind == typed_ssa::Type::Kind::Function))
                throw Unsupported("unsupported C ABI parameter type");
            if (parameter.kind == typed_ssa::Type::Kind::Unit) {
                location.omitted = true;
                locations.push_back(location);
                continue;
            }
            if ((parameter.kind == typed_ssa::Type::Kind::Aggregate ||
                 parameter.kind == typed_ssa::Type::Kind::FatRef) &&
                c_abi)
                throw Unsupported("C aggregate/fat-reference parameters are not C ABI values");
            if (parameter.kind == typed_ssa::Type::Kind::FatRef)
                location.fat_descriptor = true;
            if (floating(parameter)) {
                if (xmm < 8) {
                    location.reg_class = RegClass::Xmm;
                    location.register_index = static_cast<std::uint8_t>(xmm++);
                } else {
                    location.reg_class = RegClass::Xmm;
                    location.on_stack = true;
                    location.stack_offset = stack;
                    stack += 8;
                }
            } else if (parameter.kind == typed_ssa::Type::Kind::FatRef) {
                if (gp < 6) {
                    location.register_index = static_cast<std::uint8_t>(gp++);
                } else {
                    location.on_stack = true;
                    location.stack_offset = stack;
                    stack += 8;
                }
            } else if (gp < 6) {
                location.register_index = static_cast<std::uint8_t>(gp++);
            } else {
                location.on_stack = true;
                location.stack_offset = stack;
                stack += 8;
            }
            locations.push_back(location);
        }
        return locations;
    }

    Function lower(const typed_ssa::Function& source) {
        Function out;
        bundles_.clear();
        carrier_bundle_.clear();
        value_bundle_.clear();
        fat_addresses_.clear();
        sret_reg_ = typed_ssa::kNoValue;
        out.name = source.name;
        out.result_type = source.result != nullptr &&
                                 (source.result->kind == typed_ssa::Type::Kind::Aggregate ||
                                  source.result->kind == typed_ssa::Type::Kind::FatRef)
                             ? typed_ssa::typeName(*typed_ssa::pointer(source.result, true))
                             : typed_ssa::typeName(*source.result);
        for (std::size_t id = 0; id < source.values.size(); ++id) {
            const auto& type = *source.values[id];
            if (!supportedScalar(type) && type.kind != typed_ssa::Type::Kind::Aggregate &&
                type.kind != typed_ssa::Type::Kind::FatRef)
                throw Unsupported("unsupported native value type");
            newReg(out, floating(type) ? RegClass::Xmm : machine::RegClass::Gpr,
                   type.kind == typed_ssa::Type::Kind::Aggregate ||
                           type.kind == typed_ssa::Type::Kind::FatRef
                       ? Width::B64
                       : width(type));
        }
        out.blocks.resize(source.blocks.size());
        std::vector<bool> initialized(out.blocks.size(), false);
        for (std::size_t id = 0; id < out.blocks.size(); ++id) {
            out.blocks[id].id = static_cast<std::uint32_t>(id);
            initialized[id] = true;
        }
        for (const bool value : initialized) {
            if (!value)
                fail("typed SSA has a block hole");
        }
        out.entry = source.entry;
        std::unordered_map<std::uint32_t, std::uint32_t> allocations;
        for (const auto& block : source.blocks) {
            for (const auto& inst : block.instructions) {
                if (inst.opcode != typed_ssa::Opcode::StackAddr)
                    continue;
                const auto& type = *inst.type->pointee;
                if (type.kind != typed_ssa::Type::Kind::FatRef && !supportedScalar(type) &&
                    type.kind != typed_ssa::Type::Kind::Aggregate)
                    throw Unsupported("aggregate stack slots are deferred to M12");
                const auto size = bytes(type);
                const auto id = static_cast<std::uint32_t>(out.frame.size());
                out.frame.push_back(FrameObject{id, size,
                                                type.kind == typed_ssa::Type::Kind::FatRef
                                                    ? 8U
                                                    : std::min<std::uint32_t>(size, 8)});
                allocations[inst.allocation] = id;
            }
        }
        // Phi values use one frame home, so parallel assignments still have one SSA definition.
        std::unordered_map<std::uint32_t, std::uint32_t> phi_addresses;
        for (const auto& block : source.blocks) {
            for (const auto& phi : block.phis) {
                if (phi.carrier == typed_ssa::kNoValue) {
                    const auto size = bytes(*phi.type);
                    const auto home = static_cast<std::uint32_t>(out.frame.size());
                    out.frame.push_back(FrameObject{home, size, 8});
                    const auto address = newReg(out, machine::RegClass::Gpr, Width::B64);
                    phi_addresses[phi.dest] = address;
                    fat_addresses_[phi.dest] = address;
                    emit(out, out.entry, Instruction{Opcode::FrameAddr, {address}, {frame(home)}});
                    const Operand memory{Operand::Kind::Memory,       0, 0, address, 0, 0,
                                         out.vregs.at(phi.dest).width};
                    emit(out, block.id, Instruction{Opcode::Load, {phi.dest}, {memory}});
                } else {
                    const auto found =
                        std::find_if(source.fat_carriers.begin(), source.fat_carriers.end(),
                                     [&](const typed_ssa::FatCarrier& carrier) {
                                         return carrier.id == phi.carrier;
                                     });
                    if (found == source.fat_carriers.end())
                        fail("typed fat phi lacks its carrier");
                    auto existing = carrier_bundle_.find(phi.carrier);
                    const auto bundle = existing == carrier_bundle_.end()
                                            ? carrierBundle(source, out, phi.carrier, true)
                                            : existing->second;
                    value_bundle_[found->phi_data] = bundle;
                    value_bundle_[found->phi_length] = bundle;
                    if (phi.dest != found->phi_data)
                        continue;
                    const auto home = static_cast<std::uint32_t>(out.frame.size());
                    out.frame.push_back(FrameObject{home, 16, 8});
                    const auto address = newReg(out, machine::RegClass::Gpr, Width::B64);
                    phi_addresses[phi.dest] = address;
                    emit(out, out.entry, Instruction{Opcode::FrameAddr, {address}, {frame(home)}});
                    const Operand memory{Operand::Kind::Memory, 0, 0, address, 0, 0, Width::B64};
                    const auto& value = out.bundles.at(bundle);
                    emit(out, block.id,
                         Instruction{Opcode::FatLoad,
                                     {value.data, value.length},
                                     {memory},
                                     Cond::O,
                                     bundle});
                    copy(out, block.id, found->phi_data, reg(value.data));
                    copy(out, block.id, found->phi_length, reg(value.length));
                }
            }
        }
        std::vector<Instruction> incoming_instructions;
        const bool returns_aggregate =
            source.result != nullptr && source.result->kind == typed_ssa::Type::Kind::Aggregate;
        const bool returns_fat =
            source.result != nullptr && source.result->kind == typed_ssa::Type::Kind::FatRef;
        const auto locations = argumentLocations(source, returns_aggregate || returns_fat);
        const std::size_t parameter_offset = returns_aggregate || returns_fat ? 1U : 0U;
        if (returns_aggregate || returns_fat) {
            sret_reg_ = newReg(out, machine::RegClass::Gpr, Width::B64);
            incoming_instructions.push_back(
                Instruction{Opcode::Param, {sret_reg_}, {imm(0)}, Cond::O, 0, "", Width::B64});
        }
        for (std::size_t index = 0; index < source.parameters.size(); ++index) {
            const auto& parameter = source.parameters[index];
            const auto source_index = parameter.source_index + parameter_offset;
            const auto& location = locations.at(source_index);
            if (location.omitted)
                continue;
            const auto& parameter_type = source.signature->parameters.at(index);
            const auto reg_width = parameter_type.kind == typed_ssa::Type::Kind::Aggregate
                                       ? Width::B64
                                       : width(parameter_type);
            Instruction instruction{Opcode::Param,
                                   {parameter.value},
                                   {imm(location.on_stack ? location.stack_offset
                                                         : location.register_index)},
                                   Cond::O,
                                   location.on_stack ? 1U : 0U,
                                   "",
                                   reg_width};
            incoming_instructions.push_back(std::move(instruction));
        }
        out.blocks.at(out.entry).instructions.insert(out.blocks.at(out.entry).instructions.begin(),
                                                      incoming_instructions.begin(), incoming_instructions.end());
        for (const auto& parameter : source.parameters) {
            const auto& type = source.signature->parameters.at(parameter.source_index);
            if (type.kind != typed_ssa::Type::Kind::FatRef)
                continue;
            const auto data = newReg(out, machine::RegClass::Gpr, Width::B64);
            const auto length = newReg(out, machine::RegClass::Gpr, Width::B64);
            const auto bundle = makeBundle(out, data, length);
            value_bundle_[parameter.value] = bundle;
            emit(out, out.entry,
                 Instruction{Opcode::FatLoad, {data, length}, {mem(parameter.value, Width::B64)},
                             Cond::O, bundle});
        }
        for (const auto& block : source.blocks)
            lowerBlock(source, out, block, allocations);
        for (auto& block : out.blocks) {
            block.predecessors.clear();
            block.successors.clear();
            const auto& term = block.terminator;
            if (term.kind == Terminator::Kind::Jump)
                block.successors.push_back(term.target);
            if (term.kind == Terminator::Kind::Branch) {
                block.successors.push_back(term.true_target);
                block.successors.push_back(term.false_target);
            }
        }
        for (auto& block : out.blocks) {
            for (const auto target : block.successors)
                out.blocks.at(target).predecessors.push_back(block.id);
        }
        // Incoming values may be defined in their predecessor, so append stores after its
        // instructions.
        for (const auto& block : source.blocks) {
            for (const auto& phi : block.phis) {
                for (const auto& [pred, incoming] : phi.incoming) {
                    if (phi.carrier == typed_ssa::kNoValue) {
                        const Operand memory{Operand::Kind::Memory,       0, 0,
                                             phi_addresses.at(phi.dest),  0, 0,
                                             out.vregs.at(incoming).width};
                        emit(out, pred,
                             Instruction{
                                 Opcode::Store, {}, {valueReg(source, out, incoming), memory}});
                    } else {
                        const auto found =
                            std::find_if(source.fat_carriers.begin(), source.fat_carriers.end(),
                                         [&](const typed_ssa::FatCarrier& carrier) {
                                             return carrier.id == phi.carrier;
                                         });
                        if (found == source.fat_carriers.end())
                            fail("typed fat phi lacks its carrier");
                        if (phi.dest != found->phi_data)
                            continue;
                        const typed_ssa::Phi* length_phi = nullptr;
                        for (const auto& source_block : source.blocks) {
                            for (const auto& candidate : source_block.phis) {
                                if (candidate.dest == found->phi_length)
                                    length_phi = &candidate;
                            }
                        }
                        if (length_phi == nullptr)
                            fail("typed fat phi lacks its length component");
                        const auto length =
                            std::find_if(length_phi->incoming.begin(), length_phi->incoming.end(),
                                         [&](const auto& edge) { return edge.first == pred; });
                        if (length == length_phi->incoming.end())
                            fail("typed fat phi lacks its length edge");
                        const auto data = newReg(out, machine::RegClass::Gpr, Width::B64);
                        const auto length_reg = newReg(out, machine::RegClass::Gpr, Width::B64);
                        const auto edge_bundle = makeBundle(out, data, length_reg);
                        copy(out, pred, data, valueReg(source, out, incoming));
                        copy(out, pred, length_reg, valueReg(source, out, length->second));
                        const Operand memory{Operand::Kind::Memory,
                                             0,
                                             0,
                                             phi_addresses.at(phi.dest),
                                             0,
                                             0,
                                             Width::B64};
                        emit(out, pred,
                             Instruction{Opcode::FatStore,
                                         {},
                                         {reg(data), reg(length_reg), memory},
                                         Cond::O,
                                         edge_bundle});
                    }
                }
            }
        }
        try {
            verify(out);
        } catch (const std::runtime_error& error) {
            fail(std::string("selected machine verification failed: ") + error.what() + "\n" +
                 machine::text(Program{{out}}));
        }
        return out;
    }

    std::uint32_t floatConstant(Function& out, std::uint32_t block, const Type& type,
                                const double value) {
        const auto result = newReg(out, RegClass::Xmm, width(type));
        emit(out, block,
             Instruction{Opcode::Fconst,
                         {result},
                         {imm(static_cast<std::int64_t>(floatingBits(value,
                                                                   type.kind == Type::Kind::F32)))}});
        return result;
    }
    void floatCompare(Function& out, std::uint32_t block, std::uint32_t result,
                      typed_ssa::Predicate comparison, std::uint32_t lhs, std::uint32_t rhs) {
        const auto operation_width = out.vregs.at(lhs).width;
        emit(out, block,
             Instruction{Opcode::Fcmp, {}, {reg(lhs), reg(rhs)}, Cond::O, 0, "", operation_width});
        Cond first = Cond::Np;
        Cond second = Cond::O;
        Opcode combine = Opcode::And;
        switch (comparison) {
        case typed_ssa::Predicate::Oeq:
            first = Cond::E;
            second = Cond::Np;
            break;
        case typed_ssa::Predicate::Une:
            first = Cond::Ne;
            second = Cond::P;
            combine = Opcode::Or;
            break;
        case typed_ssa::Predicate::Olt:
            first = Cond::B;
            second = Cond::Np;
            break;
        case typed_ssa::Predicate::Ole:
            first = Cond::B;
            second = Cond::E;
            combine = Opcode::Or;
            break;
        case typed_ssa::Predicate::Ogt:
            first = Cond::A;
            break;
        case typed_ssa::Predicate::Oge:
            first = Cond::Ae;
            break;
        case typed_ssa::Predicate::Ord:
            first = Cond::Np;
            break;
        case typed_ssa::Predicate::Uno:
            first = Cond::P;
            break;
        default:
            fail("invalid floating comparison predicate");
        }
        if (second == Cond::O) {
            emit(out, block, Instruction{Opcode::Setcc, {result}, {}, first});
            return;
        }
        const auto left = newReg(out, machine::RegClass::Gpr, Width::B8);
        const auto right = newReg(out, machine::RegClass::Gpr, Width::B8);
        emit(out, block, Instruction{Opcode::Setcc, {left}, {}, first});
        emit(out, block, Instruction{Opcode::Setcc, {right}, {}, second});
        std::uint32_t combined = 0;
        if (comparison == typed_ssa::Predicate::Ole) {
            combined = newReg(out, machine::RegClass::Gpr, Width::B8);
            emit(out, block, Instruction{combine, {combined}, {reg(left), reg(right)}});
            const auto ordered = newReg(out, machine::RegClass::Gpr, Width::B8);
            emit(out, block, Instruction{Opcode::Setcc, {ordered}, {}, Cond::Np});
            emit(out, block, Instruction{Opcode::And, {result}, {reg(combined), reg(ordered)}});
        } else {
            emit(out, block, Instruction{combine, {result}, {reg(left), reg(right)}});
        }
    }
    void floatToInteger(const typed_ssa::Function& source, Function& out, std::uint32_t block,
                        const typed_ssa::Instruction& inst) {
        const auto& source_type = *source.values.at(inst.operands.at(0));
        const auto& result_type = *source.values.at(inst.results.at(0));
        const auto source_width = width(source_type);
        const bool unsigned_conversion = inst.opcode == typed_ssa::Opcode::FptouiChecked ||
                                         result_type.kind == typed_ssa::Type::Kind::U32 ||
                                         result_type.kind == typed_ssa::Type::Kind::U64 ||
                                         result_type.kind == typed_ssa::Type::Kind::Usize ||
                                         result_type.kind == typed_ssa::Type::Kind::U8;
        const auto bits = result_type.kind == typed_ssa::Type::Kind::U64 ||
                                  result_type.kind == typed_ssa::Type::Kind::Usize
                              ? 64U
                              : result_type.kind == typed_ssa::Type::Kind::I32 ||
                                        result_type.kind == typed_ssa::Type::Kind::U32
                                    ? 32U
                                    : 8U;
        const auto conversion_width = bits == 64 ? Width::B64 : Width::B32;
        const auto converted = newReg(out, machine::RegClass::Gpr, conversion_width);
        if (bits == 64 && unsigned_conversion) {
            const auto half = floatConstant(out, block, source_type, 9223372036854775808.0);
            const auto low = newReg(out, machine::RegClass::Gpr, Width::B8);
            floatCompare(out, block, low, typed_ssa::Predicate::Olt, inst.operands.at(0), half);
            const auto adjusted = newReg(out, RegClass::Xmm, source_width);
            const auto high = newReg(out, machine::RegClass::Gpr, Width::B64);
            emit(out, block,
                 Instruction{Opcode::Fsub, {adjusted}, {reg(inst.operands.at(0)), reg(half)}});
            emit(out, block, Instruction{source_type.kind == typed_ssa::Type::Kind::F32
                                             ? Opcode::Cvttss2si
                                             : Opcode::Cvttsd2si,
                                         {converted},
                                         {reg(adjusted)},
                                         Cond::O,
                                         0,
                                         "",
                                         source_width});
            copy(out, block, high, reg(converted));
            emit(out, block, Instruction{Opcode::Xor, {high}, {reg(high), imm(1LL << 63)}});
            emit(out, block,
                 Instruction{Opcode::Cmov, {converted}, {reg(converted), reg(high)}, Cond::Ne});
        } else {
            emit(out, block, Instruction{source_type.kind == typed_ssa::Type::Kind::F32
                                             ? Opcode::Cvttss2si
                                             : Opcode::Cvttsd2si,
                                         {converted},
                                         {reg(inst.operands.at(0))},
                                         Cond::O,
                                         0,
                                         "",
                                         source_width});
        }
        if (out.vregs.at(inst.results.at(0)).width == conversion_width) {
            copy(out, block, inst.results.at(0), reg(converted));
        } else {
            emit(out, block,
                 Instruction{Opcode::Trunc, {inst.results.at(0)}, {reg(converted)}});
        }
        const double lower = unsigned_conversion ? -1.0
                                                 : -std::ldexp(1.0, static_cast<int>(bits - 1U));
        const double upper = std::ldexp(1.0, static_cast<int>(bits));
        const auto lower_value = floatConstant(out, block, source_type, lower);
        const auto upper_value = floatConstant(out, block, source_type, upper);
        const auto lower_ok = newReg(out, machine::RegClass::Gpr, Width::B8);
        const auto upper_ok = newReg(out, machine::RegClass::Gpr, Width::B8);
        const auto ordered = newReg(out, machine::RegClass::Gpr, Width::B8);
        const auto ranged = newReg(out, machine::RegClass::Gpr, Width::B8);
        floatCompare(out, block, lower_ok,
                     unsigned_conversion ? typed_ssa::Predicate::Ogt : typed_ssa::Predicate::Oge,
                     inst.operands.at(0), lower_value);
        floatCompare(out, block, upper_ok, typed_ssa::Predicate::Olt, inst.operands.at(0),
                     upper_value);
        floatCompare(out, block, ordered, typed_ssa::Predicate::Ord, inst.operands.at(0),
                     inst.operands.at(0));
        emit(out, block, Instruction{Opcode::And, {ranged}, {reg(lower_ok), reg(upper_ok)}});
        emit(out, block,
             Instruction{Opcode::And, {inst.results.at(1)}, {reg(ranged), reg(ordered)}});
    }
    void integerToFloat(const typed_ssa::Function& source, Function& out, std::uint32_t block,
                        const typed_ssa::Instruction& inst) {
        const auto& source_type = *source.values.at(inst.operands.at(0));
        const auto& result_type = *source.values.at(inst.results.at(0));
        const auto converted = newReg(out, RegClass::Xmm, width(result_type));
        emit(out, block, Instruction{result_type.kind == typed_ssa::Type::Kind::F32
                                         ? Opcode::Cvtsi2ss
                                         : Opcode::Cvtsi2sd,
                                     {converted},
                                     {reg(inst.operands.at(0))},
                                     Cond::O,
                                     0,
                                     "",
                                     out.vregs.at(inst.operands.at(0)).width});
        if (inst.opcode != typed_ssa::Opcode::Uitofp ||
            (source_type.kind != typed_ssa::Type::Kind::U64 &&
             source_type.kind != typed_ssa::Type::Kind::Usize)) {
            copy(out, block, inst.results.at(0), reg(converted));
            return;
        }
        const auto high = newReg(out, machine::RegClass::Gpr, Width::B8);
        emit(out, block, Instruction{Opcode::Test, {},
                                     {reg(inst.operands.at(0)), imm(1LL << 63)}});
        emit(out, block, Instruction{Opcode::Setcc, {high}, {}, Cond::Ne});
        const auto correction = floatConstant(out, block, result_type, 18446744073709551616.0);
        const auto adjusted = newReg(out, RegClass::Xmm, width(result_type));
        emit(out, block, Instruction{Opcode::Fadd, {adjusted}, {reg(converted), reg(correction)}});
        emit(out, block, Instruction{Opcode::Fselect, {inst.results.at(0)},
                                     {reg(high), reg(adjusted), reg(converted)}});
    }

    void lowerBlock(const typed_ssa::Function& source, Function& out, const typed_ssa::Block& block,
                    const std::unordered_map<std::uint32_t, std::uint32_t>& allocations) {
        for (const auto& inst : block.instructions) {
            const auto op = inst.opcode;
            if (op == typed_ssa::Opcode::Iconst || op == typed_ssa::Opcode::Bconst ||
                op == typed_ssa::Opcode::Charconst || op == typed_ssa::Opcode::Nullconst) {
                copy(out, block.id, inst.results.at(0),
                     imm(static_cast<std::int64_t>(inst.immediate)));
            } else if (op == typed_ssa::Opcode::Fconst) {
                emit(out, block.id,
                     Instruction{Opcode::Fconst,
                                 {inst.results.at(0)},
                                 {imm(static_cast<std::int64_t>(inst.immediate))}});
            } else if (op == typed_ssa::Opcode::FnAddr) {
                const auto* callee = functionNamed(inst.callee);
                if (callee == nullptr)
                    fail("native fn.addr has no target");
                const bool private_linkage =
                    std::any_of(source_.functions.begin(), source_.functions.end(),
                                [&](const typed_ssa::Function& function) {
                                    return function.name == inst.callee;
                                });
                emit(out, block.id,
                     Instruction{Opcode::Lea,
                                 {inst.results.at(0)},
                                 {Operand{Operand::Kind::Symbol,
                                          0,
                                          0,
                                          0,
                                          0,
                                          0,
                                          Width::B64,
                                          private_linkage ? mangle(inst.callee)
                                                          : (callee->link_name.empty()
                                                                 ? inst.callee + "@PLT"
                                                                 : callee->link_name + "@PLT")}}});
            } else if (op == typed_ssa::Opcode::Fadd || op == typed_ssa::Opcode::Fsub ||
                       op == typed_ssa::Opcode::Fmul || op == typed_ssa::Opcode::Fdiv ||
                       op == typed_ssa::Opcode::Fneg || op == typed_ssa::Opcode::Fcmp) {
                if (op == typed_ssa::Opcode::Fcmp) {
                    floatCompare(out, block.id, inst.results.at(0), inst.predicate,
                                 inst.operands.at(0), inst.operands.at(1));
                } else {
                    const Opcode machine_op = op == typed_ssa::Opcode::Fadd    ? Opcode::Fadd
                                              : op == typed_ssa::Opcode::Fsub   ? Opcode::Fsub
                                              : op == typed_ssa::Opcode::Fmul   ? Opcode::Fmul
                                              : op == typed_ssa::Opcode::Fdiv   ? Opcode::Fdiv
                                                                               : Opcode::Fneg;
                    emit(out, block.id,
                         Instruction{machine_op,
                                     {inst.results.at(0)},
                                     op == typed_ssa::Opcode::Fneg
                                         ? std::vector<Operand>{reg(inst.operands.at(0))}
                                         : std::vector<Operand>{reg(inst.operands.at(0)),
                                                                reg(inst.operands.at(1))}});
                }
            } else if (op == typed_ssa::Opcode::Sitofp || op == typed_ssa::Opcode::Uitofp) {
                integerToFloat(source, out, block.id, inst);
            } else if (op == typed_ssa::Opcode::Fpext || op == typed_ssa::Opcode::Fptrunc) {
                emit(out, block.id,
                     Instruction{op == typed_ssa::Opcode::Fpext ? Opcode::Cvtss2sd
                                                               : Opcode::Cvtsd2ss,
                                 {inst.results.at(0)},
                                 {reg(inst.operands.at(0))},
                                 Cond::O,
                                 0,
                                 "",
                                 width(*inst.type)});
            } else if (op == typed_ssa::Opcode::FptosiChecked ||
                       op == typed_ssa::Opcode::FptouiChecked) {
                floatToInteger(source, out, block.id, inst);
            } else if (op == typed_ssa::Opcode::IaddChecked ||
                       op == typed_ssa::Opcode::IsubChecked ||
                       op == typed_ssa::Opcode::ImulChecked ||
                       op == typed_ssa::Opcode::InegChecked ||
                       op == typed_ssa::Opcode::UaddChecked ||
                       op == typed_ssa::Opcode::UsubChecked ||
                       op == typed_ssa::Opcode::UmulChecked) {
                const Opcode machine_op =
                    op == typed_ssa::Opcode::IaddChecked || op == typed_ssa::Opcode::UaddChecked
                        ? Opcode::Add
                    : op == typed_ssa::Opcode::IsubChecked || op == typed_ssa::Opcode::UsubChecked
                        ? Opcode::Sub
                    : op == typed_ssa::Opcode::ImulChecked || op == typed_ssa::Opcode::UmulChecked
                        ? Opcode::Imul
                        : Opcode::Neg;
                const std::vector<Operand> uses =
                    machine_op == Opcode::Neg
                        ? std::vector<Operand>{reg(inst.operands.at(0))}
                        : std::vector<Operand>{reg(inst.operands.at(0)), reg(inst.operands.at(1))};
                if (op == typed_ssa::Opcode::UmulChecked) {
                    const auto result_width = out.vregs.at(inst.results.at(0)).width;
                    const auto multiply_width =
                        result_width == Width::B64 ? Width::B64 : Width::B32;
                    const auto lhs = newReg(out, machine::RegClass::Gpr, multiply_width);
                    const auto rhs = newReg(out, machine::RegClass::Gpr, multiply_width);
                    const auto low = newReg(out, machine::RegClass::Gpr, multiply_width);
                    const auto high = newReg(out, machine::RegClass::Gpr, multiply_width);
                    if (out.vregs.at(inst.operands.at(0)).width != multiply_width) {
                        emit(out, block.id,
                             Instruction{Opcode::Movzx, {lhs}, {reg(inst.operands.at(0))}});
                        emit(out, block.id,
                             Instruction{Opcode::Movzx, {rhs}, {reg(inst.operands.at(1))}});
                    } else {
                        copy(out, block.id, lhs, reg(inst.operands.at(0)));
                        copy(out, block.id, rhs, reg(inst.operands.at(1)));
                    }
                    emit(out, block.id,
                         Instruction{Opcode::Mul, {low, high}, {reg(lhs), reg(rhs)}});
                    if (result_width == multiply_width) {
                        copy(out, block.id, inst.results.at(0), reg(low));
                    } else {
                        emit(out, block.id,
                             Instruction{Opcode::Trunc, {inst.results.at(0)}, {reg(low)}});
                    }
                    emit(out, block.id,
                         Instruction{Opcode::Cmp,
                                     {},
                                     {reg(high), imm(0)},
                                     Cond::O,
                                     0,
                                     "",
                                     out.vregs.at(high).width});
                    emit(out, block.id,
                         Instruction{Opcode::Setcc, {inst.results.at(1)}, {}, Cond::E});
                } else {
                    emit(out, block.id, Instruction{machine_op, {inst.results.at(0)}, uses});
                    emit(out, block.id,
                         Instruction{Opcode::Setcc,
                                     {inst.results.at(1)},
                                     {},
                                     op == typed_ssa::Opcode::UaddChecked ||
                                             op == typed_ssa::Opcode::UsubChecked
                                         ? Cond::Ae
                                         : Cond::No});
                }
            } else if (op == typed_ssa::Opcode::IaddWrap || op == typed_ssa::Opcode::IsubWrap ||
                       op == typed_ssa::Opcode::ImulWrap || op == typed_ssa::Opcode::UaddWrap ||
                       op == typed_ssa::Opcode::UsubWrap || op == typed_ssa::Opcode::UmulWrap) {
                const Opcode machine_op =
                    op == typed_ssa::Opcode::IaddWrap || op == typed_ssa::Opcode::UaddWrap
                        ? Opcode::Add
                    : op == typed_ssa::Opcode::IsubWrap || op == typed_ssa::Opcode::UsubWrap
                        ? Opcode::Sub
                        : Opcode::Imul;
                emit(out, block.id,
                     Instruction{machine_op,
                                 {inst.results.at(0)},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))}});
            } else if (op == typed_ssa::Opcode::InegWrap || op == typed_ssa::Opcode::UnegWrap) {
                emit(out, block.id,
                     Instruction{Opcode::Neg, {inst.results.at(0)}, {reg(inst.operands.at(0))}});
            } else if (op == typed_ssa::Opcode::And || op == typed_ssa::Opcode::Or ||
                       op == typed_ssa::Opcode::Xor) {
                emit(out, block.id,
                     Instruction{op == typed_ssa::Opcode::And  ? Opcode::And
                                 : op == typed_ssa::Opcode::Or ? Opcode::Or
                                                               : Opcode::Xor,
                                 {inst.results.at(0)},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))}});
            } else if (op == typed_ssa::Opcode::Not) {
                emit(out, block.id,
                     Instruction{Opcode::Not, {inst.results.at(0)}, {reg(inst.operands.at(0))}});
            } else if (op == typed_ssa::Opcode::BoolNot) {
                emit(out, block.id,
                     Instruction{
                         Opcode::Xor, {inst.results.at(0)}, {reg(inst.operands.at(0)), imm(1)}});
            } else if (op == typed_ssa::Opcode::Icmp || op == typed_ssa::Opcode::BoolEq ||
                       op == typed_ssa::Opcode::BoolNe || op == typed_ssa::Opcode::CharIcmp ||
                       op == typed_ssa::Opcode::PtrEq || op == typed_ssa::Opcode::PtrNe) {
                const Cond cc = op == typed_ssa::Opcode::BoolNe || op == typed_ssa::Opcode::PtrNe
                                    ? Cond::Ne
                                : op == typed_ssa::Opcode::BoolEq || op == typed_ssa::Opcode::PtrEq
                                    ? Cond::E
                                    : predicate(inst.predicate);
                emit(out, block.id,
                     Instruction{Opcode::Cmp,
                                 {},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))},
                                 Cond::O,
                                 0,
                                 "",
                                 out.vregs.at(inst.operands.at(0)).width});
                emit(out, block.id, Instruction{Opcode::Setcc, {inst.results.at(0)}, {}, cc});
            } else if (op == typed_ssa::Opcode::SdivChecked ||
                       op == typed_ssa::Opcode::SremChecked ||
                       op == typed_ssa::Opcode::UdivChecked ||
                       op == typed_ssa::Opcode::UremChecked) {
                lowerDivision(out, block.id, inst);
            } else if (op == typed_ssa::Opcode::ShlCheckedCount ||
                       op == typed_ssa::Opcode::AshrCheckedCount ||
                       op == typed_ssa::Opcode::LshrCheckedCount) {
                const auto operand_width = out.vregs.at(inst.results.at(0)).width;
                const auto limit = newReg(out, machine::RegClass::Gpr, Width::B32);
                const auto invalid = newReg(out, machine::RegClass::Gpr, Width::B8);
                copy(out, block.id, limit,
                     imm(operand_width == Width::B8    ? 8
                         : operand_width == Width::B16 ? 16
                         : operand_width == Width::B64 ? 64
                                                       : 32));
                emit(out, block.id,
                     Instruction{Opcode::Cmp,
                                 {},
                                 {reg(inst.operands.at(1)), reg(limit)},
                                 Cond::O,
                                 0,
                                 "",
                                 Width::B32});
                emit(out, block.id, Instruction{Opcode::Setcc, {invalid}, {}, Cond::Ae});
                emit(out, block.id,
                     Instruction{Opcode::Xor, {inst.results.at(1)}, {reg(invalid), imm(1)}});
                emit(out, block.id,
                     Instruction{op == typed_ssa::Opcode::ShlCheckedCount    ? Opcode::Shl
                                 : op == typed_ssa::Opcode::AshrCheckedCount ? Opcode::Sar
                                                                             : Opcode::Shr,
                                 {inst.results.at(0)},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))}});
            } else if (op == typed_ssa::Opcode::Select) {
                if (floating(*inst.type)) {
                    emit(out, block.id,
                         Instruction{Opcode::Fselect,
                                     {inst.results.at(0)},
                                     {reg(inst.operands.at(0)), reg(inst.operands.at(1)),
                                      reg(inst.operands.at(2))}});
                    continue;
                }
                const auto scratch = newReg(out, machine::RegClass::Gpr, width(*inst.type));
                emit(out, block.id,
                     Instruction{Opcode::Cmp,
                                 {},
                                 {reg(inst.operands.at(0)), imm(0)},
                                 Cond::O,
                                 0,
                                 "",
                                 Width::B8});
                copy(out, block.id, scratch, reg(inst.operands.at(1)));
                emit(out, block.id,
                     Instruction{Opcode::Cmov,
                                 {inst.results.at(0)},
                                 {reg(scratch), reg(inst.operands.at(2))},
                                 Cond::Ne});
            } else if (op == typed_ssa::Opcode::StackAddr) {
                emit(out, block.id,
                     Instruction{Opcode::FrameAddr,
                                 {inst.results.at(0)},
                                 {frame(allocations.at(inst.allocation))}});
            } else if (op == typed_ssa::Opcode::Load) {
                emit(out, block.id,
                     Instruction{Opcode::Load,
                                 {inst.results.at(0)},
                                 {mem(inst.operands.at(0), width(*inst.type))}});
            } else if (op == typed_ssa::Opcode::Store) {
                emit(out, block.id,
                     Instruction{
                         Opcode::Store,
                         {},
                         {reg(inst.operands.at(1)), mem(inst.operands.at(0), width(*inst.type))}});
            } else if (op == typed_ssa::Opcode::AggregateMake) {
                const bool aggregate_return = source.result != nullptr &&
                                              source.result->kind == typed_ssa::Type::Kind::Aggregate;
                const Type& aggregate = *source.values.at(inst.operands.at(0))->pointee;
                const auto layout = typed_ssa::layoutOf(aggregate);
                if (!layout.known)
                    fail("native aggregate construction has unknown layout");
                for (std::size_t index = 0; index < aggregate.fields.size(); ++index) {
                    const Type& field = aggregate.fields[index];
                    if (field.kind == typed_ssa::Type::Kind::Unit)
                        continue;
                    const auto offset = static_cast<std::int32_t>(layout.field_offsets.at(index));
                    const auto argument = inst.operands.at(index + 1);
                    if (field.kind == typed_ssa::Type::Kind::Aggregate) {
                        copyMemory(out, block.id, inst.operands.at(0), argument, bytes(field), offset);
                    } else if (field.kind == typed_ssa::Type::Kind::FatRef) {
                        throw Unsupported("fat-reference aggregate fields are not lowered");
                    } else {
                        emit(out, block.id,
                             Instruction{Opcode::Store, {},
                                         {valueReg(source, out, argument),
                                          mem(inst.operands.at(0), width(field), offset)}});
                    }
                }
                if (aggregate_return)
                    copyMemory(out, block.id, sret_reg_, inst.operands.at(0),
                               bytes(aggregate));
            } else if (op == typed_ssa::Opcode::AggregateCopy ||
                       op == typed_ssa::Opcode::AggregateMove) {
                copyMemory(out, block.id, inst.operands.at(0), inst.operands.at(1),
                           bytes(*source.values.at(inst.operands.at(0))->pointee));
            } else if (op == typed_ssa::Opcode::Sext || op == typed_ssa::Opcode::Zext ||
                       op == typed_ssa::Opcode::Trunc) {
                if (op == typed_ssa::Opcode::Trunc) {
                    emit(out, block.id,
                         Instruction{Opcode::Trunc, {inst.results.at(0)}, {reg(inst.operands.at(0))}});
                } else {
                    emit(out, block.id,
                         Instruction{op == typed_ssa::Opcode::Sext ? Opcode::Movsx : Opcode::Movzx,
                                     {inst.results.at(0)},
                                     {reg(inst.operands.at(0))}});
                }
            } else if (op == typed_ssa::Opcode::CharToInt || op == typed_ssa::Opcode::RefToRaw ||
                       op == typed_ssa::Opcode::PtrQualify) {
                copy(out, block.id, inst.results.at(0), reg(inst.operands.at(0)));
            } else if (op == typed_ssa::Opcode::FatrefMake) {
                const auto data = newReg(out, machine::RegClass::Gpr, Width::B64);
                const auto length = newReg(out, machine::RegClass::Gpr, Width::B64);
                const auto bundle = makeBundle(out, data, length);
                carrier_bundle_[inst.carrier] = bundle;
                value_bundle_[inst.results.at(0)] = bundle;
                const auto address = fatAddress(out, inst.results.at(0));
                emit(out, block.id,
                     Instruction{Opcode::FatMake,
                                 {data, length},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))},
                                 Cond::O,
                                 bundle});
                emit(out, block.id,
                     Instruction{Opcode::FatStore,
                                 {},
                                 {reg(data), reg(length), mem(address, Width::B64)},
                                 Cond::O,
                                 bundle});
                if (source.result != nullptr &&
                    source.result->kind == typed_ssa::Type::Kind::FatRef)
                    copyMemory(out, block.id, sret_reg_, address, 16);
            } else if (op == typed_ssa::Opcode::FatrefLoad) {
                const auto bundle = carrierBundle(source, out, inst.carrier, true);
                value_bundle_[inst.results.at(0)] = bundle;
                const auto& value = out.bundles.at(bundle);
                const auto address = fatAddress(out, inst.results.at(0));
                emit(out, block.id,
                     Instruction{Opcode::FatLoad,
                                 {value.data, value.length},
                                 {mem(inst.operands.at(0), Width::B64)},
                                 Cond::O,
                                 bundle});
                emit(out, block.id,
                     Instruction{Opcode::FatStore,
                                 {},
                                 {reg(value.data), reg(value.length), mem(address, Width::B64)},
                                 Cond::O,
                                 bundle});
            } else if (op == typed_ssa::Opcode::FatrefStore) {
                const auto carrier =
                    inst.source_carrier != typed_ssa::kNoValue ? inst.source_carrier : inst.carrier;
                const auto bundle = carrierBundle(source, out, carrier);
                const auto& value = out.bundles.at(bundle);
                emit(out, block.id,
                     Instruction{
                         Opcode::FatStore,
                         {},
                         {reg(value.data), reg(value.length), mem(inst.operands.at(0), Width::B64)},
                         Cond::O,
                         bundle});
            } else if (op == typed_ssa::Opcode::FatrefData ||
                       op == typed_ssa::Opcode::FatrefLength) {
                const auto found = value_bundle_.find(inst.operands.at(0));
                if (found == value_bundle_.end())
                    fail("native fat reference lacks its value bundle");
                const auto& value = out.bundles.at(found->second);
                copy(out, block.id, inst.results.at(0),
                     reg(op == typed_ssa::Opcode::FatrefData ? value.data : value.length));
            } else if (op == typed_ssa::Opcode::CallDirect ||
                       op == typed_ssa::Opcode::CallIndirect) {
                if (inst.environment != typed_ssa::kNoValue)
                    throw Unsupported("closure call environments are deferred within M12");
                const typed_ssa::Function* callee = nullptr;
                typed_ssa::Function indirect_callee;
                const bool indirect = op == typed_ssa::Opcode::CallIndirect;
                if (indirect) {
                    indirect_callee.signature = source.values.at(inst.operands.at(0))->kind ==
                                                        typed_ssa::Type::Kind::Function
                                                    ? source.values.at(inst.operands.at(0))
                                                    : source.values.at(inst.operands.at(0))->pointee;
                    callee = &indirect_callee;
                } else {
                    callee = functionNamed(inst.callee);
                }
                if (callee == nullptr || callee->signature == nullptr)
                    fail("native call has no function signature");
                CallDesc call;
                call.symbol = indirect ? ""
                                       : callee->link_name.empty() ? callee->name
                                                                   : callee->link_name;
                call.indirect = indirect;
                call.private_linkage = !indirect &&
                                       std::any_of(source_.functions.begin(), source_.functions.end(),
                                                   [&](const typed_ssa::Function& function) {
                                                       return function.name == callee->name;
                                                   });
                const bool has_sret = inst.sret != typed_ssa::kNoValue;
                if (!has_sret && (inst.type->kind == typed_ssa::Type::Kind::Aggregate ||
                                  inst.type->kind == typed_ssa::Type::Kind::FatRef))
                    fail("native aggregate/fat-reference call requires sret");
                call.arguments = argumentLocations(*callee, has_sret, !call.private_linkage);
                call.has_result = !inst.results.empty();
                call.has_sret = has_sret;
                if (call.has_result) {
                    call.result_class =
                        floating(*source.values.at(inst.results.at(0))) ? RegClass::Xmm : machine::RegClass::Gpr;
                }
                std::vector<Operand> operands;
                if (indirect)
                    operands.push_back(reg(inst.operands.at(0)));
                else
                    operands.push_back(
                        Operand{Operand::Kind::Symbol, 0, 0, 0, 0, 0, Width::None, call.symbol});
                if (has_sret)
                    operands.push_back(reg(inst.sret));
                for (std::size_t index = indirect ? 1U : 0U; index < inst.operands.size(); ++index) {
                    const auto argument_type = source.values.at(inst.operands.at(index))->kind;
                    operands.push_back(argument_type == typed_ssa::Type::Kind::FatRef
                                           ? fatOperand(inst.operands.at(index))
                                           : reg(inst.operands.at(index)));
                }
                const auto result_width = call.has_result
                                              ? out.vregs.at(inst.results.at(0)).width
                                              : Width::None;
                Instruction instruction{Opcode::Call, inst.results, std::move(operands),
                                        Cond::O, 0, inst.source_location, result_width};
                instruction.call = std::move(call);
                instruction.call_clobbers = 0xFFFFU;
                emit(out, block.id, std::move(instruction));
            } else if (op == typed_ssa::Opcode::LifetimeStart ||
                       op == typed_ssa::Opcode::LifetimeEnd || op == typed_ssa::Opcode::DbgValue ||
                       op == typed_ssa::Opcode::DbgDeclare) {
                continue;
            } else {
                throw Unsupported("native opcode " + std::to_string(static_cast<unsigned>(op)) +
                                  " is deferred (calls/FP/aggregates belong to M12)");
            }
        }
        const auto& term = block.terminator;
        switch (term.kind) {
        case typed_ssa::TerminatorKind::Br:
            jump(out, block.id, term.target);
            break;
        case typed_ssa::TerminatorKind::CondBr:
            branch(out, block.id, reg(term.condition), Cond::Ne, term.true_target,
                   term.false_target);
            break;
        case typed_ssa::TerminatorKind::Ret: {
            const bool aggregate_return = source.result != nullptr &&
                                          source.result->kind == typed_ssa::Type::Kind::Aggregate;
            const bool fat_return =
                source.result != nullptr && source.result->kind == typed_ssa::Type::Kind::FatRef;
            if (fat_return) {
                if (term.value != typed_ssa::kNoValue)
                    copyMemory(out, block.id, sret_reg_,
                               fat_addresses_.count(term.value)
                                   ? fat_addresses_.at(term.value)
                                   : term.value,
                               16);
            }
            if (aggregate_return || fat_return) {
                const auto result = newReg(out, machine::RegClass::Gpr, Width::B64);
                copy(out, block.id, result, reg(sret_reg_));
                out.blocks.at(block.id).terminator =
                    Terminator{Terminator::Kind::Return, 0, 0, 0, reg(result)};
                break;
            }
            out.blocks.at(block.id).terminator = Terminator{
                Terminator::Kind::Return, 0, 0, 0,
                aggregate_return || term.value == typed_ssa::kNoValue
                    ? imm(0)
                    : valueReg(source, out, term.value)};
            break;
        }
        case typed_ssa::TerminatorKind::CallNoreturnDirect:
        case typed_ssa::TerminatorKind::CallNoreturnIndirect: {
            const bool indirect =
                term.kind == typed_ssa::TerminatorKind::CallNoreturnIndirect;
            const typed_ssa::Function* callee =
                indirect ? nullptr : functionNamed(term.callee_name);
            typed_ssa::Function indirect_callee;
            if (indirect) {
                indirect_callee.signature =
                    source.values.at(term.callee)->kind == typed_ssa::Type::Kind::Function
                        ? source.values.at(term.callee)
                        : source.values.at(term.callee)->pointee;
                callee = &indirect_callee;
            }
            if (callee == nullptr || callee->signature == nullptr)
                fail("native noreturn call has no function signature");
            const auto locations = argumentLocations(*callee, false, !indirect && !std::any_of(
                source_.functions.begin(), source_.functions.end(),
                [&](const typed_ssa::Function& function) {
                    return function.name == term.callee_name;
                }));
            std::vector<Operand> operands;
            operands.push_back(indirect ? reg(term.callee)
                                        : Operand{Operand::Kind::Symbol, 0, 0, 0, 0, 0,
                                                  Width::None, term.callee_name});
            for (std::size_t index = 0; index < term.arguments.size(); ++index) {
                const auto argument = term.arguments.at(index);
                operands.push_back(source.values.at(argument)->kind ==
                                           typed_ssa::Type::Kind::FatRef
                                       ? fatOperand(argument)
                                       : reg(argument));
            }
            Instruction instruction{Opcode::Call, {}, std::move(operands), Cond::O, 0,
                                    term.source_location, Width::None};
            instruction.call = CallDesc{term.callee_name, locations,
                                        machine::RegClass::Gpr, false, false,
                                        !indirect && !std::any_of(
                                            source_.functions.begin(), source_.functions.end(),
                                            [&](const typed_ssa::Function& function) {
                                                return function.name == term.callee_name;
                                            }),
                                        indirect};
            instruction.call_clobbers = 0xFFFFU;
            emit(out, block.id, std::move(instruction));
            out.blocks.at(block.id).terminator = Terminator{Terminator::Kind::Trap};
            break;
        }
        case typed_ssa::TerminatorKind::Trap:
            out.blocks.at(block.id).terminator = Terminator{Terminator::Kind::Trap};
            break;
        default:
            throw Unsupported("native call/switch terminators are deferred to M12");
        }
    }

    void lowerDivision(Function& out, std::uint32_t block_id, const typed_ssa::Instruction& inst) {
        const auto lhs = inst.operands.at(0), rhs = inst.operands.at(1);
        const auto result_width = out.vregs.at(inst.results.at(0)).width;
        const auto width = result_width == Width::B64 ? Width::B64 : Width::B32;
        const auto widen = [&](std::uint32_t source) {
            if (out.vregs.at(source).width == width)
                return source;
            const auto extended = newReg(out, machine::RegClass::Gpr, width);
            emit(out, block_id, Instruction{Opcode::Movzx, {extended}, {reg(source)}});
            return extended;
        };
        const auto division_lhs = widen(lhs);
        const auto division_rhs = widen(rhs);
        const bool signed_div = inst.opcode == typed_ssa::Opcode::SdivChecked ||
                                inst.opcode == typed_ssa::Opcode::SremChecked;
        const auto safe_lhs = newReg(out, machine::RegClass::Gpr, width);
        const auto safe_rhs = newReg(out, machine::RegClass::Gpr, width);
        const auto one = newReg(out, machine::RegClass::Gpr, width);
        const auto zero = newReg(out, machine::RegClass::Gpr, Width::B8);
        const auto invalid = newReg(out, machine::RegClass::Gpr, Width::B8);
        copy(out, block_id, one, imm(1));
        emit(out, block_id,
             Instruction{Opcode::Cmp, {}, {reg(division_rhs), imm(0)}, Cond::O, 0, "", width});
        emit(out, block_id, Instruction{Opcode::Setcc, {zero}, {}, Cond::E});
        emit(out, block_id,
             Instruction{Opcode::Cmov, {safe_rhs}, {reg(division_rhs), reg(one)}, Cond::E});
        if (signed_div) {
            const auto is_min = newReg(out, machine::RegClass::Gpr, Width::B8);
            const auto is_neg_one = newReg(out, machine::RegClass::Gpr, Width::B8);
            const auto overflow = newReg(out, machine::RegClass::Gpr, Width::B8);
            const auto zero_value = newReg(out, machine::RegClass::Gpr, width);
            copy(out, block_id, zero_value, imm(0));
            emit(out, block_id,
                 Instruction{
                     Opcode::Cmp,
                     {},
                     {reg(division_lhs), imm(width == Width::B32 ? -2147483647LL - 1 : INT64_MIN)},
                     Cond::O,
                     0,
                     "",
                     width});
            emit(out, block_id, Instruction{Opcode::Setcc, {is_min}, {}, Cond::E});
            emit(out, block_id,
                 Instruction{Opcode::Cmp, {}, {reg(division_rhs), imm(-1)}, Cond::O, 0, "", width});
            emit(out, block_id, Instruction{Opcode::Setcc, {is_neg_one}, {}, Cond::E});
            emit(out, block_id,
                 Instruction{Opcode::And, {overflow}, {reg(is_min), reg(is_neg_one)}});
            emit(out, block_id,
                 Instruction{Opcode::Cmp, {}, {reg(overflow), imm(0)}, Cond::O, 0, "", Width::B8});
            emit(out, block_id,
                 Instruction{
                     Opcode::Cmov, {safe_lhs}, {reg(division_lhs), reg(zero_value)}, Cond::Ne});
            emit(out, block_id, Instruction{Opcode::Or, {invalid}, {reg(zero), reg(overflow)}});
        } else {
            copy(out, block_id, invalid, reg(zero));
        }
        emitOperation(out, block_id, inst, signed_div ? safe_lhs : division_lhs, safe_rhs,
                      signed_div, result_width);
        emit(out, block_id, Instruction{Opcode::Xor, {inst.results.at(1)}, {reg(invalid), imm(1)}});
    }

    void emitOperation(Function& out, std::uint32_t block_id, const typed_ssa::Instruction& inst,
                       std::uint32_t lhs, std::uint32_t rhs, bool signed_div, Width result_width) {
        const auto width = out.vregs.at(lhs).width;
        const auto raw_result = newReg(out, machine::RegClass::Gpr, width);
        if (signed_div)
            emit(out, block_id, Instruction{Opcode::Cqo, {}, {reg(lhs)}, Cond::O, 0, "", width});
        emit(out, block_id,
             Instruction{signed_div ? Opcode::Idiv : Opcode::Div,
                         {raw_result},
                         {reg(lhs), reg(rhs)},
                         inst.opcode == typed_ssa::Opcode::SremChecked ||
                                 inst.opcode == typed_ssa::Opcode::UremChecked
                             ? Cond::E
                             : Cond::Ne,
                         0,
                         "",
                         width});
        if (result_width == width)
            copy(out, block_id, inst.results.at(0), reg(raw_result));
        else
            emit(out, block_id,
                 Instruction{Opcode::Trunc, {inst.results.at(0)}, {reg(raw_result)}});
    }
};

const char* r32(Width width, unsigned index) {
    if (width == Width::B64)
        return index == 0 ? "rax" : index == 1 ? "rcx" : index == 2 ? "rdx" : "r10";
    if (width == Width::B32)
        return index == 0 ? "eax" : index == 1 ? "ecx" : index == 2 ? "edx" : "r10d";
    if (width == Width::B16)
        return index == 0 ? "ax" : index == 1 ? "cx" : index == 2 ? "dx" : "r10w";
    return index == 0 ? "al" : index == 1 ? "cl" : index == 2 ? "dl" : "r10b";
}
const char* ptr(Width width) {
    return width == Width::B64   ? "qword"
           : width == Width::B32 ? "dword"
           : width == Width::B16 ? "word"
                                 : "byte";
}
std::string label(const Function& function, std::uint32_t block) {
    return ".L" + function.name + "_b" + std::to_string(block);
}
std::int64_t home(const Function& function, const std::uint32_t id) {
    if (function.layout) {
        const auto& slots = function.layout->slot;
        if (id < slots.size() && slots.at(id) >= 0) {
            return slots.at(id) - function.layout->frame_size;
        }
        const auto& units = function.layout->unit;
        if (id < units.size()) {
            const auto unit = units.at(id);
            if (unit < 0) {
                return -48 - 8 * (static_cast<std::int64_t>(id) + 1);
            }
            const auto& saved = function.layout->saved;
            if (static_cast<std::size_t>(unit) < saved.size() &&
                saved.at(static_cast<std::size_t>(unit)) > 0) {
                return saved.at(static_cast<std::size_t>(unit)) -
                       function.layout->frame_size;
            }
        }
    }
    return -48 - 8 * (static_cast<std::int64_t>(id) + 1);
}
std::string offset(const std::int64_t value) {
    return value == 0 ? "" : value < 0 ? "-" + std::to_string(-value) : "+" + std::to_string(value);
}
std::int16_t unitIndex(const Function& function, std::uint32_t id) {
    if (!function.layout || id >= function.layout->unit.size()) {
        return -1;
    }
    return function.layout->unit.at(id);
}
const char* unitGpr(std::int16_t unit, Width width) {
    static const char* names64[] = {"rbx", "r12", "r13", "r14", "r15"};
    static const char* names32[] = {"ebx", "r12d", "r13d", "r14d", "r15d"};
    static const char* names8[] = {"bl", "r12b", "r13b", "r14b", "r15b"};
    if (unit < 0 || unit >= 5) {
        return nullptr;
    }
    return width == Width::B8 ? names8[unit] : width == Width::B32 ? names32[unit] : names64[unit];
}
const char* unitXmm(std::int16_t unit) {
    if (unit < 5 || unit >= 19) {
        return nullptr;
    }
    static const char* names[] = {"xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8",
                                  "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"};
    return names[unit - 5];
}

Program lowerPseudos(const Program& program) {
    Program lowered = program;
    for (Function& function : lowered.functions) {
        for (Block& block : function.blocks) {
            for (Instruction& inst : block.instructions) {
                if (inst.opcode == Opcode::FrameAddr ||
                    (inst.opcode == Opcode::Copy &&
                     inst.operands.at(0).kind == Operand::Kind::FrameAddress)) {
                    inst.opcode = Opcode::Lea;
                } else if (inst.opcode == Opcode::Copy) {
                    inst.opcode = function.vregs.at(inst.defs.at(0)).reg_class == RegClass::Xmm
                                      ? Opcode::Fmov
                                      : Opcode::Mov;
                }
            }
        }
    }
    return lowered;
}

Width resultWidth(const Function& function) {
    const std::string& type = function.result_type;
    if (type == "unit" || type == "never")
        return Width::None;
    if (type == "bool" || type == "char" || type == "u8")
        return Width::B8;
    if (type == "u64" || type == "usize" || type.starts_with("*mut ") ||
        type.starts_with("*const ")) {
        return Width::B64;
    }
    return Width::B32;
}

class Emitter {
  public:
    std::string run(const Program& program, bool hosted, const bool debug_info) {
        const Program lowered = lowerPseudos(program);
        try {
            machine::verify(lowered);
        } catch (const std::runtime_error& error) {
            fail(std::string("lowered machine verification failed: ") + error.what() + "\n" +
                 machine::text(lowered));
        }
        for (const auto& function : lowered.functions)
            emit(function, debug_info);
        if (hosted) {
            const auto entry = mangle("main");
            out_ << ".text\n.globl main\n.type main,@function\nmain:\n  sub rsp, 8\n  call "
                 << entry << "\n  add rsp, 8\n  ret\n.size main, .-main\n";
        }
        out_ << ".section .note.GNU-stack,\"\",@progbits\n";
        return out_.str();
    }

  private:
    std::ostringstream out_;
    std::unordered_map<std::uint32_t, Width> destWidths_;
    std::uint32_t select_id_ = 0;

    void load(const Function& function, const Operand& operand, Width reg_width,
              unsigned scratch = 0) {
        const char* target = r32(reg_width, scratch);
        if (operand.kind == Operand::Kind::VReg) {
            const auto unit = unitIndex(function, operand.reg);
            if (const char* name = unitGpr(unit, reg_width)) {
                out_ << "  mov " << target << ", " << name << '\n';
            } else {
                out_ << "  mov " << target << ", " << ptr(reg_width) << " ptr [rbp"
                     << offset(home(function, operand.reg)) << "]\n";
            }
        } else if (operand.kind == Operand::Kind::Immediate) {
            if (reg_width == Width::B64 &&
                (operand.immediate > INT32_MAX || operand.immediate < INT32_MIN))
                out_ << "  movabs " << target << ", " << operand.immediate << '\n';
            else
                out_ << "  mov " << target << ", " << operand.immediate << '\n';
        } else if (operand.kind == Operand::Kind::Memory) {
            load(function, reg(operand.base), Width::B64, 2);
            out_ << "  mov " << target << ", " << ptr(operand.width) << " ptr [rdx"
                 << offset(operand.offset) << "]\n";
        } else if (operand.kind == Operand::Kind::FrameAddress) {
            out_ << "  lea " << target << ", [rbp" << offset(frameOffset(function, operand.frame))
                 << "]\n";
        } else
            fail("assembly operand cannot be loaded");
    }
    std::int64_t frameOffset(const Function& function, std::uint32_t id) {
        if (function.layout && id < function.layout->object.size() &&
            function.layout->object.at(id) > 0) {
            return function.layout->object.at(id);
        }
        std::int64_t value = -48 - 8 * static_cast<std::int64_t>(function.vregs.size());
        for (std::uint32_t index = 0; index <= id; ++index) {
            const auto size = static_cast<std::int64_t>(function.frame.at(index).size);
            value -= std::max<std::int64_t>(16, (size + 15) - (size + 15) % 16);
        }
        return value;
    }
    void store(const Function& function, std::uint32_t dest, Width reg_width, unsigned scratch = 0) {
        if (const char* name = unitGpr(unitIndex(function, dest), reg_width)) {
            out_ << "  mov " << name << ", " << r32(reg_width, scratch) << '\n';
        } else {
            out_ << "  mov " << ptr(reg_width) << " ptr [rbp" << offset(home(function, dest))
                 << "], " << r32(reg_width, scratch) << '\n';
        }
    }
    void loadX(const Function& function, const Operand& operand, unsigned scratch) {
        if (operand.kind == Operand::Kind::VReg) {
            const auto width = function.vregs.at(operand.reg).width;
            const auto unit = unitIndex(function, operand.reg);
            if (const char* name = unitXmm(unit)) {
                out_ << "  mov" << (width == Width::B64 ? "sd" : "ss") << " xmm" << scratch
                     << ", " << name << '\n';
            } else {
                out_ << "  mov" << (width == Width::B64 ? "sd" : "ss") << " xmm" << scratch
                     << ", [rbp" << offset(home(function, operand.reg)) << "]\n";
            }
        } else if (operand.kind == Operand::Kind::Immediate) {
            out_ << "  movabs rcx, " << operand.immediate << '\n';
            out_ << "  movq xmm" << scratch << ", rcx\n";
        } else if (operand.kind == Operand::Kind::Memory) {
            load(function, reg(operand.base), Width::B64, 2);
            out_ << "  mov" << (operand.width == Width::B64 ? "sd" : "ss") << " xmm"
                 << scratch << ", [rdx" << offset(operand.offset) << "]\n";
        } else
            fail("assembly XMM operand cannot be loaded");
    }
    void storeX(const Function& function, const Operand& operand, unsigned scratch) {
        load(function, reg(operand.base), Width::B64, 2);
        out_ << "  mov" << (operand.width == Width::B64 ? "sd" : "ss") << " ptr [rdx"
             << offset(operand.offset) << "], xmm" << scratch << '\n';
    }
    void storeX(const Function& function, std::uint32_t dest, unsigned scratch) {
        const auto width = destWidths_.at(dest);
        if (const char* name = unitXmm(unitIndex(function, dest))) {
            out_ << "  mov" << (width == Width::B64 ? "sd" : "ss") << " " << name << ", xmm"
                 << scratch << '\n';
        } else {
            out_ << "  mov" << (width == Width::B64 ? "sd" : "ss") << " [rbp"
                 << offset(home(function, dest)) << "], xmm" << scratch << '\n';
        }
    }
    void selectFunction(const Function& function) {
        destWidths_.clear();
        for (const auto& value : function.vregs)
            destWidths_[value.id] = value.width;
    }
    void emit(const Function& function, const bool debug_info) {
        static const std::unordered_map<std::string, std::uint32_t> reserved_files = {
            {"main", 1}, {"bundled:core", 2}, {"bundled:math", 3},
            {"bundled:alloc", 4}, {"bundled:fmt", 5}};
        const auto reserved = reserved_files.find(function.file);
        const std::uint32_t file_number =
            reserved != reserved_files.end() ? reserved->second : 1;
        if (debug_info && !function.file.empty()) {
            out_ << ".file " << file_number << " \"" << function.file << "\"\n";
        }
        selectFunction(function);
        std::int64_t frame_size = function.layout
                                      ? function.layout->frame_size
                                      : 48 + 8 * static_cast<std::int64_t>(function.vregs.size());
        if (!function.layout) {
            for (const auto& object : function.frame) {
                const auto size = static_cast<std::int64_t>(object.size);
                frame_size += std::max<std::int64_t>(16, (size + 15) - (size + 15) % 16);
            }
            frame_size += 15;
            frame_size -= frame_size % 16;
        }
        static const char* saved64[] = {"rbx", "r12", "r13", "r14", "r15"};
        std::uint32_t saved_count = 0;
        if (function.layout) {
            for (std::size_t unit = 0; unit < function.layout->saved.size(); ++unit) {
                if (function.layout->saved.at(unit) > 0) {
                    ++saved_count;
                }
            }
        }
        out_ << ".intel_syntax noprefix\n.text\n";
        out_ << ".globl " << mangle(function.name) << "\n.type "
             << mangle(function.name) << ", @function\n"
             << mangle(function.name) << ":\n";
        if (debug_info && function.source_line != 0 && !function.file.empty()) {
            out_ << "  .loc " << file_number << " " << function.source_line << " 1\n";
        }
        out_ << "  push rbp\n";
        out_ << "  .cfi_startproc\n  .cfi_def_cfa_offset 16\n"
             << "  .cfi_offset 6, -16\n";
        if (function.layout) {
            std::uint32_t pushed = 0;
            for (std::size_t unit = 0; unit < function.layout->saved.size(); ++unit) {
                if (function.layout->saved.at(unit) > 0) {
                    ++pushed;
                    out_ << "  push " << saved64[unit] << '\n'
                         << "  .cfi_def_cfa_offset " << 16 + 8 * pushed << '\n'
                         << "  .cfi_offset " << (unit == 0 ? 3 : 12 + unit - 1) << ", -"
                         << 16 + 8 * pushed << '\n';
                }
            }
        }
        out_ << "  mov rbp, rsp\n  .cfi_def_cfa_register 6\n";
        out_ << "  sub rsp, "
             << frame_size + static_cast<std::int64_t>(saved_count % 2U) * 8 << '\n';
        std::vector<const Block*> blocks;
        if (function.layout && !function.layout->block_order.empty()) {
            for (const std::uint32_t id : function.layout->block_order) {
                const auto found = std::find_if(function.blocks.begin(), function.blocks.end(),
                                                [&](const Block& block) { return block.id == id; });
                if (found != function.blocks.end()) {
                    blocks.push_back(&*found);
                }
            }
        } else {
            for (const auto& block : function.blocks) {
                blocks.push_back(&block);
            }
        }
        for (std::size_t index = 0; index < blocks.size(); ++index) {
            const Block& block = *blocks.at(index);
            const std::uint32_t next = index + 1 < blocks.size() ? blocks.at(index + 1)->id
                                                                 : UINT32_MAX;
            out_ << label(function, block.id) << ":\n";
            for (const auto& inst : block.instructions)
                emitInst(function, inst);
            const auto& term = block.terminator;
            if (term.kind == Terminator::Kind::Jump) {
                if (term.target != next) {
                    out_ << "  jmp " << label(function, term.target) << '\n';
                }
            } else if (term.kind == Terminator::Kind::Branch) {
                const auto condition_width = function.vregs.at(term.value.reg).width;
                load(function, term.value, condition_width, 0);
                out_ << "  cmp " << r32(condition_width, 0) << ", 0\n";
                if (term.false_target == next) {
                    out_ << "  j" << condName(term.condition) << ' '
                         << label(function, term.true_target) << '\n';
                } else if (term.true_target == next) {
                    out_ << "  j" << condName(invertCond(term.condition)) << ' '
                         << label(function, term.false_target) << '\n';
                } else {
                    out_ << "  j" << condName(term.condition) << ' '
                         << label(function, term.true_target) << "\n  jmp "
                         << label(function, term.false_target) << '\n';
                }
            } else if (term.kind == Terminator::Kind::Return) {
                if (function.result_type == "unit")
                    out_ << "  xor eax, eax\n";
                else if (function.result_type == "f32" || function.result_type == "f64")
                    loadX(function, term.value, 0);
                else
                    load(function, term.value, resultWidth(function), 0);
                out_ << "  mov rsp, rbp\n  .cfi_def_cfa_register 7\n";
                if (function.layout) {
                    std::uint32_t remaining = saved_count;
                    for (std::size_t unit = function.layout->saved.size(); unit-- > 0;) {
                        if (function.layout->saved.at(unit) > 0) {
                            --remaining;
                            out_ << "  pop " << saved64[unit] << '\n'
                                 << "  .cfi_def_cfa_offset " << 16 + 8 * remaining << '\n'
                                 << "  .cfi_restore " << (unit == 0 ? 3 : 12 + unit - 1)
                                 << '\n';
                        }
                    }
                }
                out_ << "  pop rbp\n  .cfi_def_cfa_offset 8\n  .cfi_restore 6\n  ret\n";
            } else
                out_ << "  call langc_rt_trap@PLT\n  ud2\n";
        }
        out_ << "  .cfi_endproc\n.size " << mangle(function.name) << ", .-" << mangle(function.name) << '\n';
    }
    void emitInst(const Function& function, const Instruction& inst) {
        const Width w = inst.width != Width::None ? inst.width
                        : inst.defs.empty()       ? Width::B64
                                                  : function.vregs.at(inst.defs.at(0)).width;
        switch (inst.opcode) {
        case Opcode::Copy:
        case Opcode::FrameAddr:
            fail("machine pseudo was not lowered before assembly");
        case Opcode::Mov:
        case Opcode::Lea:
            if (inst.opcode == Opcode::Lea &&
                inst.operands.at(0).kind == Operand::Kind::Symbol)
                out_ << "  lea rax, [rip+" << inst.operands.at(0).symbol << "]\n";
            else
                load(function, inst.operands.at(0), w);
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Fmov:
            loadX(function, inst.operands.at(0), 0);
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Movzx:
        case Opcode::Movsx: {
            const Width source = inst.operands.at(0).kind == Operand::Kind::VReg
                                     ? function.vregs.at(inst.operands.at(0).reg).width
                                     : inst.operands.at(0).width;
            load(function, inst.operands.at(0), source);
            out_ << "  mov" << (inst.opcode == Opcode::Movsx ? "sx" : "zx") << ' ' << r32(w, 0)
                 << ", " << r32(source, 0) << '\n';
            store(function, inst.defs.at(0), w);
        } break;
        case Opcode::Trunc: {
            const Width source = function.vregs.at(inst.operands.at(0).reg).width;
            load(function, inst.operands.at(0), source);
            store(function, inst.defs.at(0), w);
        } break;
        case Opcode::Load:
            if (function.vregs.at(inst.defs.at(0)).reg_class == RegClass::Xmm) {
                loadX(function, inst.operands.at(0), 0);
                storeX(function, inst.defs.at(0), 0);
            } else {
                load(function, inst.operands.at(0), w);
                store(function, inst.defs.at(0), w);
            }
            break;
        case Opcode::Store:
            if (function.vregs.at(inst.operands.at(0).reg).reg_class == RegClass::Xmm) {
                loadX(function, inst.operands.at(0), 0);
                storeX(function, inst.operands.at(1), 0);
            } else {
                load(function, inst.operands.at(0), inst.operands.at(1).width);
                load(function, reg(inst.operands.at(1).base), Width::B64, 2);
            out_ << "  mov " << ptr(inst.operands.at(1).width) << " ptr [rdx"
                 << offset(inst.operands.at(1).offset) << "], " << r32(inst.operands.at(1).width, 0)
                 << '\n';
            }
            break;
        case Opcode::Add:
        case Opcode::Sub:
        case Opcode::Imul:
        case Opcode::And:
        case Opcode::Or:
        case Opcode::Xor:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  "
                 << (inst.opcode == Opcode::Add    ? "add"
                     : inst.opcode == Opcode::Sub  ? "sub"
                     : inst.opcode == Opcode::Imul ? "imul"
                     : inst.opcode == Opcode::And  ? "and"
                     : inst.opcode == Opcode::Or   ? "or"
                                                   : "xor")
                 << ' ' << r32(w, 0) << ", " << r32(w, 1) << '\n';
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Neg:
        case Opcode::Not:
            load(function, inst.operands.at(0), w);
            out_ << "  " << (inst.opcode == Opcode::Neg ? "neg" : "not") << ' ' << r32(w, 0)
                 << '\n';
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Cmp:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  cmp " << r32(w, 0) << ", " << r32(w, 1) << '\n';
            break;
        case Opcode::Test:
            load(function, inst.operands.at(0), w, 3);
            load(function, inst.operands.at(1), w, 0);
            out_ << "  and " << r32(w, 3) << ", " << r32(w, 0) << '\n'
                 << "  cmp " << r32(w, 3) << ", 0\n";
            break;
        case Opcode::Setcc:
            // Avoid SETcc's destination-register false dependency.
            out_ << "  mov eax, 0\n  mov ecx, 1\n  cmov" << condName(inst.condition)
                 << " eax, ecx\n";
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Fconst:
            if (w == Width::B64) {
                out_ << "  movabs rcx, " << inst.operands.at(0).immediate << '\n';
                out_ << "  movq xmm0, rcx\n";
            } else {
                out_ << "  mov eax, " << inst.operands.at(0).immediate << '\n';
                out_ << "  movd xmm0, eax\n";
            }
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Fadd:
        case Opcode::Fsub:
        case Opcode::Fmul:
        case Opcode::Fdiv:
        case Opcode::Fcmp:
            loadX(function, inst.operands.at(0), 0);
            loadX(function, inst.operands.at(1), 1);
            out_ << "  "
                 << (inst.opcode == Opcode::Fadd    ? "add"
                     : inst.opcode == Opcode::Fsub  ? "sub"
                     : inst.opcode == Opcode::Fmul  ? "mul"
                     : inst.opcode == Opcode::Fdiv  ? "div"
                                                   : "ucomi")
                 << (w == Width::B64 ? "sd" : "ss") << " xmm0, xmm1\n";
            if (inst.opcode != Opcode::Fcmp)
                storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Fsqrt:
            loadX(function, inst.operands.at(0), 0);
            out_ << "  sqrt" << (w == Width::B64 ? "sd" : "ss") << " xmm0, xmm0\n";
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Fneg:
            loadX(function, inst.operands.at(0), 0);
            if (w == Width::B64) {
                out_ << "  movabs rcx, 0x8000000000000000\n  movq xmm1, rcx\n";
            } else {
                out_ << "  mov eax, 0x80000000\n  movd xmm1, eax\n";
            }
            out_ << "  xorps xmm0, xmm1\n";
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Cvtsi2ss:
        case Opcode::Cvtsi2sd:
            load(function, inst.operands.at(0), inst.width);
            out_ << "  cvtsi2" << (inst.opcode == Opcode::Cvtsi2sd ? "sd" : "ss") << " xmm0, "
                 << r32(inst.width, 0) << '\n';
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Cvttss2si:
        case Opcode::Cvttsd2si:
            loadX(function, inst.operands.at(0), 0);
            out_ << "  cvtt" << (inst.opcode == Opcode::Cvttsd2si ? "sd2si" : "ss2si") << ' '
                 << r32(w, 0) << ", xmm0\n";
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Cvtss2sd:
        case Opcode::Cvtsd2ss:
            loadX(function, inst.operands.at(0), 0);
            out_ << "  cvt" << (inst.opcode == Opcode::Cvtss2sd ? "ss2sd" : "sd2ss")
                 << " xmm0, xmm0\n";
            storeX(function, inst.defs.at(0), 0);
            break;
        case Opcode::Fselect: {
            load(function, inst.operands.at(0), Width::B8, 0);
            loadX(function, inst.operands.at(1), 0);
            loadX(function, inst.operands.at(2), 1);
            const auto id = select_id_++;
            out_ << "  cmp al, 0\n  jne .Lfselect_true_" << id << "\n"
                 << "  mov" << (w == Width::B64 ? "sd" : "ss") << " xmm0, xmm1\n"
                 << "  jmp .Lfselect_end_" << id << "\n.Lfselect_true_" << id << ":\n"
                 << ".Lfselect_end_" << id << ":\n";
            storeX(function, inst.defs.at(0), 0);
        } break;
        case Opcode::Cmov:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  cmov" << condName(inst.condition) << ' ' << r32(w, 0) << ", " << r32(w, 1)
                 << '\n';
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::Mul:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  mul " << r32(w, 1) << '\n';
            store(function, inst.defs.at(0), w);
            store(function, inst.defs.at(1), w, 2);
            break;
        case Opcode::Cqo:
            load(function, inst.operands.at(0), inst.width);
            out_ << (inst.width == Width::B64 ? "  cqo\n" : "  cdq\n");
            break;
        case Opcode::Idiv:
        case Opcode::Div:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            if (inst.opcode == Opcode::Div)
                out_ << "  xor " << r32(w, 2) << ", " << r32(w, 2) << '\n';
            out_ << "  " << (inst.opcode == Opcode::Div ? "div" : "idiv") << ' ' << r32(w, 1)
                 << '\n';
            store(function, inst.defs.at(0), w, inst.condition == Cond::E ? 2 : 0);
            break;
        case Opcode::Shl:
        case Opcode::Sar:
        case Opcode::Shr:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), Width::B32, 1);
            out_ << "  "
                 << (inst.opcode == Opcode::Shl   ? "shl"
                     : inst.opcode == Opcode::Sar ? "sar"
                                                  : "shr")
                 << ' ' << r32(w, 0) << ", cl\n";
            store(function, inst.defs.at(0), w);
            break;
        case Opcode::FatMake:
            load(function, inst.operands.at(0), Width::B64);
            store(function, inst.defs.at(0), Width::B64);
            load(function, inst.operands.at(1), Width::B64);
            store(function, inst.defs.at(1), Width::B64);
            break;
        case Opcode::FatLoad:
            load(function, reg(inst.operands.at(0).base), Width::B64, 2);
            out_ << "  mov rax, qword ptr [rdx" << offset(inst.operands.at(0).offset) << "]\n"
                 << "  mov rcx, qword ptr [rdx" << offset(inst.operands.at(0).offset) << "+8]\n";
            store(function, inst.defs.at(0), Width::B64);
            store(function, inst.defs.at(1), Width::B64, 1);
            break;
        case Opcode::FatStore:
            load(function, inst.operands.at(0), Width::B64);
            load(function, inst.operands.at(1), Width::B64, 1);
            load(function, reg(inst.operands.at(2).base), Width::B64, 2);
            out_ << "  mov qword ptr [rdx" << offset(inst.operands.at(2).offset) << "], rax\n"
                 << "  mov qword ptr [rdx" << offset(inst.operands.at(2).offset) << "+8], rcx\n";
            break;
        case Opcode::FatCopy:
            load(function, inst.operands.at(0), Width::B64);
            load(function, inst.operands.at(1), Width::B64, 1);
            store(function, inst.defs.at(0), Width::B64);
            store(function, inst.defs.at(1), Width::B64, 1);
            break;
        case Opcode::Param: {
            if (inst.bundle == 1) {
                const auto address = 16 + inst.operands.at(0).immediate;
                if (function.vregs.at(inst.defs.at(0)).reg_class == RegClass::Xmm) {
                    out_ << "  movss xmm0, dword ptr [rbp" << offset(address) << "]\n";
                    if (inst.width == Width::B64) {
                        out_ << "  movsd xmm0, qword ptr [rbp" << offset(address) << "]\n";
                    }
                } else {
                    out_ << "  mov rax, qword ptr [rbp" << offset(address) << "]\n";
                }
            } else if (function.vregs.at(inst.defs.at(0)).reg_class == RegClass::Xmm &&
                       inst.bundle == 0) {
                out_ << "  mov" << (inst.width == Width::B32 ? "ss dword" : "sd qword")
                     << " ptr [rbp" << offset(home(function, inst.defs.at(0))) << "], xmm"
                     << inst.operands.at(0).immediate << "\n";
                storeX(function, inst.defs.at(0),
                       static_cast<unsigned>(inst.operands.at(0).immediate));
            }
            if (function.vregs.at(inst.defs.at(0)).reg_class == RegClass::Xmm) {
                if (inst.bundle == 1) {
                    storeX(function, inst.defs.at(0), 0);
                }
            } else if (inst.bundle == 0) {
                static const char* names8[] = {"dil", "sil", "dl", "cl", "r8b", "r9b"};
                static const char* names32[] = {"edi", "esi", "edx", "ecx", "r8d", "r9d"};
                static const char* names64[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
                const char* name = inst.width == Width::B8
                                       ? names8[inst.operands.at(0).immediate]
                                       : (inst.width == Width::B32
                                              ? names32[inst.operands.at(0).immediate]
                                              : names64[inst.operands.at(0).immediate]);
                out_ << "  mov "
                     << (inst.width == Width::B8
                             ? "byte"
                             : (inst.width == Width::B32 ? "dword" : "qword"))
                     << " ptr [rbp" << offset(home(function, inst.defs.at(0))) << "], " << name << "\n";
                if (const char* destination =
                        unitGpr(unitIndex(function, inst.defs.at(0)), inst.width)) {
                    out_ << "  mov " << destination << ", " << name << '\n';
                }
            } else {
                store(function, inst.defs.at(0), inst.width);
            }
            break;
        }
        case Opcode::Call: {
            const CallDesc& call = *inst.call;
            std::size_t stack_size = 0;
            for (const CallArgument& argument : call.arguments) {
                if (argument.on_stack) {
                    stack_size = std::max<std::size_t>(
                        stack_size, static_cast<std::size_t>(argument.stack_offset) + 8U);
                }
            }
            stack_size = (stack_size + 15U) & ~std::size_t{15U};
            if (stack_size != 0) {
                out_ << "  sub rsp, " << stack_size << "\n";
            }
            static const char* gp8[] = {"dil", "sil", "dl", "cl", "r8b", "r9b"};
            static const char* gp32[] = {"edi", "esi", "edx", "ecx", "r8d", "r9d"};
            static const char* gp64[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
            for (std::size_t index = 0; index < call.arguments.size(); ++index) {
                const CallArgument& argument = call.arguments[index];
                if (argument.omitted) {
                    continue;
                }
                const Operand& value = inst.operands.at(index + 1);
                const auto width = function.vregs.at(value.reg).width;
                if (argument.fat_descriptor && argument.on_stack) {
                    load(function, value, Width::B64, 0);
                    out_ << "  mov qword ptr [rsp+" << argument.stack_offset << "], rax\n";
                    continue;
                }
                if (argument.on_stack) {
                    if (argument.reg_class == RegClass::Xmm) {
                        loadX(function, value, 0);
                        out_ << "  movsd qword ptr [rsp+" << argument.stack_offset << "], xmm0\n";
                    } else {
                        load(function, value, width);
                        out_ << "  mov qword ptr [rsp+" << argument.stack_offset << "], rax\n";
                    }
                    continue;
                }
                if (argument.reg_class == RegClass::Xmm) {
                    loadX(function, value, static_cast<unsigned>(argument.register_index));
                } else if (argument.fat_descriptor) {
                    load(function, value, Width::B64);
                    out_ << "  mov " << gp64[argument.register_index] << ", rax\n";
                } else {
                    load(function, value, width);
                    const char* name = width == Width::B8
                                           ? gp8[argument.register_index]
                                           : (width == Width::B32 ? gp32[argument.register_index]
                                                                  : gp64[argument.register_index]);
                    out_ << "  mov " << name << ", " << r32(width, 0) << "\n";
                }
            }
            if (call.indirect) {
                load(function, inst.operands.at(0), Width::B64);
                out_ << "  call rax\n";
            } else {
                out_ << "  call " << (call.private_linkage ? mangle(call.symbol) : call.symbol)
                     << "@PLT\n";
            }
            if (stack_size != 0) {
                out_ << "  add rsp, " << stack_size << "\n";
            }
            if (call.has_result) {
                if (call.result_class == RegClass::Xmm) {
                    out_ << "  mov" << (inst.width == Width::B32 ? "ss dword" : "sd qword")
                         << " ptr [rbp" << offset(home(function, inst.defs.at(0))) << "], xmm0\n";
                } else {
                    store(function, inst.defs.at(0), inst.width);
                }
            }
            break;
        }
        case Opcode::Jmp:
        case Opcode::Jcc:
        case Opcode::Ret:
        case Opcode::Trap:
            fail("control-flow opcode in machine instruction list");
        }
    }
};
} // namespace

machine::Program select(const typed_ssa::Program& program) {
    return Selector(program).run();
}

std::string emitAssembly(const machine::Program& program, const bool hosted_entry,
                         const bool debug_info) {
    return Emitter().run(program, hosted_entry, debug_info);
}

std::string mangleFunction(const std::string& name) {
    return mangle(name);
}

} // namespace langc::backend
