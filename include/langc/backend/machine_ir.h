#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace langc::machine {

enum class RegClass : std::uint8_t { Gpr, Xmm };
enum class Width : std::uint8_t { None, B8, B16, B32, B64 };

constexpr Width scalarWidth(const std::uint8_t bytes) {
    return bytes == 1   ? Width::B8
           : bytes == 2 ? Width::B16
           : bytes == 4 ? Width::B32
           : bytes == 8 ? Width::B64
                        : Width::None;
}

struct VReg {
    std::uint32_t id = 0;
    RegClass reg_class = RegClass::Gpr;
    Width width = Width::B32;
    std::uint32_t bundle = 0;
};

struct Operand {
    enum class Kind : std::uint8_t { VReg, Immediate, Memory, Symbol, FrameAddress, BlockRef };
    Operand() = default;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters) Positions match packed forms.
    Operand(Kind operand_kind, std::uint32_t virtual_reg = 0, std::int64_t constant = 0,
            std::uint32_t address = 0, std::uint32_t frame_id = 0, std::int32_t displacement = 0,
            Width access_width = Width::None, std::string symbol_name = "")
        : kind(operand_kind), reg(virtual_reg), immediate(constant), base(address), frame(frame_id),
          offset(displacement), width(access_width), symbol(std::move(symbol_name)) {}
    Kind kind = Kind::Immediate;
    std::uint32_t reg = 0;
    std::int64_t immediate = 0;
    std::uint32_t base = 0;
    std::uint32_t frame = 0;
    std::int32_t offset = 0;
    Width width = Width::None;
    std::string symbol;
};

enum class Cond : std::uint8_t {
    O,
    No,
    B,
    Ae,
    E,
    Ne,
    Be,
    A,
    S,
    Ns,
    P,
    Np,
    L,
    Ge,
    Le,
    G,
};

[[nodiscard]] const char* condName(Cond condition);
[[nodiscard]] Cond invertCond(Cond condition);

enum class Opcode : std::uint8_t {
    Copy,
    Mov,
    Lea,
    Movzx,
    Movsx,
    Trunc,
    Fmov,
    Fconst,
    Fadd,
    Fsub,
    Fmul,
    Fdiv,
    Fsqrt,
    Fneg,
    Fcmp,
    Cvtsi2ss,
    Cvtsi2sd,
    Cvttss2si,
    Cvttsd2si,
    Cvtss2sd,
    Cvtsd2ss,
    Fselect,
    Load,
    Store,
    FrameAddr,
    Add,
    Sub,
    Imul,
    Neg,
    And,
    Or,
    Xor,
    Not,
    Cmp,
    Test,
    Setcc,
    Cmov,
    Mul,
    Cqo,
    Idiv,
    Div,
    Shl,
    Sar,
    Shr,
    FatMake,
    FatLoad,
    FatStore,
    FatCopy,
    Param,
    Call,
    Jmp,
    Jcc,
    Ret,
    Trap,
};

// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding) Order matches descriptor table.
struct Descriptor {
    Opcode opcode;
    const char* name;
    std::uint8_t defs;
    std::uint8_t uses;
    std::uint16_t forms;
    std::uint8_t fixed_uses;
    std::uint8_t fixed_defs;
    bool may_trap;
    bool reads_memory;
    bool writes_memory;
    bool reads_flags;
    bool writes_flags;
    bool terminator;
    std::uint8_t tied = 0;
    bool early_clobber = false;
    const char* legalizer = "none";
    std::uint16_t latency = 0xFFFFU;
    std::uint32_t resources = 0xFFFFFFFFU;
    std::uint32_t test_id = static_cast<std::uint32_t>(opcode) + 100U;
};

// Operand-form bits: six bits per position, in positional order (low bits are operand zero).
enum OperandForm : std::uint8_t {
    Reg = 1U << 0U,
    Imm = 1U << 1U,
    Mem = 1U << 2U,
    Sym = 1U << 3U,
    Frame = 1U << 4U,
    BlockRef = 1U << 5U,
    Any = Reg | Imm | Mem | Sym | Frame,
};

