#include "langc/mir/mir.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace langc::mir {
namespace {

class Builder final {
  public:
    explicit Builder(const sema::HirFunction& function) : hir_(function) {
        function_.name = function.name;
        function_.file = function.file;
        function_.result = function.result;
        function_.span = function.span;
        function_.is_extern = function.is_extern;
        function_.is_c_abi = function.is_c_abi;
        function_.is_unsafe = function.is_unsafe;
        function_.is_declaration = function.is_declaration;
        function_.link_name = function.link_name;
        function_.locals.resize(function.local_count);
        for (std::size_t index = 0; index < function_.locals.size(); ++index) {
            function_.locals[index].id = static_cast<std::uint32_t>(index);
            function_.locals[index].mutable_binding = false;
        }
        for (std::size_t index = 0; index < function.parameters.size(); ++index) {
            const std::uint32_t id = static_cast<std::uint32_t>(index);
            function_.parameters.push_back(id);
            MirLocal parameter;
            parameter.id = id;
            parameter.type = function.parameters[index].type;
            parameter.name = function.parameters[index].name;
            parameter.parameter = true;
            parameter.mutable_binding = false;
            function_.locals[id] = std::move(parameter);
        }
        function_.blocks.push_back(MirBlock{});
        current_ = 0;
    }

    MirFunction run() {
        if (function_.is_declaration) {
            function_.blocks.front().terminator.kind = MirTerminator::Kind::Unreachable;
            function_.blocks.front().terminator.span = hir_.span;
            return std::move(function_);
        }
        const std::uint32_t value = lowerBlockValue(hir_.body);
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            MirTerminator terminator;
            terminator.kind = MirTerminator::Kind::Return;
            terminator.span = hir_.span;
            if (function_.result != sema::TypeKind::Unit) {
                if (value == kNoValue) {
                    throw std::runtime_error("missing function result");
                }
                terminator.has_value = true;
                terminator.value = value;
            }
            function_.blocks[current_].terminator = terminator;
        }
        return std::move(function_);
    }

  private:
    std::uint32_t newBlock() {
        const std::uint32_t id = static_cast<std::uint32_t>(function_.blocks.size());
        function_.blocks.push_back(MirBlock{});
        function_.blocks.back().id = id;
        return id;
    }

    std::uint32_t temp(const sema::TypeKind type, const frontend::Span span) {
        const std::uint32_t id = static_cast<std::uint32_t>(function_.locals.size());
        function_.locals.push_back(MirLocal{id, type, {}, false});
        (void)span;
        return id;
    }

    void setLocalType(const std::uint32_t id, const sema::TypeKind type) {
        if (id >= function_.locals.size()) {
            throw std::runtime_error("local id out of range");
        }
        function_.locals[id].type = type;
    }

    void emit(MirInst inst) {
        function_.blocks[current_].instructions.push_back(std::move(inst));
    }

    void terminate(MirTerminator terminator) {
        if (function_.blocks[current_].terminator.kind != MirTerminator::Kind::None) {
            return;
        }
        function_.blocks[current_].terminator = terminator;
    }

    std::uint32_t lowerBlockValue(const sema::HirBlock& block) {
        for (const sema::HirStmt& statement : block.statements) {
            if (function_.blocks[current_].terminator.kind != MirTerminator::Kind::None) {
                return kNoValue;
            }
            lowerStatement(statement);
        }
        if (function_.blocks[current_].terminator.kind != MirTerminator::Kind::None) {
            return kNoValue;
        }
        if (!block.tail) {
            return kNoValue;
        }
        return lowerExpr(*block.tail);
    }

