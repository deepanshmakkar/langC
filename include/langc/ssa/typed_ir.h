#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "langc/ssa/ssa.h"

namespace langc::typed_ssa {

constexpr std::uint32_t kNoValue = 0xffffffffU;

struct Type;
using TypePtr = std::shared_ptr<Type>;

struct Type {
    enum class Kind : std::uint8_t {
        I8,
        I16,
        I32,
        I64,
        Isize,
        U8,
        U16,
        U32,
        U64,
        Usize,
        Bool,
        Char,
        F32,
        F64,
        Unit,
        Never,
        Pointer,
        FatRef,
        Aggregate,
        Function,
    };

    Kind kind = Kind::Unit;
    TypePtr pointee;
    bool mutable_qualifier = false;
    bool is_enum = false;
    std::string name;
    std::vector<Type> fields;
    std::vector<Type> parameters;
    TypePtr result;
};

[[nodiscard]] TypePtr scalar(Type::Kind kind);
[[nodiscard]] TypePtr pointer(const TypePtr& pointee, bool mutable_qualifier);
[[nodiscard]] TypePtr fat_reference(const TypePtr& element, bool mutable_qualifier);
[[nodiscard]] TypePtr aggregate(std::string name, std::vector<Type> fields);
[[nodiscard]] TypePtr function_type(std::vector<Type> parameters, Type result);
[[nodiscard]] bool sameType(const Type& left, const Type& right);
[[nodiscard]] std::string typeName(const Type& type);

enum class Effect : std::uint8_t {
    None = 0,
    ReadMemory = 1U << 0U,
    WriteMemory = 1U << 1U,
    Allocate = 1U << 2U,
    Free = 1U << 3U,
    MayTrap = 1U << 4U,
    NoReturn = 1U << 5U,
    UnknownExternal = 1U << 6U,
};

constexpr Effect operator|(Effect left, Effect right) {
    return static_cast<Effect>( // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
        static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
}

constexpr bool hasEffect(Effect value, Effect bit) {
    return (static_cast<std::uint8_t>(
                value) & // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
            static_cast<std::uint8_t>(bit)) != 0;
}

enum class Opcode : std::uint8_t {
    Iconst,
    Fconst,
    Bconst,
    Charconst,
    Nullconst,
    IaddChecked,
    IsubChecked,
    ImulChecked,
    InegChecked,
    UaddChecked,
    UsubChecked,
    UmulChecked,
    IaddWrap,
    IsubWrap,
    ImulWrap,
    InegWrap,
    UaddWrap,
    UsubWrap,
    UmulWrap,
    UnegWrap,
    SdivChecked,
    SremChecked,
    UdivChecked,
    UremChecked,
    And,
    Or,
    Xor,
    Not,
    BoolNot,
    BoolEq,
    BoolNe,
    CharIcmp,
    PtrEq,
    PtrNe,
    RefToRaw,
    PtrQualify,
    PtrReinterpretUnsafe,
    PtrToIntUnsafe,
    IntToPtrUnsafe,
    Shl,
    Ashr,
    Lshr,
    ShlCheckedCount,
    AshrCheckedCount,
    LshrCheckedCount,
    BoundsCheck,
    Icmp,
    Fadd,
    Fsub,
    Fmul,
    Fdiv,
    Fneg,
    Fcmp,
    Sext,
    Zext,
    Trunc,
    Sitofp,
    Uitofp,
    Fpext,
    Fptrunc,
    FptosiChecked,
    FptouiChecked,
    IntToCharChecked,
    CharToInt,
    Select,
    AggregateMake,
    AggregateCopy,
    AggregateMove,
    EnumMake,
    ExtractValue,
    InsertValue,
    EnumTag,
    EnumPayload,
    StackAddr,
    GlobalAddr,
    FnAddr,
    FieldAddr,
    ElementAddr,
    SliceElementAddr,
    PtrOffsetUnsafe,
    FatrefMake,
    FatrefLoad,
    FatrefStore,
    FatrefData,
    FatrefLength,
    SliceFromArray,
    StringLiteral,
    Load,
    Store,
    Memcpy,
    Memmove,
    Memset,
    LifetimeStart,
    LifetimeEnd,
    CallDirect,
    CallIndirect,
    DbgValue,
    DbgDeclare,
};

enum class Predicate : std::uint8_t {
    None,
    Eq,
    Ne,
    Slt,
    Sle,
    Sgt,
    Sge,
    Ult,
    Ule,
    Ugt,
    Uge,
    Oeq,
    Une,
    Olt,
    Ole,
    Ogt,
    Oge,
    Ord,
    Uno,
};

enum class GuardKind : std::uint8_t {
    None,
    Overflow,
    DivisionByZero,
    DivisionOverflow,
    InvalidCast,
    InvalidShift,
    InvalidChar,
    Bounds,
};

enum class TerminatorKind : std::uint8_t {
    None,
    Br,
    CondBr,
    Switch,
    Ret,
    Trap,
    CallNoreturnDirect,
    CallNoreturnIndirect,
};

struct Guard {
    std::uint32_t id = kNoValue;
    GuardKind kind = GuardKind::None;
    std::uint32_t valid_value = kNoValue;
    std::uint32_t consuming_block = kNoValue;
    std::uint32_t success_block = kNoValue;
};

struct BoundsProof {
    std::uint32_t id = kNoValue;
    std::uint32_t guard = kNoValue;
    std::uint32_t block = kNoValue;
    std::uint32_t base_token = kNoValue;
    std::uint32_t index = kNoValue;
    std::uint32_t length = kNoValue;
    std::uint32_t carrier = kNoValue;
    bool enum_variant = false;
    std::uint32_t variant = kNoValue;
};

struct FatCarrier {
    std::uint32_t id = kNoValue;
    std::uint32_t data = kNoValue;
    std::uint32_t length = kNoValue;
    TypePtr element;
    bool mutable_reference = false;
    bool is_string = false;
    std::uint32_t region = kNoValue;
    std::vector<std::uint32_t> loans;
    bool descriptor_initialized = false;
    std::uint32_t phi_data = kNoValue;
    std::uint32_t phi_length = kNoValue;
};

struct Instruction {
    Opcode opcode = Opcode::Iconst;
    std::vector<std::uint32_t> results;
    std::vector<std::uint32_t> operands;
    TypePtr type;
    std::uint64_t immediate = 0;
    Predicate predicate = Predicate::None;
    Effect effects = Effect::None;
    bool may_trap = false;
    GuardKind guard_kind = GuardKind::None;
    std::uint32_t guard = kNoValue;
    std::uint32_t field_index = kNoValue;
    std::uint32_t variant = kNoValue;
    std::uint32_t allocation = kNoValue;
    std::uint32_t base_token = kNoValue;
    std::uint32_t proof = kNoValue;
    std::uint32_t carrier = kNoValue;
    std::uint32_t source_carrier = kNoValue;
    std::uint32_t destination_carrier = kNoValue;
    std::uint32_t sret = kNoValue;
    std::uint32_t environment = kNoValue;
    bool copy_transfer = false;
    std::string callee;
    std::string source_location;
};

struct Phi {
    std::uint32_t dest = kNoValue;
    TypePtr type;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> incoming;
    std::uint32_t carrier = kNoValue;
    bool enum_variant = false;
    std::uint32_t variant = kNoValue;
};

struct Terminator {
    TerminatorKind kind = TerminatorKind::None;
    std::uint32_t value = kNoValue;
    std::uint32_t condition = kNoValue;
    std::uint32_t target = kNoValue;
    std::uint32_t true_target = kNoValue;
    std::uint32_t false_target = kNoValue;
    std::vector<std::pair<std::int64_t, std::uint32_t>> cases;
    std::uint32_t default_target = kNoValue;
    GuardKind trap_kind = GuardKind::None;
    std::uint32_t callee = kNoValue;
    std::vector<std::uint32_t> arguments;
    std::string callee_name;
    std::string source_location;
};

struct Block {
    std::uint32_t id = 0;
    std::vector<Phi> phis;
    std::vector<Instruction> instructions;
    Terminator terminator;
};

struct Parameter {
    std::uint32_t value = kNoValue;
    std::uint32_t source_index = 0;
};

struct GlobalSymbol {
    std::uint32_t id = kNoValue;
    std::uint64_t size = 0;
};

struct Function {
    std::string name;
    TypePtr signature;
    std::vector<Parameter> parameters;
    TypePtr result;
    std::vector<TypePtr> values;
    std::vector<Block> blocks;
    std::uint32_t entry = 0;
    std::vector<Guard> guards;
    std::vector<BoundsProof> proofs;
    std::vector<FatCarrier> fat_carriers;
    std::vector<GlobalSymbol> globals;
    Effect effects = Effect::None;
    bool is_extern = false;
    bool is_c_abi = false;
    bool is_unsafe = false;
    bool is_declaration = false;
    std::string link_name;
};

struct Program {
    Program() = default;
    explicit Program(std::vector<Function> function_list) : functions(std::move(function_list)) {}
    std::vector<Function> functions;
    std::vector<Function> externals;
};

struct CfgAnalysis {
    std::vector<std::vector<std::uint32_t>> predecessors;
    std::vector<std::vector<std::uint32_t>> successors;
    std::vector<bool> reachable;
    std::vector<std::uint32_t> component;
    std::vector<std::vector<std::uint8_t>> dominators;
    std::vector<std::vector<std::uint32_t>> dominance_frontier;
    std::vector<std::vector<std::uint32_t>> live_in;
    std::vector<std::vector<std::uint32_t>> live_out;
};

[[nodiscard]] CfgAnalysis analyzeCfg(const Function& function);
[[nodiscard]] std::vector<std::uint32_t> dominatorsOf(const Function& function,
                                                      std::uint32_t block);

void verify(const Function& function);
void verify(const Program& program);
[[nodiscard]] Program fromSsa(const langc::ssa::SsaProgram& program);
void splitCriticalEdges(Function& function);

struct Variable {
    std::string name;
    std::vector<std::uint32_t> definitions;
    std::unordered_map<std::uint32_t, std::uint32_t> definition_values;
};

struct PhiPlacement {
    std::uint32_t block = 0;
    std::string variable;
};

[[nodiscard]] std::vector<PhiPlacement> placePhis(const Function& function,
                                                  const std::vector<Variable>& variables);
[[nodiscard]] std::vector<std::pair<std::uint32_t, std::uint32_t>>
renameValues(Function& function, const std::vector<Variable>& variables);

void constructSsa(Function& function, const std::vector<Variable>& variables);

struct ParallelCopy {
    std::string destination;
    std::string source;
    bool temporary = false;
};

[[nodiscard]] std::vector<ParallelCopy> destroyPhi(const std::string& destination,
                                                   const std::string& source);
[[nodiscard]] std::vector<ParallelCopy>
destroyPhi(const std::vector<std::pair<std::string, std::string>>& copies);

} // namespace langc::typed_ssa