struct CallArgument {
    RegClass reg_class = RegClass::Gpr;
    std::uint8_t register_index = 0;
    std::int32_t stack_offset = 0;
    bool on_stack = false;
    bool omitted = false;
    bool fat_descriptor = false;
};

struct CallDesc {
    std::string symbol;
    std::vector<CallArgument> arguments;
    RegClass result_class = RegClass::Gpr;
    bool has_result = false;
    bool has_sret = false;
    bool private_linkage = false;
    bool indirect = false;
};

struct Instruction {
    Instruction() = default;
    Instruction(Opcode op, std::vector<std::uint32_t> definitions, std::vector<Operand> uses,
                Cond cc = Cond::O, std::uint32_t fat_bundle = 0, std::string location = "",
                Width operation_width = Width::None)
        : opcode(op), defs(std::move(definitions)), operands(std::move(uses)), condition(cc),
          bundle(fat_bundle), source_location(std::move(location)), width(operation_width) {}
    Opcode opcode = Opcode::Copy;
    std::vector<std::uint32_t> defs;
    std::vector<Operand> operands;
    Cond condition = Cond::O;
    std::uint32_t bundle = 0;
    std::uint32_t call_clobbers = 0;
    std::string source_location;
    Width width = Width::None;
    std::optional<CallDesc> call;
};

struct Terminator {
    enum class Kind : std::uint8_t { Jump, Branch, Return, Trap };
    Terminator() = default;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters) Order matches branch text.
    Terminator(Kind terminator_kind, std::uint32_t jump_target = 0, std::uint32_t yes = 0,
               std::uint32_t no = 0, Operand return_value = {}, Cond cc = Cond::O)
        : kind(terminator_kind), target(jump_target), true_target(yes), false_target(no),
          value(std::move(return_value)), condition(cc) {}
    Kind kind = Kind::Trap;
    std::uint32_t target = 0;
    std::uint32_t true_target = 0;
    std::uint32_t false_target = 0;
    Operand value;
    Cond condition = Cond::O;
};

struct Block {
    Block() = default;
    explicit Block(std::uint32_t block_id) : id(block_id) {}
    std::uint32_t id = 0;
    std::vector<Instruction> instructions;
    Terminator terminator;
    std::vector<std::uint32_t> successors;
    std::vector<std::uint32_t> predecessors;
};

struct FrameObject {
    std::uint32_t id = 0;
    std::uint32_t size = 0;
    std::uint32_t alignment = 1;
};

struct Layout {
    std::vector<std::int16_t> unit;
    std::vector<std::int32_t> slot;
    std::vector<std::int32_t> object;
    std::vector<std::int32_t> saved;
    std::vector<std::uint32_t> block_order;
    std::int32_t outgoing = 0;
    std::int32_t frame_size = 0;
    std::uint32_t spills = 0;
    std::uint32_t moves = 0;
    std::uint32_t iterations = 1;
    std::string allocator = "linear-scan";
    bool scheduled = false;
};

struct FatBundle {
    std::uint32_t id = 0;
    std::uint32_t data = 0;
    std::uint32_t length = 0;
};

struct Function {
    std::string name;
    std::string file;
    std::uint32_t source_line = 0;
    std::string result_type = "unit";
    std::string calling_convention = "private";
    std::string target = "x86_64-unknown-linux-gnu";
    std::vector<VReg> vregs;
    std::vector<FrameObject> frame;
    std::vector<FatBundle> bundles;
    std::vector<Block> blocks;
    std::uint32_t entry = 0;
    std::optional<Layout> layout;
};

struct Program {
    std::vector<Function> functions;
};

[[nodiscard]] const Descriptor& descriptor(Opcode opcode);
[[nodiscard]] std::string descriptorText();
void verify(const Program& program);
void verify(const Function& function);
[[nodiscard]] std::string text(const Program& program);

} // namespace langc::machine