    void lowerStatement(const sema::HirStmt& statement) {
        switch (statement.kind) {
        case sema::HirStmt::Kind::Let: {
            const std::uint32_t value = lowerExpr(*statement.expr);
            setLocalType(static_cast<std::uint32_t>(statement.local), statement.type);
            if (!statement.name.empty()) {
                function_.locals[static_cast<std::uint32_t>(statement.local)].name = statement.name;
            }
            function_.locals[static_cast<std::uint32_t>(statement.local)].mutable_binding =
                statement.mutable_binding;
            if (value != kNoValue) {
                MirInst copy;
                copy.kind = MirInst::Kind::Copy;
                copy.dest = static_cast<std::uint32_t>(statement.local);
                copy.type = statement.type;
                copy.lhs = value;
                copy.declaration = true;
                copy.span = statement.span;
                emit(std::move(copy));
            }
            return;
        }
        case sema::HirStmt::Kind::Assign: {
            if (statement.expr) {
                const std::uint32_t value = lowerExpr(*statement.expr);
                const std::uint32_t dest = static_cast<std::uint32_t>(statement.local);
                if (value != kNoValue) {
                    MirInst copy;
                    copy.kind = MirInst::Kind::Copy;
                    copy.dest = dest;
                    copy.type = statement.type;
                    copy.lhs = value;
                    copy.span = statement.span;
                    emit(std::move(copy));
                }
            }
            return;
        }
        case sema::HirStmt::Kind::Return: {
            MirTerminator terminator;
            terminator.kind = MirTerminator::Kind::Return;
            terminator.span = statement.span;
            if (statement.expr) {
                const std::uint32_t value = lowerExpr(*statement.expr);
                if (value != kNoValue) {
                    terminator.has_value = true;
                    terminator.value = value;
                }
            }
            terminate(terminator);
            return;
        }
        case sema::HirStmt::Kind::ExprStmt:
            (void)lowerExpr(*statement.expr);
            return;
        case sema::HirStmt::Kind::Break: {
            if (loop_stack_.empty())
                throw std::runtime_error("break outside loop");
            MirTerminator t;
            t.kind = MirTerminator::Kind::Jump;
            t.target = loop_stack_.back().second;
            t.span = statement.span;
            terminate(t);
            return;
        }
        case sema::HirStmt::Kind::Continue: {
            if (loop_stack_.empty())
                throw std::runtime_error("continue outside loop");
            MirTerminator t;
            t.kind = MirTerminator::Kind::Jump;
            t.target = loop_stack_.back().first;
            terminate(t);
            return;
        }
        }
        throw std::runtime_error("unknown HIR statement");
    }

