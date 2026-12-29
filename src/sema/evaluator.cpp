#include "langc/sema/evaluator.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace langc::sema {
namespace {

bool isInteger(const TypeKind type) noexcept {
    return type == TypeKind::I8 || type == TypeKind::I16 || type == TypeKind::I32 ||
           type == TypeKind::I64 || type == TypeKind::Isize || type == TypeKind::U8 ||
           type == TypeKind::U16 || type == TypeKind::U32 || type == TypeKind::U64 ||
           type == TypeKind::Usize;
}

constexpr std::uint64_t kMaxEvalSteps = 1'000'000;
constexpr std::size_t kMaxCallDepth = 1024;
constexpr std::size_t kMaxEvalDepth = 4096;

struct Outcome {
    enum class Status : std::uint8_t { Value, Return, Trap };
    Status status = Status::Value;
    Value value;
    std::string trap;
};

[[nodiscard]] Outcome valueOutcome(const Value value) {
    Outcome outcome;
    outcome.value = value;
    return outcome;
}

[[nodiscard]] Outcome returnOutcome(const Value value) {
    Outcome outcome;
    outcome.status = Outcome::Status::Return;
    outcome.value = value;
    return outcome;
}

[[nodiscard]] Outcome trapOutcome(std::string message) {
    Outcome outcome;
    outcome.status = Outcome::Status::Trap;
    outcome.trap = std::move(message);
    return outcome;
}

[[nodiscard]] Value unitValue() {
    return Value{TypeKind::Unit, 0, 0, false};
}

[[nodiscard]] Value integerValue(const TypeKind type, const std::int64_t value) {
    return Value{type, value, 0, false};
}

[[nodiscard]] Value boolValue(const bool value) {
    return Value{TypeKind::Bool, 0, 0, value};
}

[[nodiscard]] Value floatValue(const TypeKind type, const double value) {
    return Value{type, 0, value, false};
}

class DepthGuard final {
  public:
    explicit DepthGuard(std::size_t& depth) : depth_(depth) {
        ++depth_;
    }
    ~DepthGuard() {
        --depth_;
    }
    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;

  private:
    std::size_t& depth_;
};

class Evaluator final {
  public:
    explicit Evaluator(const HirProgram& program) : program_(program) {}

    [[nodiscard]] EvalResult run(const std::string& function, const std::vector<Value>& arguments) {
        const HirFunction* target = nullptr;
        for (const HirFunction& candidate : program_.functions) {
            if (candidate.name == function) {
                target = &candidate;
                break;
            }
        }
        if (target == nullptr) {
            return EvalResult{false, unitValue(), "unknown function `" + function + "`"};
        }
        if (arguments.size() != target->parameters.size()) {
            return EvalResult{false, unitValue(), "argument count mismatch for `" + function + "`"};
        }
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            if (arguments[index].type != target->parameters[index].type) {
                return EvalResult{false, unitValue(),
                                  "argument type mismatch for `" + function + "`"};
            }
        }

