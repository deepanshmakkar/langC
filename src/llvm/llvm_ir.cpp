#include "langc/llvm/llvm_ir.h"

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>

namespace langc::llvm_ir {
namespace {

std::string llvmType(const sema::TypeKind type) {
    switch (type) {
    case sema::TypeKind::I8:
    case sema::TypeKind::U8:
        return "i8";
    case sema::TypeKind::I16:
    case sema::TypeKind::U16:
        return "i16";
    case sema::TypeKind::I32:
    case sema::TypeKind::U32:
        return "i32";
    case sema::TypeKind::I64:
    case sema::TypeKind::U64:
    case sema::TypeKind::Isize:
    case sema::TypeKind::Usize:
        return "i64";
    case sema::TypeKind::F32:
        return "float";
    case sema::TypeKind::F64:
        return "double";
    case sema::TypeKind::Bool:
        return "i1";
    case sema::TypeKind::Unit:
        return "void";
    case sema::TypeKind::Never:
    case sema::TypeKind::Error:
        break;
    }
    throw std::runtime_error("LLVM lowering of an invalid type");
}

std::string value(const std::uint32_t id) {
    return "%v" + std::to_string(id);
}

std::string blockLabel(const std::uint32_t id) {
    return id == 0 ? "entry" : "bb" + std::to_string(id);
}

std::string functionName(const std::string& name) {
    return "langc_fn_" + name;
}

const char* binaryHelper(const sema::HirExpr::BinaryOp op) {
    switch (op) {
    case sema::HirExpr::BinaryOp::Add:
        return "langc_rt_add_i32";
    case sema::HirExpr::BinaryOp::Subtract:
        return "langc_rt_sub_i32";
    case sema::HirExpr::BinaryOp::Multiply:
        return "langc_rt_mul_i32";
    case sema::HirExpr::BinaryOp::Divide:
        return "langc_rt_div_i32";
    case sema::HirExpr::BinaryOp::Remainder:
        return "langc_rt_rem_i32";
    default:
        return nullptr;
    }
}

std::string comparisonPredicate(const sema::HirExpr::BinaryOp op) {
    switch (op) {
    case sema::HirExpr::BinaryOp::Equal:
        return "eq";
    case sema::HirExpr::BinaryOp::NotEqual:
        return "ne";
    case sema::HirExpr::BinaryOp::Less:
        return "slt";
    case sema::HirExpr::BinaryOp::LessEqual:
        return "sle";
    case sema::HirExpr::BinaryOp::Greater:
        return "sgt";
    case sema::HirExpr::BinaryOp::GreaterEqual:
        return "sge";
    default:
        throw std::runtime_error("LLVM lowering of a non-comparison");
    }
}

std::string slotType(const ssa::SsaFunction& function, const ssa::SsaSlot& slot) {
    if (slot.aggregate == ssa::kNoValue) {
        return llvmType(slot.element);
    }
    std::string text = "{ ";
    const ssa::SsaAggregate& aggregate = function.aggregates[slot.aggregate];
    for (std::size_t index = 0; index < aggregate.fields.size(); ++index) {
        if (index != 0) {
            text += ", ";
        }
        text += llvmType(aggregate.fields[index].type);
    }
    text += " }";
    return text;
}

std::uint32_t slotAlloca(const ssa::SsaFunction& function, const std::uint32_t slot) {
    for (const ssa::SsaBlock& block : function.blocks) {
        for (const ssa::SsaInst& inst : block.instructions) {
            if (inst.kind == ssa::SsaInst::Kind::Alloca && inst.slot == slot) {
                return inst.dest;
            }
        }
    }
    throw std::runtime_error("LLVM lowering of a memory access without an alloca");
}

std::uint32_t slotField(const ssa::SsaFunction& function, const ssa::SsaInst& inst) {
    const ssa::SsaSlot& slot = function.slots[inst.slot];
    if (slot.aggregate == ssa::kNoValue) {
        return ssa::kNoValue;
    }
    const ssa::SsaAggregate& aggregate = function.aggregates[slot.aggregate];
    for (std::size_t index = 0; index < aggregate.fields.size(); ++index) {
        if (aggregate.fields[index].offset == inst.offset) {
            return static_cast<std::uint32_t>(index);
        }
    }
    throw std::runtime_error("LLVM lowering of a non-field memory access");
}

void emitBlock(std::ostringstream& out, const ssa::SsaFunction& function,
               const ssa::SsaBlock& block, std::uint32_t& temporaries) {
    out << blockLabel(block.id) << ":\n";
    for (const ssa::SsaPhi& phi : block.phis) {
        out << "  " << value(phi.dest) << " = phi " << llvmType(phi.type) << ' ';
        for (std::size_t index = 0; index < phi.incoming.size(); ++index) {
            if (index != 0) {
                out << ", ";
            }
            out << "[ " << value(phi.incoming[index].second) << ", %"
                << blockLabel(phi.incoming[index].first) << " ]";
        }
        out << '\n';
    }
    for (const ssa::SsaInst& inst : block.instructions) {
        if (inst.kind == ssa::SsaInst::Kind::ConstInt) {
            out << "  " << value(inst.dest) << " = add i32 " << inst.integer << ", 0\n";
        } else if (inst.kind == ssa::SsaInst::Kind::ConstBool) {
            out << "  " << value(inst.dest) << " = xor i1 " << (inst.boolean ? "true" : "false")
                << ", false\n";
        } else if (inst.kind == ssa::SsaInst::Kind::Unary) {
            out << "  " << value(inst.dest) << " = call i32 @langc_rt_neg_i32(i32 "
                << value(inst.lhs) << ")\n";
        } else if (inst.kind == ssa::SsaInst::Kind::Binary) {
            if (const char* helper = binaryHelper(inst.binary_op)) {
                out << "  " << value(inst.dest) << " = call i32 @" << helper << "(i32 "
                    << value(inst.lhs) << ", i32 " << value(inst.rhs) << ")\n";
            } else {
                const sema::TypeKind operand_type = function.values[inst.lhs];
                out << "  " << value(inst.dest) << " = icmp " << comparisonPredicate(inst.binary_op)
                    << ' ' << llvmType(operand_type) << ' ' << value(inst.lhs) << ", "
                    << value(inst.rhs) << '\n';
            }
        } else if (inst.kind == ssa::SsaInst::Kind::Cast) {
            if (inst.cast_source == inst.type) {
                if (inst.type == sema::TypeKind::Bool) {
                    out << "  " << value(inst.dest) << " = and i1 " << value(inst.lhs)
                        << ", true\n";
                } else {
                    out << "  " << value(inst.dest) << " = add i32 " << value(inst.lhs) << ", 0\n";
                }
            } else if (inst.type == sema::TypeKind::I32) {
                out << "  " << value(inst.dest) << " = zext i1 " << value(inst.lhs) << " to i32\n";
            } else {
                out << "  " << value(inst.dest) << " = icmp ne i32 " << value(inst.lhs) << ", 0\n";
            }
        } else if (inst.kind == ssa::SsaInst::Kind::Alloca) {
            out << "  " << value(inst.dest) << " = alloca "
                << slotType(function, function.slots[inst.slot]) << ", align "
                << function.slots[inst.slot].alignment << '\n';
            // Slots are zero-initialized by construction, so the memory form is written once
            // here instead of relying on LLVM's undef initial content.
            out << "  store " << slotType(function, function.slots[inst.slot])
                << " zeroinitializer, ptr " << value(inst.dest) << ", align "
                << function.slots[inst.slot].alignment << '\n';
        } else if (inst.kind == ssa::SsaInst::Kind::Load) {
            const std::uint32_t alloca_value = slotAlloca(function, inst.slot);
            const std::uint32_t field = slotField(function, inst);
            if (field == ssa::kNoValue) {
                out << "  " << value(inst.dest) << " = load " << llvmType(inst.type) << ", ptr "
                    << value(alloca_value) << ", align " << inst.width << '\n';
            } else {
                out << "  " << value(inst.dest) << "ptr = getelementptr inbounds "
                    << slotType(function, function.slots[inst.slot]) << ", ptr "
                    << value(alloca_value) << ", i32 0, i32 " << field << '\n';
                out << "  " << value(inst.dest) << " = load " << llvmType(inst.type) << ", ptr "
                    << value(inst.dest) << "ptr, align " << inst.width << '\n';
            }
        } else if (inst.kind == ssa::SsaInst::Kind::Store) {
            const std::uint32_t alloca_value = slotAlloca(function, inst.slot);
            const std::uint32_t field = slotField(function, inst);
            if (field == ssa::kNoValue) {
                out << "  store " << llvmType(function.values[inst.lhs]) << ' ' << value(inst.lhs)
                    << ", ptr " << value(alloca_value) << ", align " << inst.width << '\n';
            } else {
                const std::string temporary = "g" + std::to_string(temporaries++);
                out << "  %" << temporary << " = getelementptr inbounds "
                    << slotType(function, function.slots[inst.slot]) << ", ptr "
                    << value(alloca_value) << ", i32 0, i32 " << field << '\n';
                out << "  store " << llvmType(function.values[inst.lhs]) << ' ' << value(inst.lhs)
                    << ", ptr %" << temporary << ", align " << inst.width << '\n';
            }
        } else if (inst.kind == ssa::SsaInst::Kind::Call) {
            out << "  ";
            if (inst.dest != ssa::kNoValue) {
                out << value(inst.dest) << " = ";
            }
            out << "call " << llvmType(inst.type) << " @" << functionName(inst.callee) << '(';
            for (std::size_t index = 0; index < inst.arguments.size(); ++index) {
                if (index != 0) {
                    out << ", ";
                }
                out << "i"
                    << (function.values[inst.arguments[index]] == sema::TypeKind::Bool ? 1 : 32)
                    << ' ' << value(inst.arguments[index]);
            }
            out << ")\n";
        }
    }
    const ssa::SsaTerminator& terminator = block.terminator;
    switch (terminator.kind) {
    case ssa::SsaTerminator::Kind::Return:
        if (terminator.has_value) {
            out << "  ret " << llvmType(function.result) << ' ' << value(terminator.value) << '\n';
        } else {
            out << "  ret void\n";
        }
        break;
    case ssa::SsaTerminator::Kind::Jump:
        out << "  br label %" << blockLabel(terminator.target) << '\n';
        break;
    case ssa::SsaTerminator::Kind::Branch:
        out << "  br i1 " << value(terminator.condition) << ", label %"
            << blockLabel(terminator.true_target) << ", label %"
            << blockLabel(terminator.false_target) << '\n';
        break;
    case ssa::SsaTerminator::Kind::Unreachable:
        out << "  unreachable\n";
        break;
    case ssa::SsaTerminator::Kind::None:
        throw std::runtime_error("LLVM block has no terminator");
    }
}

} // namespace

std::string emit(const ssa::SsaProgram& program) {
    std::ostringstream out;
    out << "target triple = \"x86_64-unknown-linux-gnu\"\n\n"
        << "declare i32 @langc_rt_add_i32(i32, i32)\n"
        << "declare i32 @langc_rt_sub_i32(i32, i32)\n"
        << "declare i32 @langc_rt_mul_i32(i32, i32)\n"
        << "declare i32 @langc_rt_div_i32(i32, i32)\n"
        << "declare i32 @langc_rt_rem_i32(i32, i32)\n"
        << "declare i32 @langc_rt_neg_i32(i32)\n\n";

    for (const ssa::SsaFunction& function : program.functions) {
        out << "define " << llvmType(function.result) << " @" << functionName(function.name) << '(';
        for (std::size_t index = 0; index < function.parameters.size(); ++index) {
            if (index != 0) {
                out << ", ";
            }
            const std::uint32_t id = function.parameters[index];
            out << llvmType(function.values[id]) << ' ' << value(id);
        }
        out << ") {\n";
        std::uint32_t temporaries = 0;
        for (const ssa::SsaBlock& block : function.blocks) {
            emitBlock(out, function, block, temporaries);
        }
        out << "}\n\n";
    }
    return out.str();
}

} // namespace langc::llvm_ir