    std::uint32_t lowerExpr(const sema::HirExpr& expression) {
        switch (expression.kind) {
        case sema::HirExpr::Kind::Integer: {
            const std::uint32_t id = temp(expression.type, expression.span);
            MirInst inst;
            inst.kind = MirInst::Kind::ConstInt;
            inst.dest = id;
            inst.type = expression.type;
            inst.integer = expression.integer;
            inst.span = expression.span;
            emit(std::move(inst));
            return id;
        }
        case sema::HirExpr::Kind::Float: {
            const std::uint32_t id = temp(expression.type, expression.span);
            MirInst inst;
            inst.kind = MirInst::Kind::ConstFloat;
            inst.dest = id;
            inst.type = expression.type;
            inst.floating = expression.floating;
            inst.span = expression.span;
            emit(std::move(inst));
            return id;
        }
        case sema::HirExpr::Kind::Bool: {
            const std::uint32_t id = temp(expression.type, expression.span);
            MirInst inst;
            inst.kind = MirInst::Kind::ConstBool;
            inst.dest = id;
            inst.type = expression.type;
            inst.boolean = expression.bool_value;
            inst.span = expression.span;
            emit(std::move(inst));
            return id;
        }
        case sema::HirExpr::Kind::Unit:
            return kNoValue;
        case sema::HirExpr::Kind::Local:
            return static_cast<std::uint32_t>(expression.local);
        case sema::HirExpr::Kind::Unary: {
            std::vector<const sema::HirExpr*> chain;
            const sema::HirExpr* operand = &expression;
            while (operand->kind == sema::HirExpr::Kind::Unary) {
                chain.push_back(operand);
                operand = operand->operand.get();
            }
            std::uint32_t value = lowerExpr(*operand);
            for (auto iterator = chain.rbegin(); iterator != chain.rend(); ++iterator) {
                const sema::HirExpr& unary = **iterator;
                const std::uint32_t id = temp(unary.type, unary.span);
                MirInst inst;
                inst.kind = MirInst::Kind::Unary;
                inst.dest = id;
                inst.type = unary.type;
                inst.unary_op = unary.unary_op;
                inst.lhs = value;
                inst.span = unary.span;
                emit(std::move(inst));
                value = id;
            }
            return value;
        }
        case sema::HirExpr::Kind::Binary: {
            if (expression.binary_op == sema::HirExpr::BinaryOp::LogicalAnd ||
                expression.binary_op == sema::HirExpr::BinaryOp::LogicalOr) {
                const bool is_and = expression.binary_op == sema::HirExpr::BinaryOp::LogicalAnd;
                const std::uint32_t result = temp(expression.type, expression.span);
                const std::uint32_t lhs = lowerExpr(*expression.lhs);
                MirInst lhs_copy;
                lhs_copy.kind = MirInst::Kind::Copy;
                lhs_copy.dest = result;
                lhs_copy.type = expression.type;
                lhs_copy.lhs = lhs;
                lhs_copy.span = expression.lhs->span;
                emit(std::move(lhs_copy));
                const std::uint32_t rhs_block = newBlock();
                const std::uint32_t join_block = newBlock();
                MirTerminator branch;
                branch.kind = MirTerminator::Kind::Branch;
                branch.condition = lhs;
                branch.true_target = is_and ? rhs_block : join_block;
                branch.false_target = is_and ? join_block : rhs_block;
                branch.span = expression.span;
                terminate(branch);
                current_ = rhs_block;
                const std::uint32_t rhs = lowerExpr(*expression.rhs);
                MirInst rhs_copy;
                rhs_copy.kind = MirInst::Kind::Copy;
                rhs_copy.dest = result;
                rhs_copy.type = expression.type;
                rhs_copy.lhs = rhs;
                rhs_copy.span = expression.rhs->span;
                emit(std::move(rhs_copy));
                MirTerminator jump;
                jump.kind = MirTerminator::Kind::Jump;
                jump.target = join_block;
                jump.span = expression.rhs->span;
                if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
                    terminate(jump);
                }
                current_ = join_block;
                return result;
            }
            std::vector<const sema::HirExpr*> chain;
            const sema::HirExpr* left = &expression;
            while (left->kind == sema::HirExpr::Kind::Binary) {
                chain.push_back(left);
                left = left->lhs.get();
            }
            std::uint32_t value = lowerExpr(*left);
            for (auto iterator = chain.rbegin(); iterator != chain.rend(); ++iterator) {
                const sema::HirExpr& binary = **iterator;
                const std::uint32_t rhs = lowerExpr(*binary.rhs);
                const std::uint32_t id = temp(binary.type, binary.span);
                MirInst inst;
                inst.kind = MirInst::Kind::Binary;
                inst.dest = id;
                inst.type = binary.type;
                inst.binary_op = binary.binary_op;
                inst.lhs = value;
                inst.rhs = rhs;
                inst.span = binary.span;
                emit(std::move(inst));
                value = id;
            }
            return value;
        }
        case sema::HirExpr::Kind::Call: {
            std::vector<std::uint32_t> arguments;
            arguments.reserve(expression.arguments.size());
            for (const std::unique_ptr<sema::HirExpr>& argument : expression.arguments) {
                arguments.push_back(lowerExpr(*argument));
            }
            MirInst inst;
            inst.kind = MirInst::Kind::Call;
            inst.type = expression.type;
            inst.callee = expression.callee;
            inst.function_index = expression.function_index;
            inst.arguments = std::move(arguments);
            inst.span = expression.span;
            if (expression.type != sema::TypeKind::Unit) {
                inst.dest = temp(expression.type, expression.span);
            }
            const std::uint32_t dest = inst.dest;
            emit(std::move(inst));
            return dest;
        }
        case sema::HirExpr::Kind::Cast: {
            const std::uint32_t value = lowerExpr(*expression.operand);
            MirInst inst;
            inst.kind = MirInst::Kind::Cast;
            inst.dest = temp(expression.type, expression.span);
            inst.type = expression.type;
            inst.lhs = value;
            inst.cast_source = expression.operand->type;
            inst.cast_target = expression.cast_target;
            inst.span = expression.span;
            const std::uint32_t dest = inst.dest;
            emit(std::move(inst));
            return dest;
        }
        case sema::HirExpr::Kind::If:
            return lowerIf(expression);
        case sema::HirExpr::Kind::While:
            return lowerWhile(expression);
        case sema::HirExpr::Kind::For:
            return lowerFor(expression);
        case sema::HirExpr::Kind::Block:
            return lowerBlockValue(*expression.block);
        case sema::HirExpr::Kind::Trap: {
            MirTerminator trap;
            trap.kind = MirTerminator::Kind::Unreachable;
            trap.span = expression.span;
            terminate(trap);
            return kNoValue;
        }
        }
        throw std::runtime_error("unknown HIR expression");
    }

    std::uint32_t lowerIf(const sema::HirExpr& expression) {
        const std::uint32_t condition = lowerExpr(*expression.condition);
        const std::uint32_t result =
            expression.type == sema::TypeKind::Unit || expression.type == sema::TypeKind::Never
                ? kNoValue
                : temp(expression.type, expression.span);
        const std::uint32_t then_block = newBlock();
        const std::uint32_t else_block = newBlock();
        const std::uint32_t join_block = newBlock();

        MirTerminator branch;
        branch.kind = MirTerminator::Kind::Branch;
        branch.condition = condition;
        branch.true_target = then_block;
        branch.false_target = else_block;
        branch.span = expression.span;
        terminate(branch);

        current_ = then_block;
        const std::uint32_t then_value = lowerBlockValue(*expression.then_block);
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            if (result != kNoValue && then_value != kNoValue) {
                MirInst copy;
                copy.kind = MirInst::Kind::Copy;
                copy.dest = result;
                copy.type = expression.type;
                copy.lhs = then_value;
                copy.span = expression.then_block->span;
                emit(std::move(copy));
            }
            MirTerminator jump;
            jump.kind = MirTerminator::Kind::Jump;
            jump.target = join_block;
            jump.span = expression.then_block->span;
            terminate(jump);
        }

        current_ = else_block;
        std::uint32_t else_value = kNoValue;
        if (expression.else_block) {
            else_value = lowerBlockValue(*expression.else_block);
        }
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            if (result != kNoValue && else_value != kNoValue) {
                MirInst copy;
                copy.kind = MirInst::Kind::Copy;
                copy.dest = result;
                copy.type = expression.type;
                copy.lhs = else_value;
                copy.span = expression.span;
                emit(std::move(copy));
            }
            MirTerminator jump;
            jump.kind = MirTerminator::Kind::Jump;
            jump.target = join_block;
            jump.span = expression.span;
            terminate(jump);
        }

        current_ = join_block;
        if (expression.type == sema::TypeKind::Never) {
            MirTerminator unreachable;
            unreachable.kind = MirTerminator::Kind::Unreachable;
            unreachable.span = expression.span;
            terminate(unreachable);
        }
        return result;
    }

    std::uint32_t lowerWhile(const sema::HirExpr& expression) {
        const std::uint32_t header_block = newBlock();
        const std::uint32_t body_block = newBlock();
        const std::uint32_t exit_block = newBlock();

        MirTerminator jump;
        jump.kind = MirTerminator::Kind::Jump;
        jump.target = header_block;
        jump.span = expression.span;
        terminate(jump);

        loop_stack_.emplace_back(header_block, exit_block);
        current_ = header_block;
        const std::uint32_t condition = lowerExpr(*expression.condition);
        MirTerminator branch;
        branch.kind = MirTerminator::Kind::Branch;
        branch.condition = condition;
        branch.true_target = body_block;
        branch.false_target = exit_block;
        branch.span = expression.span;
        terminate(branch);

        current_ = body_block;
        (void)lowerBlockValue(*expression.while_body);
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            MirTerminator back;
            back.kind = MirTerminator::Kind::Jump;
            back.target = header_block;
            back.span = expression.while_body->span;
            terminate(back);
        }

        if (!loop_stack_.empty())
            loop_stack_.pop_back();
        current_ = exit_block;
        return kNoValue;
    }

    std::uint32_t lowerFor(const sema::HirExpr& expression) {
        if (expression.for_init) {
            lowerStatement(*expression.for_init);
        }
        const std::uint32_t header_block = newBlock();
        const std::uint32_t body_block = newBlock();
        const std::uint32_t step_block = newBlock();
        const std::uint32_t exit_block = newBlock();

        MirTerminator jump;
        jump.kind = MirTerminator::Kind::Jump;
        jump.target = header_block;
        jump.span = expression.span;
        terminate(jump);

        // `continue` reaches the step clause, matching `for` semantics.
        loop_stack_.emplace_back(step_block, exit_block);
        current_ = header_block;
        const std::uint32_t condition = lowerExpr(*expression.condition);
        MirTerminator branch;
        branch.kind = MirTerminator::Kind::Branch;
        branch.condition = condition;
        branch.true_target = body_block;
        branch.false_target = exit_block;
        branch.span = expression.span;
        terminate(branch);

        current_ = body_block;
        (void)lowerBlockValue(*expression.for_body);
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            MirTerminator to_step;
            to_step.kind = MirTerminator::Kind::Jump;
            to_step.target = step_block;
            to_step.span = expression.for_body->span;
            terminate(to_step);
        }

        current_ = step_block;
        if (expression.for_step) {
            lowerStatement(*expression.for_step);
        }
        if (function_.blocks[current_].terminator.kind == MirTerminator::Kind::None) {
            MirTerminator back;
            back.kind = MirTerminator::Kind::Jump;
            back.target = header_block;
            back.span = expression.span;
            terminate(back);
        }

        if (!loop_stack_.empty())
            loop_stack_.pop_back();
        current_ = exit_block;
        return kNoValue;
    }

    const sema::HirFunction& hir_;
    MirFunction function_;
    std::uint32_t current_ = 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> loop_stack_;
};

