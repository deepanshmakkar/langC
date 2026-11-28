#include "langc/backend/machine_ir.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace langc::machine {
namespace {

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

void require(bool condition, const std::string& message) {
    if (!condition) {
        fail(message);
    }
}

constexpr std::uint16_t R = Reg;
constexpr std::uint16_t M = Mem;
constexpr std::uint16_t I = Imm;
constexpr std::uint16_t S = Sym;
constexpr std::uint16_t F = Frame;
constexpr std::uint16_t BR = BlockRef;
constexpr std::uint16_t M2 = M << 6U;
constexpr std::uint16_t R2 = R << 6U;
constexpr std::uint16_t M4 = M << 12U;
constexpr std::uint16_t RRI = R | ((R | I) << 6U);

// Fixed-use bits: 1=CL, 2=RAX, 4=RDX. M11 has no calls, hence no clobber mask.
constexpr Descriptor kDescriptors[] = {
    {Opcode::Copy, "copy", 1, 1, R | I | M, 0, 0, false, false, false, false, false, false, 0,
     false, "copy"},
    {Opcode::Mov, "mov", 1, 1, R | I | M, 0, 0, false, false, false, false, false, false, 0, false,
     "none"},
    {Opcode::Lea, "lea", 1, 1, F, 0, 0, false, false, false, false, false, false, 0, false, "lea"},
    {Opcode::Movzx, "movzx", 1, 1, R | M, 0, 0, false, true, false, false, false, false},
    {Opcode::Movsx, "movsx", 1, 1, R | M, 0, 0, false, true, false, false, false, false},
    {Opcode::Trunc, "trunc", 1, 1, R, 0, 0, false, false, false, false, false, false, 1, false,
     "narrow_store"},
    {Opcode::Load, "load", 1, 1, M, 0, 0, false, true, false, false, false, false},
    {Opcode::Store, "store", 0, 2, R | M2, 0, 0, false, false, true, false, false, false},
    {Opcode::FrameAddr, "frame_addr", 1, 1, F, 0, 0, false, false, false, false, false, false},
    {Opcode::Add, "add", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Sub, "sub", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Imul, "imul", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Neg, "neg", 1, 1, R, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::And, "and", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Or, "or", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Xor, "xor", 1, 2, RRI, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Not, "not", 1, 1, R, 0, 0, false, false, false, false, true, false, 1, false},
    {Opcode::Cmp, "cmp", 0, 2, RRI, 0, 0, false, false, false, false, true, false},
    {Opcode::Test, "test", 0, 2, RRI, 0, 0, false, false, false, false, true, false, 0, false,
     "and_cmp"},
    {Opcode::Setcc, "setcc", 1, 0, 0, 0, 0, false, false, false, true, false, false, 0, false,
     "cmov"},
    {Opcode::Cmov, "cmov", 1, 2, R | R2, 0, 0, false, false, false, true, false, false, 1, false},
    {Opcode::Mul, "mul", 2, 2, R | R2, 2 | 4, 2 | 4, false, false, false, false, true, false},
    {Opcode::Cqo, "cqo", 0, 1, R, 2 | 4, 2 | 4, false, false, false, false, false, false},
    {Opcode::Idiv, "idiv", 1, 2, R | R2, 2 | 4, 2 | 4, true, false, false, false, true, false},
    {Opcode::Div, "div", 1, 2, R | R2, 2 | 4, 2 | 4, true, false, false, false, true, false},
    {Opcode::Shl, "shl", 1, 2, RRI, 1, 0, false, false, false, false, true, false, 1, true},
    {Opcode::Sar, "sar", 1, 2, RRI, 1, 0, false, false, false, false, true, false, 1, true},
    {Opcode::Shr, "shr", 1, 2, RRI, 1, 0, false, false, false, false, true, false, 1, true},
    {Opcode::FatMake, "fat_make", 2, 2, R | R2, 0, 0, false, false, false, false, false, false},
    {Opcode::FatLoad, "fat_load", 2, 1, M, 0, 0, false, true, false, false, false, false},
    {Opcode::FatStore, "fat_store", 0, 3, R | R2 | M4, 0, 0, false, false, true, false, false,
     false},
    {Opcode::FatCopy, "fat_copy", 2, 2, R | R2, 0, 0, false, false, false, false, false, false},
    {Opcode::Jmp, "jmp", 0, 1, BR, 0, 0, false, false, false, false, false, true},
    {Opcode::Jcc, "jcc", 0, 1, BR, 0, 0, false, false, false, true, false, true},
    {Opcode::Ret, "ret", 0, 1, R | I, 0, 0, false, false, false, false, false, true},
    {Opcode::Trap, "trap", 0, 0, 0, 0, 0, true, false, false, false, false, true},
};
static_assert(sizeof(kDescriptors) / sizeof(kDescriptors[0]) ==
              static_cast<std::size_t>(Opcode::Trap) + 1);

std::string widthName(Width width) {
    switch (width) {
    case Width::B8:
        return "gpr8";
    case Width::B16:
        return "gpr16";
    case Width::B32:
        return "gpr32";
    case Width::B64:
        return "gpr64";
    case Width::None:
        return "none";
    }
    return "invalid";
}

std::string operandText(const Operand& operand) {
    switch (operand.kind) {
    case Operand::Kind::VReg:
        return "%v" + std::to_string(operand.reg);
    case Operand::Kind::Immediate:
        return "$" + std::to_string(operand.immediate);
    case Operand::Kind::Memory:
        return "[" + widthName(operand.width) + " %v" + std::to_string(operand.base) +
               (operand.offset < 0 ? "-" : "+") + std::to_string(std::abs(operand.offset)) + "]";
    case Operand::Kind::Symbol:
        return "@" + operand.symbol;
    case Operand::Kind::FrameAddress:
        return "%frame" + std::to_string(operand.frame);
    case Operand::Kind::BlockRef:
        return "%block" + std::to_string(operand.reg);
    }
    return "<invalid>";
}

} // namespace

