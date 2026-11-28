#include "langc/backend/x86_64.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace langc::backend {
namespace {
using namespace machine;
using typed_ssa::Type;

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
    default:
        throw Unsupported("aggregate lowering is deferred to M12");
    }
}

Width width(const Type& type) {
    return scalarWidth(static_cast<std::uint8_t>(bytes(type)));
}
bool integer(const Type& type) {
    return type.kind == Type::Kind::I32 || type.kind == Type::Kind::U8 ||
           type.kind == Type::Kind::U32 || type.kind == Type::Kind::U64 ||
           type.kind == Type::Kind::Usize || type.kind == Type::Kind::Bool ||
           type.kind == Type::Kind::Char;
}
bool supportedScalar(const Type& type) {
    return integer(type) || type.kind == Type::Kind::Pointer;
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
            value.reg_class = RegClass::Gpr;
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
        const auto id = fresh ? makeBundle(out, newReg(out, RegClass::Gpr, Width::B64),
                                           newReg(out, RegClass::Gpr, Width::B64))
                              : makeBundle(out, found->data, found->length);
        carrier_bundle_[carrier] = id;
        return id;
    }

    Function lower(const typed_ssa::Function& source) {
        Function out;
        bundles_.clear();
        carrier_bundle_.clear();
        value_bundle_.clear();
        out.name = source.name;
        out.result_type = typed_ssa::typeName(*source.result);
        if (!source.parameters.empty())
            throw Unsupported("function parameters are deferred to M12");
        for (std::size_t id = 0; id < source.values.size(); ++id) {
            const auto& type = *source.values[id];
            if (type.kind != typed_ssa::Type::Kind::FatRef && !supportedScalar(type))
                throw Unsupported("unsupported native value type");
            newReg(out, RegClass::Gpr,
                   type.kind == typed_ssa::Type::Kind::FatRef ? Width::B64 : width(type));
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
                if (type.kind != typed_ssa::Type::Kind::FatRef && !supportedScalar(type))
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
                    const auto address = newReg(out, RegClass::Gpr, Width::B64);
                    phi_addresses[phi.dest] = address;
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
                    const auto address = newReg(out, RegClass::Gpr, Width::B64);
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
        for (const auto& block : source.blocks)
            lowerBlock(source, out, block, allocations);
        for (auto& block : out.blocks) {
            block.predecessors.clear();
            block.successors.clear();
        }
        for (auto& block : out.blocks) {
            const auto& term = block.terminator;
            if (term.kind == Terminator::Kind::Jump)
                block.successors.push_back(term.target);
            if (term.kind == Terminator::Kind::Branch) {
                block.successors.push_back(term.true_target);
                block.successors.push_back(term.false_target);
            }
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
                        const auto data = newReg(out, RegClass::Gpr, Width::B64);
                        const auto length_reg = newReg(out, RegClass::Gpr, Width::B64);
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
        verify(out);
        return out;
    }

    void lowerBlock(const typed_ssa::Function& source, Function& out, const typed_ssa::Block& block,
                    const std::unordered_map<std::uint32_t, std::uint32_t>& allocations) {
        for (const auto& inst : block.instructions) {
            const auto op = inst.opcode;
            if (op == typed_ssa::Opcode::Iconst || op == typed_ssa::Opcode::Bconst ||
                op == typed_ssa::Opcode::Charconst || op == typed_ssa::Opcode::Nullconst) {
                copy(out, block.id, inst.results.at(0),
                     imm(static_cast<std::int64_t>(inst.immediate)));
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
                    const auto lhs = newReg(out, RegClass::Gpr, multiply_width);
                    const auto rhs = newReg(out, RegClass::Gpr, multiply_width);
                    const auto low = newReg(out, RegClass::Gpr, multiply_width);
                    const auto high = newReg(out, RegClass::Gpr, multiply_width);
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
                const auto limit = newReg(out, RegClass::Gpr, Width::B32);
                const auto invalid = newReg(out, RegClass::Gpr, Width::B8);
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
                const auto scratch = newReg(out, RegClass::Gpr, width(*inst.type));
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
            } else if (op == typed_ssa::Opcode::Sext || op == typed_ssa::Opcode::Zext ||
                       op == typed_ssa::Opcode::Trunc) {
                emit(out, block.id,
                     Instruction{op == typed_ssa::Opcode::Sext ? Opcode::Movsx : Opcode::Movzx,
                                 {inst.results.at(0)},
                                 {reg(inst.operands.at(0))}});
            } else if (op == typed_ssa::Opcode::CharToInt || op == typed_ssa::Opcode::RefToRaw ||
                       op == typed_ssa::Opcode::PtrQualify) {
                copy(out, block.id, inst.results.at(0), reg(inst.operands.at(0)));
            } else if (op == typed_ssa::Opcode::FatrefMake) {
                const auto data = newReg(out, RegClass::Gpr, Width::B64);
                const auto length = newReg(out, RegClass::Gpr, Width::B64);
                const auto bundle = makeBundle(out, data, length);
                carrier_bundle_[inst.carrier] = bundle;
                value_bundle_[inst.results.at(0)] = bundle;
                emit(out, block.id,
                     Instruction{Opcode::FatMake,
                                 {data, length},
                                 {reg(inst.operands.at(0)), reg(inst.operands.at(1))},
                                 Cond::O,
                                 bundle});
            } else if (op == typed_ssa::Opcode::FatrefLoad) {
                const auto bundle = carrierBundle(source, out, inst.carrier, true);
                value_bundle_[inst.results.at(0)] = bundle;
                const auto& value = out.bundles.at(bundle);
                emit(out, block.id,
                     Instruction{Opcode::FatLoad,
                                 {value.data, value.length},
                                 {mem(inst.operands.at(0), Width::B64)},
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
        case typed_ssa::TerminatorKind::Ret:
            out.blocks.at(block.id).terminator = Terminator{
                Terminator::Kind::Return, 0, 0, 0,
                term.value == typed_ssa::kNoValue ? imm(0) : valueReg(source, out, term.value)};
            break;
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
            const auto extended = newReg(out, RegClass::Gpr, width);
            emit(out, block_id, Instruction{Opcode::Movzx, {extended}, {reg(source)}});
            return extended;
        };
        const auto division_lhs = widen(lhs);
        const auto division_rhs = widen(rhs);
        const bool signed_div = inst.opcode == typed_ssa::Opcode::SdivChecked ||
                                inst.opcode == typed_ssa::Opcode::SremChecked;
        const auto safe_lhs = newReg(out, RegClass::Gpr, width);
        const auto safe_rhs = newReg(out, RegClass::Gpr, width);
        const auto one = newReg(out, RegClass::Gpr, width);
        const auto zero = newReg(out, RegClass::Gpr, Width::B8);
        const auto invalid = newReg(out, RegClass::Gpr, Width::B8);
        copy(out, block_id, one, imm(1));
        emit(out, block_id,
             Instruction{Opcode::Cmp, {}, {reg(division_rhs), imm(0)}, Cond::O, 0, "", width});
        emit(out, block_id, Instruction{Opcode::Setcc, {zero}, {}, Cond::E});
        emit(out, block_id,
             Instruction{Opcode::Cmov, {safe_rhs}, {reg(division_rhs), reg(one)}, Cond::E});
        if (signed_div) {
            const auto is_min = newReg(out, RegClass::Gpr, Width::B8);
            const auto is_neg_one = newReg(out, RegClass::Gpr, Width::B8);
            const auto overflow = newReg(out, RegClass::Gpr, Width::B8);
            const auto zero_value = newReg(out, RegClass::Gpr, width);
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
        const auto raw_result = newReg(out, RegClass::Gpr, width);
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
    return "_L1M1_" + std::to_string(5) + "_" + hex("crate") + "F" + std::to_string(name.size()) +
           "_" + hex(name);
}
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
std::int64_t home(const std::uint32_t id) {
    return -8 * (static_cast<std::int64_t>(id) + 1);
}
std::string offset(const std::int64_t value) {
    return value == 0 ? "" : value < 0 ? "-" + std::to_string(-value) : "+" + std::to_string(value);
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
                    inst.opcode = Opcode::Mov;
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
    std::string run(const Program& program, bool hosted) {
        const Program lowered = lowerPseudos(program);
        machine::verify(lowered);
        for (const auto& function : lowered.functions)
            emit(function);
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

    void load(const Function& function, const Operand& operand, Width reg_width,
              unsigned scratch = 0) {
        const char* target = r32(reg_width, scratch);
        if (operand.kind == Operand::Kind::VReg) {
            out_ << "  mov " << target << ", " << ptr(reg_width) << " ptr [rbp"
                 << offset(home(operand.reg)) << "]\n";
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
        std::int64_t value = 8 * static_cast<std::int64_t>(function.vregs.size());
        for (std::uint32_t index = 0; index <= id; ++index) {
            value += 15;
            value -= value % 16;
            if (index == id)
                return -value;
            value += static_cast<std::int64_t>(function.frame.at(index).size);
        }
        return value;
    }
    void store(std::uint32_t dest, Width reg_width, unsigned scratch = 0) {
        out_ << "  mov " << ptr(reg_width) << " ptr [rbp" << offset(home(dest)) << "], "
             << r32(reg_width, scratch) << '\n';
    }
    void emit(const Function& function) {
        std::int64_t frame_size = 8 * static_cast<std::int64_t>(function.vregs.size());
        for (const auto& object : function.frame) {
            frame_size += 15;
            frame_size -= frame_size % 16;
            frame_size += static_cast<std::int64_t>(object.size);
        }
        frame_size += 15;
        frame_size -= frame_size % 16;
        out_ << ".intel_syntax noprefix\n.text\n.globl " << mangle(function.name) << "\n.type "
             << mangle(function.name) << ", @function\n"
             << mangle(function.name) << ":\n  push rbp\n  mov rbp, rsp\n  sub rsp, " << frame_size
             << '\n';
        for (const auto& block : function.blocks) {
            out_ << label(function, block.id) << ":\n";
            for (const auto& inst : block.instructions)
                emitInst(function, inst);
            const auto& term = block.terminator;
            if (term.kind == Terminator::Kind::Jump)
                out_ << "  jmp " << label(function, term.target) << '\n';
            else if (term.kind == Terminator::Kind::Branch) {
                const auto condition_width = function.vregs.at(term.value.reg).width;
                load(function, term.value, condition_width, 0);
                out_ << "  cmp " << r32(condition_width, 0) << ", 0\n"
                     << "  j" << condName(term.condition) << ' '
                     << label(function, term.true_target) << "\n  jmp "
                     << label(function, term.false_target) << '\n';
            } else if (term.kind == Terminator::Kind::Return) {
                if (function.result_type == "unit")
                    out_ << "  xor eax, eax\n";
                else
                    load(function, term.value, resultWidth(function), 0);
                out_ << "  mov rsp, rbp\n  pop rbp\n  ret\n";
            } else
                out_ << "  call langc_rt_trap@PLT\n  ud2\n";
        }
        out_ << ".size " << mangle(function.name) << ", .-" << mangle(function.name) << '\n';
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
            load(function, inst.operands.at(0), w);
            store(inst.defs.at(0), w);
            break;
        case Opcode::Movzx:
        case Opcode::Movsx: {
            const Width source = inst.operands.at(0).kind == Operand::Kind::VReg
                                     ? function.vregs.at(inst.operands.at(0).reg).width
                                     : inst.operands.at(0).width;
            load(function, inst.operands.at(0), source);
            out_ << "  mov" << (inst.opcode == Opcode::Movsx ? "sx" : "zx") << ' ' << r32(w, 0)
                 << ", " << r32(source, 0) << '\n';
            store(inst.defs.at(0), w);
        } break;
        case Opcode::Trunc: {
            const Width source = function.vregs.at(inst.operands.at(0).reg).width;
            load(function, inst.operands.at(0), source);
            store(inst.defs.at(0), w);
        } break;
        case Opcode::Load:
            load(function, inst.operands.at(0), w);
            store(inst.defs.at(0), w);
            break;
        case Opcode::Store:
            load(function, inst.operands.at(0), inst.operands.at(1).width);
            load(function, reg(inst.operands.at(1).base), Width::B64, 2);
            out_ << "  mov " << ptr(inst.operands.at(1).width) << " ptr [rdx"
                 << offset(inst.operands.at(1).offset) << "], " << r32(inst.operands.at(1).width, 0)
                 << '\n';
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
            store(inst.defs.at(0), w);
            break;
        case Opcode::Neg:
        case Opcode::Not:
            load(function, inst.operands.at(0), w);
            out_ << "  " << (inst.opcode == Opcode::Neg ? "neg" : "not") << ' ' << r32(w, 0)
                 << '\n';
            store(inst.defs.at(0), w);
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
            store(inst.defs.at(0), w);
            break;
        case Opcode::Cmov:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  cmov" << condName(inst.condition) << ' ' << r32(w, 0) << ", " << r32(w, 1)
                 << '\n';
            store(inst.defs.at(0), w);
            break;
        case Opcode::Mul:
            load(function, inst.operands.at(0), w);
            load(function, inst.operands.at(1), w, 1);
            out_ << "  mul " << r32(w, 1) << '\n';
            store(inst.defs.at(0), w);
            store(inst.defs.at(1), w, 2);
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
            store(inst.defs.at(0), w, inst.condition == Cond::E ? 2 : 0);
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
            store(inst.defs.at(0), w);
            break;
        case Opcode::FatMake:
            load(function, inst.operands.at(0), Width::B64);
            store(inst.defs.at(0), Width::B64);
            load(function, inst.operands.at(1), Width::B64);
            store(inst.defs.at(1), Width::B64);
            break;
        case Opcode::FatLoad:
            load(function, inst.operands.at(0), Width::B64, 2);
            out_ << "  mov rax, qword ptr [rdx" << offset(inst.operands.at(0).offset) << "]\n"
                 << "  mov rcx, qword ptr [rdx" << offset(inst.operands.at(0).offset) << "+8]\n";
            store(inst.defs.at(0), Width::B64);
            store(inst.defs.at(1), Width::B64, 1);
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
            store(inst.defs.at(0), Width::B64);
            store(inst.defs.at(1), Width::B64, 1);
            break;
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

std::string emitAssembly(const machine::Program& program, const bool hosted_entry) {
    return Emitter().run(program, hosted_entry);
}

} // namespace langc::backend