std::vector<std::uint32_t> successors(const MirBlock& block) {
    std::vector<std::uint32_t> result;
    switch (block.terminator.kind) {
    case MirTerminator::Kind::Jump:
        result.push_back(block.terminator.target);
        break;
    case MirTerminator::Kind::Branch:
        result.push_back(block.terminator.true_target);
        result.push_back(block.terminator.false_target);
        break;
    default:
        break;
    }
    return result;
}

void computePredecessors(MirFunction& function) {
    for (MirBlock& block : function.blocks) {
        block.predecessors.clear();
    }
    for (const MirBlock& block : function.blocks) {
        for (const std::uint32_t successor : successors(block)) {
            if (successor >= function.blocks.size()) {
                throw std::runtime_error("MIR branch target out of range");
            }
            function.blocks[successor].predecessors.push_back(block.id);
        }
    }
}

void visitBlock(const MirFunction& function, const std::uint32_t id,
                std::vector<std::uint8_t>& state, std::vector<std::uint32_t>& order) {
    if (state[id] == 2) {
        return;
    }
    if (state[id] == 1) {
        // back edge; skip
        return;
    }
    state[id] = 1;
    for (const std::uint32_t successor : successors(function.blocks[id])) {
        visitBlock(function, successor, state, order);
    }
    state[id] = 2;
    order.push_back(id);
}