const char* condName(Cond condition) {
    switch (condition) {
    case Cond::O:
        return "o";
    case Cond::No:
        return "no";
    case Cond::B:
        return "b";
    case Cond::Ae:
        return "ae";
    case Cond::E:
        return "e";
    case Cond::Ne:
        return "ne";
    case Cond::Be:
        return "be";
    case Cond::A:
        return "a";
    case Cond::S:
        return "s";
    case Cond::Ns:
        return "ns";
    case Cond::P:
        return "p";
    case Cond::Np:
        return "np";
    case Cond::L:
        return "l";
    case Cond::Ge:
        return "ge";
    case Cond::Le:
        return "le";
    case Cond::G:
        return "g";
    }
    return "?";
}

Cond invertCond(Cond condition) {
    switch (condition) {
    case Cond::O:
        return Cond::No;
    case Cond::No:
        return Cond::O;
    case Cond::B:
        return Cond::Ae;
    case Cond::Ae:
        return Cond::B;
    case Cond::E:
        return Cond::Ne;
    case Cond::Ne:
        return Cond::E;
    case Cond::Be:
        return Cond::A;
    case Cond::A:
        return Cond::Be;
    case Cond::S:
        return Cond::Ns;
    case Cond::Ns:
        return Cond::S;
    case Cond::P:
        return Cond::Np;
    case Cond::Np:
        return Cond::P;
    case Cond::L:
        return Cond::Ge;
    case Cond::Ge:
        return Cond::L;
    case Cond::Le:
        return Cond::G;
    case Cond::G:
        return Cond::Le;
    }
    return condition;
}

const Descriptor& descriptor(Opcode opcode) {
    const auto index = static_cast<std::size_t>(opcode);
    require(index < sizeof(kDescriptors) / sizeof(kDescriptors[0]), "machine opcode out of range");
    require(kDescriptors[index].opcode == opcode, "machine descriptor table is not dense");
    return kDescriptors[index];
}