        std::vector<Value> locals(target->local_count, unitValue());
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            locals[index] = arguments[index];
        }
        const Outcome outcome = evalBlock(target->body, locals);
        if (outcome.status == Outcome::Status::Trap) {
            return EvalResult{false, unitValue(), outcome.trap};
        }
        return EvalResult{true, outcome.value, ""};
    }

  private:
    [[nodiscard]] bool step() {
        ++steps_;
        return steps_ <= kMaxEvalSteps;
    }

    [[nodiscard]] Outcome evalCast(const HirExpr& expression, std::vector<Value>& locals) {
        Outcome operand = evalExpr(*expression.operand, locals);
        if (operand.status != Outcome::Status::Value) {
            return operand;
        }
        if (expression.cast_target == TypeKind::Bool) {
            const bool truth = operand.value.type == TypeKind::Bool ? operand.value.boolean
                                                                    : operand.value.integer != 0;
            return valueOutcome(boolValue(truth));
        }
        if (isInteger(expression.cast_target)) {
            const std::int64_t value = operand.value.type == TypeKind::Bool
                                           ? static_cast<std::int64_t>(operand.value.boolean)
                                           : operand.value.integer;
            return valueOutcome(integerValue(expression.cast_target, value));
        }
        if (expression.cast_target == TypeKind::F32 || expression.cast_target == TypeKind::F64) {
            const double value =
                operand.value.type == TypeKind::Bool ? (operand.value.boolean ? 1.0 : 0.0)
                : operand.value.type == TypeKind::F32 || operand.value.type == TypeKind::F64
                    ? operand.value.floating
                    : static_cast<double>(operand.value.integer);
            return valueOutcome(floatValue(expression.cast_target, value));
        }
        return trapOutcome("unsupported cast target");
    }

    [[nodiscard]] Outcome evalBlock(const HirBlock& block, std::vector<Value>& locals) {
        if (depth_ >= kMaxEvalDepth) {
            return trapOutcome("evaluation depth limit exceeded");
        }
        DepthGuard guard(depth_);
        const HirBlock* current = &block;
        for (;;) {
            for (const HirStmt& statement : current->statements) {
                if (!step()) {
                    return trapOutcome("evaluation step limit exceeded");
                }
                switch (statement.kind) {
                case HirStmt::Kind::Let: {
                    if (!statement.expr) {
                        return trapOutcome("invalid let statement");
                    }
                    const Outcome value = evalExpr(*statement.expr, locals);
                    if (value.status != Outcome::Status::Value) {
                        return value;
                    }
                    locals[statement.local] = value.value;
                    break;
                }
                case HirStmt::Kind::Assign: {
                    if (!statement.expr) {
                        break;
                    }
                    const Outcome value = evalExpr(*statement.expr, locals);
                    if (value.status != Outcome::Status::Value) {
                        return value;
                    }
                    if (statement.local < locals.size()) {
                        locals[statement.local] = value.value;
                    }
                    break;
                }
                case HirStmt::Kind::Return: {
                    if (!statement.expr) {
                        return returnOutcome(unitValue());
                    }
                    Outcome value = evalExpr(*statement.expr, locals);
                    if (value.status != Outcome::Status::Value) {
                        return value;
                    }
                    return returnOutcome(value.value);
                }
                case HirStmt::Kind::ExprStmt: {
                    if (!statement.expr) {
                        break;
                    }
                    const Outcome value = evalExpr(*statement.expr, locals);
                    if (value.status != Outcome::Status::Value) {
                        return value;
                    }
                    break;
                }
                case HirStmt::Kind::Break:
                case HirStmt::Kind::Continue:
                    return trapOutcome("break/continue in constant evaluation");
                }
            }
            if (!current->tail) {
                return valueOutcome(unitValue());
            }
            if (current->tail->kind == HirExpr::Kind::Block) {
                if (!current->tail->block) {
                    return trapOutcome("invalid block expression");
                }
                current = current->tail->block.get();
                continue;
            }
            return evalExpr(*current->tail, locals);
        }
    }

    [[nodiscard]] Outcome evalExpr(const HirExpr& expression, std::vector<Value>& locals) {
        if (depth_ >= kMaxEvalDepth) {
            return trapOutcome("evaluation depth limit exceeded");
        }
        DepthGuard guard(depth_);
        if (!step()) {
            return trapOutcome("evaluation step limit exceeded");
        }
        switch (expression.kind) {
        case HirExpr::Kind::Integer:
            return valueOutcome(integerValue(expression.type, expression.integer));
        case HirExpr::Kind::Float:
            return valueOutcome(floatValue(expression.type, expression.floating));
        case HirExpr::Kind::Bool:
            return valueOutcome(boolValue(expression.bool_value));
        case HirExpr::Kind::Unit:
            return valueOutcome(unitValue());
        case HirExpr::Kind::Local:
            if (expression.local >= locals.size()) {
                return trapOutcome("invalid local slot");
            }
            return valueOutcome(locals[expression.local]);
        case HirExpr::Kind::Unary:
        case HirExpr::Kind::Binary:
            return evalLinear(expression, locals);
        case HirExpr::Kind::Call:
            return evalCall(expression, locals);
        case HirExpr::Kind::If:
            return evalIf(expression, locals);
        case HirExpr::Kind::While:
            return trapOutcome("while is not supported by the evaluator");
        case HirExpr::Kind::For:
            return trapOutcome("for is not supported by the evaluator");
        case HirExpr::Kind::Block:
            if (!expression.block) {
                return trapOutcome("invalid block expression");
            }
            return evalBlock(*expression.block, locals);
        case HirExpr::Kind::Cast:
            return evalCast(expression, locals);
        case HirExpr::Kind::Trap:
            return trapOutcome("array index out of bounds");
        }
        return trapOutcome("invalid expression");
    }

    [[nodiscard]] Outcome evalLinear(const HirExpr& root, std::vector<Value>& locals) {
        std::vector<const HirExpr*> operators;
        const HirExpr* node = &root;
        while (true) {
            if (!step()) {
                return trapOutcome("evaluation step limit exceeded");
            }
            if (node->kind == HirExpr::Kind::Unary) {
                if (!node->operand) {
                    return trapOutcome("invalid unary expression");
                }
                operators.push_back(node);
                node = node->operand.get();
            } else if (node->kind == HirExpr::Kind::Binary) {
                if (!node->lhs || !node->rhs) {
                    return trapOutcome("invalid binary expression");
                }
                operators.push_back(node);
                node = node->lhs.get();
            } else {
                break;
            }
        }
        Outcome current = evalExpr(*node, locals);
        for (auto iterator = operators.rbegin(); iterator != operators.rend(); ++iterator) {
            if (current.status != Outcome::Status::Value) {
                return current;
            }
            const HirExpr& operation = **iterator;
            const HirExpr::UnaryOp unary = operation.kind == HirExpr::Kind::Unary
                                               ? operation.unary_op
                                               : HirExpr::UnaryOp::Negate;
            if (operation.kind == HirExpr::Kind::Unary) {
                current = applyUnary(unary, current.value);
            } else {
                Outcome rhs = evalExpr(*operation.rhs, locals);
                if (rhs.status != Outcome::Status::Value) {
                    return rhs;
                }
                current = applyBinary(operation, current.value, rhs.value);
            }
        }
        return current;
    }

    [[nodiscard]] Outcome applyUnary(const HirExpr::UnaryOp op, const Value operand) {
        if (op == HirExpr::UnaryOp::BoolNot) {
            if (operand.type != TypeKind::Bool) {
                return trapOutcome("bool operand is not bool");
            }
            return valueOutcome(boolValue(!operand.boolean));
        }
        if (op == HirExpr::UnaryOp::BitNot) {
            if (!isInteger(operand.type)) {
                return trapOutcome("bitwise operand is not integer");
            }
            return valueOutcome(integerValue(operand.type, ~operand.integer));
        }
        if (op != HirExpr::UnaryOp::Negate) {
            return trapOutcome("invalid unary operator");
        }
        if (isInteger(operand.type)) {
            if (operand.integer == std::numeric_limits<std::int64_t>::min()) {
                return trapOutcome("integer overflow in unary negation");
            }
            const std::int64_t negated = -operand.integer;
            const bool wide = operand.type == TypeKind::I64 || operand.type == TypeKind::Isize ||
                              operand.type == TypeKind::U64 || operand.type == TypeKind::Usize;
            const std::int64_t low = wide ? std::numeric_limits<std::int64_t>::min()
                                          : std::numeric_limits<std::int32_t>::min();
            const std::int64_t high = wide ? std::numeric_limits<std::int64_t>::max()
                                           : std::numeric_limits<std::int32_t>::max();
            if (negated < low || negated > high) {
                return trapOutcome("integer overflow in unary negation");
            }
            return valueOutcome(integerValue(operand.type, negated));
        }
        if (operand.type == TypeKind::F32 || operand.type == TypeKind::F64) {
            return valueOutcome(floatValue(operand.type, -operand.floating));
        }
        return trapOutcome("unary operand is not numeric");
    }

    [[nodiscard]] Outcome applyBinary(const HirExpr& expression, const Value lhsValue,
                                      const Value rhsValue) {
        if (expression.binary_op == HirExpr::BinaryOp::BitAnd ||
            expression.binary_op == HirExpr::BinaryOp::BitOr ||
            expression.binary_op == HirExpr::BinaryOp::BitXor ||
            expression.binary_op == HirExpr::BinaryOp::Shl ||
            expression.binary_op == HirExpr::BinaryOp::Shr) {
            const std::int64_t left = lhsValue.integer;
            const std::int64_t right = rhsValue.integer;
            switch (expression.binary_op) {
            case HirExpr::BinaryOp::BitAnd:
                return valueOutcome(integerValue(lhsValue.type, left & right));
            case HirExpr::BinaryOp::BitOr:
                return valueOutcome(integerValue(lhsValue.type, left | right));
            case HirExpr::BinaryOp::BitXor:
                return valueOutcome(integerValue(lhsValue.type, left ^ right));
            case HirExpr::BinaryOp::Shl:
                return valueOutcome(integerValue(lhsValue.type, left << right));
            default:
                return valueOutcome(integerValue(lhsValue.type, left >> right));
            }
        }
        if (expression.binary_op == HirExpr::BinaryOp::Equal ||
            expression.binary_op == HirExpr::BinaryOp::NotEqual) {
            if (lhsValue.type != rhsValue.type) {
                return trapOutcome("equality operand type mismatch");
            }
            const bool equal = lhsValue.type == TypeKind::Bool
                                   ? lhsValue.boolean == rhsValue.boolean
                               : lhsValue.type == TypeKind::F32 || lhsValue.type == TypeKind::F64
                                   ? lhsValue.floating == rhsValue.floating
                                   : lhsValue.integer == rhsValue.integer;
            return valueOutcome(
                boolValue(expression.binary_op == HirExpr::BinaryOp::Equal ? equal : !equal));
        }
        if (lhsValue.type != rhsValue.type) {
            return trapOutcome("arithmetic/comparison operand type mismatch");
        }
        if (lhsValue.type == TypeKind::F32 || lhsValue.type == TypeKind::F64) {
            const double left = lhsValue.floating;
            const double right = rhsValue.floating;
            switch (expression.binary_op) {
            case HirExpr::BinaryOp::Add:
                return valueOutcome(floatValue(lhsValue.type, left + right));
            case HirExpr::BinaryOp::Subtract:
                return valueOutcome(floatValue(lhsValue.type, left - right));
            case HirExpr::BinaryOp::Multiply:
                return valueOutcome(floatValue(lhsValue.type, left * right));
            case HirExpr::BinaryOp::Divide:
                return valueOutcome(floatValue(lhsValue.type, left / right));
            case HirExpr::BinaryOp::Less:
                return valueOutcome(boolValue(left < right));
            case HirExpr::BinaryOp::LessEqual:
                return valueOutcome(boolValue(left <= right));
            case HirExpr::BinaryOp::Greater:
                return valueOutcome(boolValue(left > right));
            case HirExpr::BinaryOp::GreaterEqual:
                return valueOutcome(boolValue(left >= right));
            default:
                return trapOutcome("invalid floating operator");
            }
        }
        if (!isInteger(lhsValue.type) || !isInteger(rhsValue.type)) {
            return trapOutcome("arithmetic/comparison operand is not numeric");
        }
        const std::int64_t left = lhsValue.integer;
        const std::int64_t right = rhsValue.integer;
        switch (expression.binary_op) {
        case HirExpr::BinaryOp::Add:
            return checkedInteger(lhsValue.type, left + right);
        case HirExpr::BinaryOp::Subtract:
            return checkedInteger(lhsValue.type, left - right);
        case HirExpr::BinaryOp::Multiply:
            return checkedInteger(lhsValue.type, left * right);
        case HirExpr::BinaryOp::Divide:
            if (right == 0) {
                return trapOutcome("division by zero");
            }
            if (left == std::numeric_limits<std::int32_t>::min() && right == -1) {
                return trapOutcome("integer overflow in division");
            }
            return valueOutcome(
                integerValue(lhsValue.type, static_cast<std::int64_t>(left / right)));
        case HirExpr::BinaryOp::Remainder:
            if (right == 0) {
                return trapOutcome("division by zero");
            }
            if (left == std::numeric_limits<std::int32_t>::min() && right == -1) {
                return trapOutcome("integer overflow in remainder");
            }
            return valueOutcome(
                integerValue(lhsValue.type, static_cast<std::int64_t>(left % right)));
        case HirExpr::BinaryOp::Less:
            return valueOutcome(boolValue(left < right));
        case HirExpr::BinaryOp::LessEqual:
            return valueOutcome(boolValue(left <= right));
        case HirExpr::BinaryOp::Greater:
            return valueOutcome(boolValue(left > right));
        case HirExpr::BinaryOp::GreaterEqual:
            return valueOutcome(boolValue(left >= right));
        case HirExpr::BinaryOp::Equal:
            return valueOutcome(boolValue(left == right));
        case HirExpr::BinaryOp::NotEqual:
            return valueOutcome(boolValue(left != right));
        case HirExpr::BinaryOp::BitAnd:
        case HirExpr::BinaryOp::BitOr:
        case HirExpr::BinaryOp::BitXor:
        case HirExpr::BinaryOp::Shl:
        case HirExpr::BinaryOp::Shr:
        case HirExpr::BinaryOp::LogicalAnd:
        case HirExpr::BinaryOp::LogicalOr:
            break;
        }
        return trapOutcome("invalid binary operator");
    }

    [[nodiscard]] Outcome evalCall(const HirExpr& expression, std::vector<Value>& locals) {
        if (expression.function_index >= program_.functions.size()) {
            return trapOutcome("invalid function index");
        }
        if (call_depth_ >= kMaxCallDepth) {
            return trapOutcome("call depth limit exceeded");
        }
        std::vector<Value> arguments;
        arguments.reserve(expression.arguments.size());
        for (const std::unique_ptr<HirExpr>& argument : expression.arguments) {
            Outcome value = evalExpr(*argument, locals);
            if (value.status != Outcome::Status::Value) {
                return value;
            }
            arguments.push_back(value.value);
        }
        const HirFunction& function = program_.functions[expression.function_index];
        if (arguments.size() != function.parameters.size()) {
            return trapOutcome("argument count mismatch");
        }
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            if (arguments[index].type != function.parameters[index].type) {
                return trapOutcome("argument type mismatch at " + std::to_string(index) + " for `" +
                                   function.name + "`: got " + typeName(arguments[index].type) +
                                   ", expected " + typeName(function.parameters[index].type));
            }
        }
        std::vector<Value> frame(function.local_count, unitValue());
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            frame[index] = arguments[index];
        }
        ++call_depth_;
        Outcome result = evalBlock(function.body, frame);
        --call_depth_;
        if (result.status == Outcome::Status::Trap) {
            return result;
        }
        return valueOutcome(result.value);
    }

    [[nodiscard]] Outcome evalIf(const HirExpr& expression, std::vector<Value>& locals) {
        Outcome condition = evalExpr(*expression.condition, locals);
        if (condition.status != Outcome::Status::Value) {
            return condition;
        }
        if (condition.value.type != TypeKind::Bool) {
            return trapOutcome("if condition is not bool");
        }
        const HirBlock* branch =
            condition.value.boolean ? expression.then_block.get() : expression.else_block.get();
        if (branch == nullptr) {
            return trapOutcome("missing if branch");
        }
        return evalBlock(*branch, locals);
    }

    [[nodiscard]] Outcome checkedInteger(const TypeKind type, const std::int64_t value) {
        if (type == TypeKind::F32 || type == TypeKind::F64) {
            return valueOutcome(integerValue(type, value));
        }
        const std::int64_t low = type == TypeKind::I64 || type == TypeKind::Isize
                                     ? std::numeric_limits<std::int64_t>::min()
                                     : std::numeric_limits<std::int32_t>::min();
        const std::int64_t high = type == TypeKind::I64 || type == TypeKind::Isize
                                      ? std::numeric_limits<std::int64_t>::max()
                                      : std::numeric_limits<std::int32_t>::max();
        if (value < low || value > high) {
            return trapOutcome("integer overflow");
        }
        return valueOutcome(integerValue(type, value));
    }

    const HirProgram& program_;
    std::uint64_t steps_ = 0;
    std::size_t call_depth_ = 0;
    std::size_t depth_ = 0;
};

} // namespace

EvalResult evaluate(const HirProgram& program, const std::string& function,
                    const std::vector<Value>& arguments) {
    Evaluator evaluator(program);
    return evaluator.run(function, arguments);
}

} // namespace langc::sema