std::vector<std::uint32_t> reversePostorder(const MirFunction& function) {
    std::vector<std::uint8_t> state(function.blocks.size(), 0);
    std::vector<std::uint32_t> order;
    visitBlock(function, function.entry, state, order);
    std::reverse(order.begin(), order.end());
    return order;
}

} // namespace

MirProgram lower(const sema::HirProgram& program) {
    MirProgram result;
    result.functions.reserve(program.functions.size());
    for (const sema::HirFunction& function : program.functions) {
        result.functions.push_back(Builder(function).run());
    }
    for (MirFunction& function : result.functions) {
        computePredecessors(function);
    }
    return result;
}

void verifyInitialization(const MirProgram& program) {
    for (const MirFunction& function : program.functions) {
        const std::vector<std::uint32_t> order = reversePostorder(function);
        std::vector<std::vector<bool>> in(function.blocks.size());
        std::vector<std::vector<bool>> out(function.blocks.size());
        std::vector<bool> reachable(function.blocks.size(), false);
        for (const std::uint32_t id : order) {
            reachable[id] = true;
        }
        for (const std::uint32_t id : order) {
            std::vector<bool> state(function.locals.size(), false);
            if (id != function.entry) {
                bool first = true;
                for (const std::uint32_t predecessor : function.blocks[id].predecessors) {
                    if (!reachable[predecessor]) {
                        continue;
                    }
                    if (out[predecessor].size() != state.size()) {
                        continue;
                    }
                    if (first) {
                        state = out[predecessor];
                        first = false;
                    } else {
                        for (std::size_t index = 0; index < state.size(); ++index) {
                            state[index] = state[index] && out[predecessor][index];
                        }
                    }
                }
            } else {
                for (const std::uint32_t parameter : function.parameters) {
                    state[parameter] = true;
                }
            }

            const auto require = [&](const std::uint32_t value) {
                if (value == kNoValue) {
                    throw std::runtime_error("MIR missing operand");
                }
                if (value >= state.size()) {
                    throw std::runtime_error("MIR operand out of range");
                }
            };
            for (const MirInst& inst : function.blocks[id].instructions) {
                if (inst.kind == MirInst::Kind::ConstInt || inst.kind == MirInst::Kind::ConstBool) {
                    // no operands
                } else if (inst.kind == MirInst::Kind::Copy || inst.kind == MirInst::Kind::Unary ||
                           inst.kind == MirInst::Kind::Cast) {
                    require(inst.lhs);
                } else if (inst.kind == MirInst::Kind::Binary) {
                    require(inst.lhs);
                    require(inst.rhs);
                } else if (inst.kind == MirInst::Kind::BorrowShared ||
                           inst.kind == MirInst::Kind::BorrowMutable) {
                    if ((inst.source_place.root == MirPlace::Root::Local &&
                         inst.source_place.local >= function.locals.size()) ||
                        inst.dest >= function.locals.size() ||
                        !function.locals[inst.dest].reference ||
                        (inst.kind == MirInst::Kind::BorrowMutable &&
                         !function.locals[inst.dest].mutable_reference) ||
                        (inst.kind == MirInst::Kind::BorrowShared &&
                         function.locals[inst.dest].mutable_reference) ||
                        (inst.reborrow && (inst.source_place.projections.empty() ||
                                           (inst.source_place.projections.front().kind !=
                                                MirProjection::Kind::DerefMutableRef &&
                                            inst.source_place.projections.front().kind !=
                                                MirProjection::Kind::DerefSharedRef))) ||
                        (inst.slice_coercion &&
                         (inst.source_place.root != MirPlace::Root::Local ||
                          !inst.source_place.projections.empty() ||
                          inst.source_place.local >= function.locals.size() ||
                          !function.locals[inst.source_place.local].array ||
                          !function.locals[inst.dest].fat_reference ||
                          inst.slice_length !=
                              function.locals[inst.source_place.local].array_length))) {
                        throw std::runtime_error("MIR borrow instruction is malformed");
                    }
                } else if (inst.kind == MirInst::Kind::BoundsCheck) {
                    if (inst.source_place.local == kNoValue) {
                        throw std::runtime_error("MIR bounds check missing base place");
                    }
                    require(inst.bounds_index);
                    require(inst.bounds_length);
                    if (inst.bounds_proof == kNoValue ||
                        inst.source_place.local >= function.locals.size() ||
                        inst.bounds_index >= function.locals.size() ||
                        inst.bounds_length >= function.locals.size() ||
                        (!function.locals[inst.source_place.local].array &&
                         !function.locals[inst.source_place.local].fat_reference) ||
                        function.locals[inst.bounds_index].reference ||
                        function.locals[inst.bounds_length].reference) {
                        throw std::runtime_error("MIR bounds check operand is invalid");
                    }
                } else {
                    for (const std::uint32_t argument : inst.arguments) {
                        require(argument);
                    }
                }
                if (inst.dest != kNoValue) {
                    if (inst.dest >= state.size()) {
                        throw std::runtime_error("MIR destination out of range");
                    }
                    state[inst.dest] = true;
                }
            }
            const MirTerminator& terminator = function.blocks[id].terminator;
            if (terminator.kind == MirTerminator::Kind::None) {
                throw std::runtime_error("MIR block has no terminator");
            }
            if (terminator.has_value) {
                require(terminator.value);
            }
            if (terminator.kind == MirTerminator::Kind::Branch) {
                require(terminator.condition);
            }
            if (terminator.kind == MirTerminator::Kind::Return && terminator.has_value) {
                const MirLocal& value = function.locals[terminator.value];
                if (function.result_is_reference) {
                    if (!value.reference ||
                        value.mutable_reference != function.result_mutable_reference ||
                        value.fat_reference != function.result_fat_reference) {
                        throw std::runtime_error("MIR return reference type mismatch");
                    }
                } else if (value.reference) {
                    throw std::runtime_error("MIR returns a reference without a reference result");
                }
            }
            in[id] = state;
            out[id] = std::move(state);
        }
    }
}

} // namespace langc::mir