std::string descriptorText() {
    std::ostringstream out;
    out << "opcode\tdefs\tuses\tforms\tfixed_uses\tfixed_defs\ttrap\tread\twrite\tread_"
           "flags\twrite_flags\tterminator\ttied\tearly_"
           "clobber\tlegalizer\tlatency\tresources\ttest_id\n";
    for (const Descriptor& item : kDescriptors) {
        out << item.name << '\t' << static_cast<unsigned>(item.defs) << '\t'
            << static_cast<unsigned>(item.uses) << '\t' << item.forms << '\t'
            << static_cast<unsigned>(item.fixed_uses) << '\t'
            << static_cast<unsigned>(item.fixed_defs) << '\t' << item.may_trap << '\t'
            << item.reads_memory << '\t' << item.writes_memory << '\t' << item.reads_flags << '\t'
            << item.writes_flags << '\t' << item.terminator << '\t'
            << static_cast<unsigned>(item.tied) << '\t' << item.early_clobber << '\t'
            << item.legalizer << '\t' << item.latency << '\t' << item.resources << '\t'
            << item.test_id << '\n';
    }
    return out.str();
}

void verify(const Function& function) {
    std::unordered_map<std::uint32_t, const VReg*> vregs;
    for (const VReg& reg : function.vregs) {
        require(vregs.emplace(reg.id, &reg).second, "machine duplicate virtual register");
        require(reg.id < function.vregs.size(), "machine virtual register ID is not dense");
        require(reg.width != Width::None, "machine virtual register has no width");
        require(reg.reg_class == RegClass::Gpr, "machine invalid register class");
        if (reg.bundle != 0)
            require(reg.width == Width::B64, "machine fat reference component is not 64-bit");
    }
    std::unordered_map<std::uint32_t, const FrameObject*> frames;
    for (const FrameObject& frame : function.frame) {
        require(frames.emplace(frame.id, &frame).second, "machine duplicate frame index");
        require(frame.id < function.frame.size(), "machine frame index is not dense");
        require(frame.size != 0 && frame.alignment != 0 &&
                    (frame.alignment & (frame.alignment - 1)) == 0,
                "machine invalid frame object");
    }
    std::unordered_map<std::uint32_t, const FatBundle*> bundles;
    for (const FatBundle& bundle : function.bundles) {
        require(bundles.emplace(bundle.id, &bundle).second, "machine duplicate fat bundle");
        for (const std::uint32_t component : {bundle.data, bundle.length}) {
            const auto found = vregs.find(component);
            require(found != vregs.end() && found->second->reg_class == RegClass::Gpr &&
                        found->second->bundle == bundle.id && found->second->width == Width::B64,
                    "machine malformed fat bundle");
        }
        require(bundle.data != bundle.length, "machine fat bundle aliases its components");
    }
    require(function.entry < function.blocks.size() && !function.blocks.empty(),
            "machine entry out of range");
    std::unordered_map<std::uint32_t, std::size_t> blocks;
    for (std::size_t index = 0; index < function.blocks.size(); ++index) {
        require(function.blocks[index].id < function.blocks.size() &&
                    blocks.emplace(function.blocks[index].id, index).second,
                "machine duplicate or out-of-range block");
    }
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::size_t>> definitions;
    std::unordered_set<std::uint32_t> defined_bundles;
    const auto define = [&](std::uint32_t id, std::uint32_t block, std::size_t position) {
        require(vregs.contains(id), "machine definition of unknown virtual register");
        const auto prior = definitions.find(id);
        require(prior == definitions.end(),
                "machine virtual register has multiple definitions: %v" + std::to_string(id) +
                    " (blocks " +
                    std::to_string(prior == definitions.end() ? block : prior->second.first) +
                    " and " + std::to_string(block) + ")");
        definitions.emplace(id, std::make_pair(block, position));
    };
    for (const Block& block : function.blocks) {
        for (std::size_t position = 0; position < block.instructions.size(); ++position) {
            const Instruction& inst = block.instructions[position];
            const Descriptor& desc = descriptor(inst.opcode);
            require(inst.opcode < Opcode::Jmp, "machine control opcode must be a block terminator");
            require(inst.call_clobbers == 0, "machine calls are deferred to M12");
            require(inst.defs.size() == desc.defs,
                    "machine wrong def count for " + std::string(desc.name));
            require(desc.tied == 0 || (desc.tied <= desc.uses && inst.defs.size() == 1 &&
                                       inst.operands.at(0).kind == Operand::Kind::VReg),
                    "machine tied operand is not the first virtual-register use");
            require(!desc.early_clobber || desc.tied != 0,
                    "machine early clobber requires a tied operand");
            require(inst.operands.size() == desc.uses,
                    "machine wrong use count for " + std::string(desc.name));
            for (std::size_t index = 0; index < inst.operands.size(); ++index) {
                const Operand& operand = inst.operands[index];
                std::uint16_t form = 0;
                switch (operand.kind) {
                case Operand::Kind::VReg:
                    form = Reg;
                    break;
                case Operand::Kind::Immediate:
                    form = I;
                    break;
                case Operand::Kind::Memory:
                    form = M;
                    break;
                case Operand::Kind::Symbol:
                    form = S;
                    break;
                case Operand::Kind::FrameAddress:
                    form = F;
                    break;
                case Operand::Kind::BlockRef:
                    form = BlockRef;
                    break;
                }
                require((desc.forms & (form << (index * 6U))) != 0,
                        "machine illegal operand form for " + std::string(desc.name) + " operand " +
                            std::to_string(index) + " form " + std::to_string(form) + " forms " +
                            std::to_string(desc.forms));
                if (operand.kind == Operand::Kind::VReg) {
                    require(vregs.contains(operand.reg), "machine use of unknown virtual register");
                } else if (operand.kind == Operand::Kind::Memory) {
                    require(vregs.contains(operand.base),
                            "machine memory base is not a virtual register");
                    require(operand.width != Width::None, "machine memory operand has no width");
                } else if (operand.kind == Operand::Kind::FrameAddress) {
                    require(frames.contains(operand.frame), "machine frame index out of range");
                } else if (operand.kind == Operand::Kind::BlockRef) {
                    require(blocks.contains(operand.reg), "machine block reference out of range");
                }
            }
            Width operation_width = inst.width;
            if (operation_width == Width::None && !inst.defs.empty()) {
                operation_width = vregs.at(inst.defs.at(0))->width;
            }
            if (operation_width == Width::None && inst.opcode == Opcode::Store &&
                inst.operands.at(0).kind == Operand::Kind::VReg) {
                operation_width = vregs.at(inst.operands.at(0).reg)->width;
            }
            if (operation_width != Width::None) {
                for (const auto def : inst.defs) {
                    require(vregs.at(def)->width == operation_width,
                            "machine definition width disagrees with operation");
                }
            }
            const auto check_width = [&](const Operand& operand, Width expected) {
                if (operand.kind == Operand::Kind::VReg) {
                    require(vregs.at(operand.reg)->width == expected,
                            "machine operand width disagrees with operation");
                }
                if (operand.kind == Operand::Kind::Memory) {
                    require(operand.width == expected,
                            "machine memory width disagrees with operation");
                }
            };
            switch (inst.opcode) {
            case Opcode::Copy:
            case Opcode::Mov:
                require(operation_width != Width::None, "machine move has no width");
                if (inst.operands.at(0).kind != Operand::Kind::FrameAddress) {
                    check_width(inst.operands.at(0), operation_width);
                }
                break;
            case Opcode::Lea:
            case Opcode::FrameAddr:
                require(operation_width == Width::B64, "machine frame address must be 64-bit");
                break;
            case Opcode::Store: {
                require(operation_width != Width::None, "machine store has no width");
                check_width(inst.operands.at(0), operation_width);
                check_width(inst.operands.at(1), operation_width);
                break;
            }
            case Opcode::Setcc:
                require(operation_width == Width::B8, "machine condition result must be 8-bit");
                break;
            case Opcode::FatStore:
                require(inst.operands.at(0).kind == Operand::Kind::VReg &&
                            vregs.at(inst.operands.at(0).reg)->width == Width::B64 &&
                            inst.operands.at(2).kind == Operand::Kind::Memory &&
                            inst.operands.at(2).width == Width::B64,
                        "machine fat store width must be 64-bit");
                break;
            case Opcode::Cqo:
                require(operation_width == Width::B32 || operation_width == Width::B64,
                        "machine sign extension requires 32 or 64 bits");
                check_width(inst.operands.at(0), operation_width);
                break;
            case Opcode::Add:
            case Opcode::Sub:
            case Opcode::Imul:
            case Opcode::And:
            case Opcode::Or:
            case Opcode::Xor:
            case Opcode::Cmp:
            case Opcode::Test:
                require(operation_width != Width::None, "machine arithmetic has no width");
                for (const auto& operand : inst.operands)
                    check_width(operand, operation_width);
                break;
            case Opcode::Mul:
            case Opcode::Idiv:
            case Opcode::Div:
                require(operation_width == Width::B32 || operation_width == Width::B64,
                        "machine fixed multiply/divide requires 32 or 64 bits");
                for (const auto& operand : inst.operands)
                    check_width(operand, operation_width);
                break;
            case Opcode::Shl:
            case Opcode::Sar:
            case Opcode::Shr:
                require(operation_width != Width::None, "machine shift has no width");
                check_width(inst.operands.at(0), operation_width);
                check_width(inst.operands.at(1), Width::B32);
                break;
            case Opcode::Movzx:
            case Opcode::Movsx: {
                const Operand& source = inst.operands.at(0);
                const Width source_width =
                    source.kind == Operand::Kind::VReg ? vregs.at(source.reg)->width : source.width;
                require(source_width != Width::None && operation_width >= source_width,
                        "machine extension destination is narrower than its source");
                break;
            }
            case Opcode::Trunc: {
                const Width source_width = vregs.at(inst.operands.at(0).reg)->width;
                require(source_width > operation_width,
                        "machine truncation destination is not narrower than its source");
                break;
            }
            case Opcode::Load:
                check_width(inst.operands.at(0), operation_width);
                break;
            case Opcode::FatLoad:
                require(inst.operands.at(0).kind == Operand::Kind::Memory &&
                            inst.operands.at(0).width == Width::B64,
                        "machine fat load width must be 64-bit");
                break;
            case Opcode::FatMake:
            case Opcode::FatCopy:
                check_width(inst.operands.at(0), Width::B64);
                check_width(inst.operands.at(1), Width::B64);
                break;
            case Opcode::Neg:
            case Opcode::Not:
            case Opcode::Cmov:
                require(operation_width != Width::None, "machine unary operation has no width");
                for (const auto& operand : inst.operands)
                    check_width(operand, operation_width);
                break;
            default:
                break;
            }
            for (const std::uint32_t def : inst.defs) {
                define(def, block.id, position);
            }
            if (inst.opcode == Opcode::FatMake || inst.opcode == Opcode::FatLoad) {
                require(inst.defs.size() == 2 && bundles.contains(inst.bundle) &&
                            bundles.at(inst.bundle)->data == inst.defs[0] &&
                            bundles.at(inst.bundle)->length == inst.defs[1] &&
                            defined_bundles.insert(inst.bundle).second,
                        "machine fat reference is not one complete definition");
            } else if (inst.opcode == Opcode::FatStore || inst.opcode == Opcode::FatCopy) {
                const auto& bundle = bundles.at(inst.bundle);
                require(inst.operands.at(0).kind == Operand::Kind::VReg &&
                            inst.operands.at(1).kind == Operand::Kind::VReg &&
                            inst.operands.at(0).reg == bundle->data &&
                            inst.operands.at(1).reg == bundle->length,
                        "machine fat reference combines different bundles");
            }
        }
    }
    // Dominance, including unreachable blocks: a value must dominate every reachable use.
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> predecessors(
        function.blocks.size());
    std::vector<bool> reachable(function.blocks.size(), false);
    for (const Block& block : function.blocks) {
        const Terminator& term = block.terminator;
        const auto target = [&](std::uint32_t id) {
            require(blocks.contains(id), "machine branch target out of range");
            predecessors[id].push_back(block.id);
        };
        switch (term.kind) {
        case Terminator::Kind::Jump:
            target(term.target);
            break;
        case Terminator::Kind::Branch:
            target(term.true_target);
            target(term.false_target);
            require(term.value.kind == Operand::Kind::VReg && vregs.contains(term.value.reg),
                    "machine branch condition is not a virtual register");
            require(vregs.at(term.value.reg)->width == Width::B8 ||
                        vregs.at(term.value.reg)->width == Width::B32 ||
                        vregs.at(term.value.reg)->width == Width::B64,
                    "machine branch condition has invalid width");
            break;
        case Terminator::Kind::Return:
            require(term.value.kind == Operand::Kind::VReg ||
                        term.value.kind == Operand::Kind::Immediate,
                    "machine return has an unsupported operand");
            require(term.value.kind != Operand::Kind::VReg || vregs.contains(term.value.reg),
                    "machine return of unknown virtual register");
            break;
        case Terminator::Kind::Trap:
            break;
        }
        std::vector<std::uint32_t> expected_successors;
        if (term.kind == Terminator::Kind::Jump)
            expected_successors.push_back(term.target);
        if (term.kind == Terminator::Kind::Branch) {
            expected_successors.push_back(term.true_target);
            expected_successors.push_back(term.false_target);
        }
        auto actual_successors = block.successors;
        std::sort(expected_successors.begin(), expected_successors.end());
        std::sort(actual_successors.begin(), actual_successors.end());
        require(actual_successors == expected_successors,
                "machine block successors disagree with terminator");
    }
    for (const Block& block : function.blocks) {
        auto expected = predecessors[block.id];
        auto actual = block.predecessors;
        std::sort(expected.begin(), expected.end());
        std::sort(actual.begin(), actual.end());
        require(actual == expected, "machine block predecessors disagree with CFG");
    }
    reachable[function.entry] = true;
    std::vector<std::uint32_t> pending{function.entry};
    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        const Terminator& term = function.blocks[blocks.at(current)].terminator;
        const auto visit = [&](std::uint32_t next) {
            if (!reachable[next]) {
                reachable[next] = true;
                pending.push_back(next);
            }
        };
        if (term.kind == Terminator::Kind::Jump)
            visit(term.target);
        if (term.kind == Terminator::Kind::Branch) {
            visit(term.true_target);
            visit(term.false_target);
        }
    }
    std::unordered_set<std::uint32_t> all_reachable;
    for (std::size_t index = 0; index < reachable.size(); ++index) {
        if (reachable[index])
            all_reachable.insert(function.blocks[index].id);
    }
    std::vector<std::unordered_set<std::uint32_t>> dominators(function.blocks.size());
    for (const std::uint32_t id : all_reachable) {
        dominators[blocks.at(id)] =
            id == function.entry ? std::unordered_set<std::uint32_t>{id} : all_reachable;
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (const std::uint32_t id : all_reachable) {
            if (id == function.entry)
                continue;
            std::unordered_set<std::uint32_t> next;
            bool first = true;
            for (const std::uint32_t pred : predecessors[id]) {
                if (!reachable[pred])
                    continue;
                if (first) {
                    next = dominators[blocks.at(pred)];
                    first = false;
                } else {
                    std::unordered_set<std::uint32_t> intersection;
                    for (const auto value : next) {
                        if (dominators[blocks.at(pred)].contains(value))
                            intersection.insert(value);
                    }
                    next = std::move(intersection);
                }
            }
            next.insert(id);
            if (next != dominators[blocks.at(id)]) {
                dominators[blocks.at(id)] = std::move(next);
                changed = true;
            }
        }
    }
    for (const Block& block : function.blocks) {
        if (!reachable[block.id])
            continue;
        for (std::size_t position = 0; position < block.instructions.size(); ++position) {
            const Instruction& inst = block.instructions[position];
            for (std::size_t operand_index = 0; operand_index < inst.operands.size();
                 ++operand_index) {
                const Operand& operand = inst.operands[operand_index];
                if (operand.kind != Operand::Kind::VReg && operand.kind != Operand::Kind::Memory)
                    continue;
                const std::uint32_t use =
                    operand.kind == Operand::Kind::VReg ? operand.reg : operand.base;
                const auto def = definitions.find(use);
                require(def != definitions.end(), "machine use of undefined virtual register");
                const auto [def_block, def_position] = def->second;
                const bool tied_read = descriptor(inst.opcode).tied != 0 && operand_index == 0 &&
                                       use == inst.defs.at(0) && def_position == position;
                require((def_block != block.id &&
                         dominators[blocks.at(block.id)].contains(def_block)) ||
                            (def_block == block.id && (def_position < position || tied_read)),
                        "machine virtual register use is not dominated by its definition: %v" +
                            std::to_string(use) + " in block " + std::to_string(block.id) +
                            " defined in block " + std::to_string(def_block));
            }
        }
        const Operand& value = block.terminator.value;
        const auto dominates = [&](const Operand& operand) {
            if (operand.kind != Operand::Kind::VReg)
                return;
            const auto def = definitions.find(operand.reg);
            require(def != definitions.end() &&
                        dominators[blocks.at(block.id)].contains(def->second.first),
                    "machine terminator value is not dominated");
        };
        if (block.terminator.kind == Terminator::Kind::Return ||
            block.terminator.kind == Terminator::Kind::Branch)
            dominates(value);
    }
}

void verify(const Program& program) {
    std::set<std::string> names;
    for (const Function& function : program.functions) {
        require(!function.name.empty() && names.insert(function.name).second,
                "machine duplicate or empty function name");
        verify(function);
    }
}

std::string text(const Program& program) {
    std::ostringstream out;
    for (const Function& function : program.functions) {
        out << "function " << function.name << " -> " << function.result_type << '\n';
        for (const VReg& reg : function.vregs) {
            out << "vreg " << reg.id << ' ' << widthName(reg.width) << ' '
                << (reg.reg_class == RegClass::Gpr ? "gpr" : "invalid");
            if (reg.bundle != 0)
                out << " bundle=" << reg.bundle;
            out << '\n';
        }
        for (const FrameObject& frame : function.frame) {
            out << "frame " << frame.id << " size=" << frame.size << " align=" << frame.alignment
                << '\n';
        }
        for (const FatBundle& bundle : function.bundles) {
            out << "bundle " << bundle.id << " data=" << bundle.data << " length=" << bundle.length
                << '\n';
        }
        for (const Block& block : function.blocks) {
            out << "block " << block.id << ":\n";
            for (const Instruction& inst : block.instructions) {
                out << "  " << descriptor(inst.opcode).name;
                for (const std::uint32_t def : inst.defs)
                    out << " %v" << def;
                for (const Operand& operand : inst.operands)
                    out << ' ' << operandText(operand);
                if (inst.opcode == Opcode::Jcc || inst.opcode == Opcode::Setcc ||
                    inst.opcode == Opcode::Cmov)
                    out << " cc=" << condName(inst.condition);
                if (inst.opcode == Opcode::FatMake || inst.opcode == Opcode::FatLoad ||
                    inst.opcode == Opcode::FatStore || inst.opcode == Opcode::FatCopy)
                    out << " bundle=" << inst.bundle;
                out << '\n';
            }
            const Terminator& term = block.terminator;
            out << "  ";
            switch (term.kind) {
            case Terminator::Kind::Jump:
                out << "jmp block " << term.target;
                break;
            case Terminator::Kind::Branch:
                out << "jcc " << condName(term.condition) << " block " << term.true_target
                    << " block " << term.false_target;
                break;
            case Terminator::Kind::Return:
                out << "return " << operandText(term.value);
                break;
            case Terminator::Kind::Trap:
                out << "trap";
                break;
            }
            out << '\n';
        }
    }
    return out.str();
}

} // namespace langc::machine
