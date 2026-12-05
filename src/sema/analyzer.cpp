#include "langc/sema/analyzer.h"

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace langc::sema {
namespace {

TypeKind convertType(const frontend::Type& type) {
    switch (type.kind) {
    case frontend::Type::Kind::I32:
        return TypeKind::I32;
    case frontend::Type::Kind::I8:
        return TypeKind::I8;
    case frontend::Type::Kind::I16:
        return TypeKind::I16;
    case frontend::Type::Kind::I64:
        return TypeKind::I64;
    case frontend::Type::Kind::Isize:
        return TypeKind::Isize;
    case frontend::Type::Kind::U8:
        return TypeKind::U8;
    case frontend::Type::Kind::U16:
        return TypeKind::U16;
    case frontend::Type::Kind::U32:
        return TypeKind::U32;
    case frontend::Type::Kind::U64:
        return TypeKind::U64;
    case frontend::Type::Kind::Usize:
        return TypeKind::Usize;
    case frontend::Type::Kind::F32:
        return TypeKind::F32;
    case frontend::Type::Kind::F64:
        return TypeKind::F64;
    case frontend::Type::Kind::Bool:
        return TypeKind::Bool;
    case frontend::Type::Kind::Unit:
        return TypeKind::Unit;
    case frontend::Type::Kind::Error:
        return TypeKind::Error;
    }
    return TypeKind::Error;
}

HirExpr::BinaryOp convertBinary(const frontend::Expr::BinaryOp op) {
    switch (op) {
    case frontend::Expr::BinaryOp::Add:
        return HirExpr::BinaryOp::Add;
    case frontend::Expr::BinaryOp::Subtract:
        return HirExpr::BinaryOp::Subtract;
    case frontend::Expr::BinaryOp::Multiply:
        return HirExpr::BinaryOp::Multiply;
    case frontend::Expr::BinaryOp::Divide:
        return HirExpr::BinaryOp::Divide;
    case frontend::Expr::BinaryOp::Remainder:
        return HirExpr::BinaryOp::Remainder;
    case frontend::Expr::BinaryOp::BitAnd:
        return HirExpr::BinaryOp::BitAnd;
    case frontend::Expr::BinaryOp::BitOr:
        return HirExpr::BinaryOp::BitOr;
    case frontend::Expr::BinaryOp::BitXor:
        return HirExpr::BinaryOp::BitXor;
    case frontend::Expr::BinaryOp::Shl:
        return HirExpr::BinaryOp::Shl;
    case frontend::Expr::BinaryOp::Shr:
        return HirExpr::BinaryOp::Shr;
    case frontend::Expr::BinaryOp::LogicalAnd:
        return HirExpr::BinaryOp::LogicalAnd;
    case frontend::Expr::BinaryOp::LogicalOr:
        return HirExpr::BinaryOp::LogicalOr;
    case frontend::Expr::BinaryOp::Equal:
        return HirExpr::BinaryOp::Equal;
    case frontend::Expr::BinaryOp::NotEqual:
        return HirExpr::BinaryOp::NotEqual;
    case frontend::Expr::BinaryOp::Less:
        return HirExpr::BinaryOp::Less;
    case frontend::Expr::BinaryOp::LessEqual:
        return HirExpr::BinaryOp::LessEqual;
    case frontend::Expr::BinaryOp::Greater:
        return HirExpr::BinaryOp::Greater;
    case frontend::Expr::BinaryOp::GreaterEqual:
        return HirExpr::BinaryOp::GreaterEqual;
    }
    return HirExpr::BinaryOp::Add;
}

bool isInteger(const TypeKind type) noexcept {
    return type == TypeKind::I8 || type == TypeKind::I16 || type == TypeKind::I32 ||
           type == TypeKind::I64 || type == TypeKind::Isize || type == TypeKind::U8 ||
           type == TypeKind::U16 || type == TypeKind::U32 || type == TypeKind::U64 ||
           type == TypeKind::Usize;
}

TypeKind literalSuffixType(const std::string_view suffix) {
    if (suffix == "i8") return TypeKind::I8;
    if (suffix == "i16") return TypeKind::I16;
    if (suffix == "i32") return TypeKind::I32;
    if (suffix == "i64") return TypeKind::I64;
    if (suffix == "isize") return TypeKind::Isize;
    if (suffix == "u8") return TypeKind::U8;
    if (suffix == "u16") return TypeKind::U16;
    if (suffix == "u32") return TypeKind::U32;
    if (suffix == "u64") return TypeKind::U64;
    if (suffix == "usize") return TypeKind::Usize;
    return TypeKind::Error;
}

bool isFloat(const TypeKind type) noexcept {
    return type == TypeKind::F32 || type == TypeKind::F64;
}

bool isCAbiScalar(const TypeKind type) noexcept {
    return isInteger(type) || isFloat(type) || type == TypeKind::Bool;
}

bool isArithmetic(const frontend::Expr::BinaryOp op) {
    return op == frontend::Expr::BinaryOp::Add || op == frontend::Expr::BinaryOp::Subtract ||
           op == frontend::Expr::BinaryOp::Multiply || op == frontend::Expr::BinaryOp::Divide ||
           op == frontend::Expr::BinaryOp::Remainder || op == frontend::Expr::BinaryOp::BitAnd ||
           op == frontend::Expr::BinaryOp::BitOr || op == frontend::Expr::BinaryOp::BitXor ||
           op == frontend::Expr::BinaryOp::Shl || op == frontend::Expr::BinaryOp::Shr;
}

bool isEquality(const frontend::Expr::BinaryOp op) {
    return op == frontend::Expr::BinaryOp::Equal || op == frontend::Expr::BinaryOp::NotEqual;
}

struct Literal {
    std::uint64_t magnitude = 0;
    std::string suffix;
};

bool parseLiteral(const std::string_view text, Literal& literal) {
    std::size_t position = 0;
    unsigned base = 10;
    if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        position = 2;
    } else if (text.size() >= 2 && text[0] == '0' && (text[1] == 'b' || text[1] == 'B')) {
        base = 2;
        position = 2;
    }

    std::uint64_t value = 0;
    bool saw_digit = false;
    for (; position < text.size(); ++position) {
        const char character = text[position];
        if (character == '_') {
            if (!saw_digit) {
                return false;
            }
            continue;
        }
        unsigned digit = 0;
        if (character >= '0' && character <= '9') {
            digit = static_cast<unsigned>(character - '0');
        } else if (character >= 'a' && character <= 'f') {
            digit = static_cast<unsigned>(character - 'a') + 10U;
        } else if (character >= 'A' && character <= 'F') {
            digit = static_cast<unsigned>(character - 'A') + 10U;
        } else {
            break;
        }
        if (digit >= base) {
            break;
        }
        saw_digit = true;
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / base) {
            return false;
        }
        value = value * base + digit;
    }
    if (!saw_digit) {
        return false;
    }
    literal.magnitude = value;
    literal.suffix = std::string(text.substr(position));
    return true;
}

class Analyzer final {
  public:
    Analyzer(const frontend::Program& program, const frontend::SourceFile& source)
        : program_(program), source_(source) {}

    [[nodiscard]] SemaResult run() {
        for (const frontend::Function& function : program_.functions) {
            function_names_.insert(function.name);
        }
        indexConsts();
        indexFunctions();
        for (const frontend::Function& function : program_.functions) {
            if (duplicate_functions_.contains(function.name)) {
                continue;
            }
            analyzeFunction(function);
        }
        diagnostics_.finalize();
        SemaResult result;
        result.diagnostics = diagnostics_.diagnostics();
        if (!diagnostics_.hasErrors()) {
            result.program = std::make_unique<HirProgram>();
            result.program->functions = std::move(functions_);
        }
        return result;
    }

  private:
    [[nodiscard]] TypeKind constBlockType(const frontend::Block& block, const std::size_t depth) {
        if (!block.statements.empty() || !block.tail) {
            add("E0305", block.span, "constant block must contain only a tail expression");
            return TypeKind::Error;
        }
        return constExprType(*block.tail, depth + 1);
    }

    [[nodiscard]] TypeKind constExprType(const frontend::Expr& expression,
                                         const std::size_t depth) {
        if (depth > 128) {
            if (!const_limit_hit_) {
                const_limit_hit_ = true;
                add("E0703", expression.span, "constant evaluation limit exceeded");
            }
            return TypeKind::Error;
        }
        switch (expression.kind) {
        case frontend::Expr::Kind::Integer: {
            Literal literal;
            if (!parseLiteral(expression.text, literal) ||
                (!literal.suffix.empty() && literal.suffix != "i32") ||
                literal.magnitude >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
                add("E0305", expression.span, "integer is not a valid `i32` constant");
                return TypeKind::Error;
            }
            if (!literal.suffix.empty()) {
                return literalSuffixType(literal.suffix);
            }
            return TypeKind::I32;
        }
        case frontend::Expr::Kind::Bool:
            return TypeKind::Bool;
        case frontend::Expr::Kind::Name: {
            if (const auto found = constants_.find(expression.text); found != constants_.end()) {
                return found->second.type;
            }
            if (const_failed_.contains(expression.text)) {
                return TypeKind::Error;
            }
            if (!const_defs_.contains(expression.text)) {
                if (function_names_.contains(expression.text)) {
                    add("E0305", expression.span,
                        "function item `" + expression.text + "` is not allowed in a constant");
                } else {
                    add("E0201", expression.span, "unknown constant `" + expression.text + "`");
                }
                return TypeKind::Error;
            }
            std::size_t steps = 0;
            const auto value = evalConstName(expression.text, expression.span, depth + 1, steps);
            return value ? value->type : TypeKind::Error;
        }
        case frontend::Expr::Kind::Unary: {
            if (!expression.operand) {
                return TypeKind::Error;
            }
            if (expression.operand->kind == frontend::Expr::Kind::Integer) {
                Literal literal;
                if (parseLiteral(expression.operand->text, literal) &&
                    (literal.suffix.empty() || literal.suffix == "i32") &&
                    literal.magnitude == 2147483648ULL) {
                    return TypeKind::I32;
                }
            }
            const TypeKind operand = constExprType(*expression.operand, depth + 1);
            if (operand == TypeKind::Error) {
                return TypeKind::Error;
            }
            if (operand != TypeKind::I32) {
                add("E0305", expression.span, "constant negation requires `i32`");
                return TypeKind::Error;
            }
            return TypeKind::I32;
        }
        case frontend::Expr::Kind::Cast: {
            if (!expression.operand) {
                return TypeKind::Error;
            }
            const TypeKind operand = constExprType(*expression.operand, depth + 1);
            if (operand == TypeKind::Error) {
                return TypeKind::Error;
            }
            if (operand != TypeKind::I32 ||
                expression.cast_type.kind != frontend::Type::Kind::I32) {
                add("E0305", expression.span, "only `i32 as i32` is allowed in constants");
                return TypeKind::Error;
            }
            return TypeKind::I32;
        }
        case frontend::Expr::Kind::If: {
            if (!expression.condition) {
                return TypeKind::Error;
            }
            const TypeKind condition = constExprType(*expression.condition, depth + 1);
            if (condition == TypeKind::Error) {
                return TypeKind::Error;
            }
            if (condition != TypeKind::Bool) {
                add("E0305", expression.span, "constant `if` condition must be `bool`");
                return TypeKind::Error;
            }
            if (!expression.then_block) {
                return TypeKind::Error;
            }
            const TypeKind then_type = constBlockType(*expression.then_block, depth + 1);
            TypeKind else_type = TypeKind::Error;
            if (expression.else_if) {
                else_type = constExprType(*expression.else_if, depth + 1);
            } else if (expression.else_block) {
                else_type = constBlockType(*expression.else_block, depth + 1);
            } else {
                add("E0305", expression.span, "constant `if` has no selected branch");
                return TypeKind::Error;
            }
            if (then_type != TypeKind::Error && else_type != TypeKind::Error &&
                then_type != else_type) {
                add("E0301", expression.span,
                    "if branches have incompatible types `" + std::string(typeName(then_type)) +
                        "` and `" + std::string(typeName(else_type)) + "`");
                return TypeKind::Error;
            }
            return then_type != TypeKind::Error ? then_type : else_type;
        }
        case frontend::Expr::Kind::While:
            return TypeKind::Unit;
        case frontend::Expr::Kind::For:
            return TypeKind::Unit;
        case frontend::Expr::Kind::Block:
            return expression.block ? constBlockType(*expression.block, depth + 1)
                                    : TypeKind::Error;
        case frontend::Expr::Kind::Binary: {
            if (!expression.lhs || !expression.rhs) {
                return TypeKind::Error;
            }
            const TypeKind lhs = constExprType(*expression.lhs, depth + 1);
            const TypeKind rhs = constExprType(*expression.rhs, depth + 1);
            if (lhs == TypeKind::Error || rhs == TypeKind::Error) {
                return TypeKind::Error;
            }
            if (lhs != rhs) {
                add("E0305", expression.span, "constant operands are incompatible");
                return TypeKind::Error;
            }
            switch (expression.binary_op) {
            case frontend::Expr::BinaryOp::Equal:
            case frontend::Expr::BinaryOp::NotEqual:
                return TypeKind::Bool;
            case frontend::Expr::BinaryOp::Less:
            case frontend::Expr::BinaryOp::LessEqual:
            case frontend::Expr::BinaryOp::Greater:
            case frontend::Expr::BinaryOp::GreaterEqual:
                if (!isInteger(lhs) && !isFloat(lhs)) {
                    add("E0305", expression.span, "constant comparison requires a numeric type");
                    return TypeKind::Error;
                }
                return TypeKind::Bool;
            case frontend::Expr::BinaryOp::LogicalAnd:
            case frontend::Expr::BinaryOp::LogicalOr:
                if (lhs != TypeKind::Bool || rhs != TypeKind::Bool) {
                    add("E0305", expression.span, "logical operator requires bool operands");
                    return TypeKind::Error;
                }
                return TypeKind::Bool;
            default:
                if (lhs != rhs || (!isInteger(lhs) && !isFloat(lhs))) {
                    add("E0305", expression.span,
                        "constant arithmetic requires matching numeric types");
                    return TypeKind::Error;
                }
                if (isFloat(lhs) && (expression.binary_op == frontend::Expr::BinaryOp::Remainder ||
                                     expression.binary_op == frontend::Expr::BinaryOp::BitAnd ||
                                     expression.binary_op == frontend::Expr::BinaryOp::BitOr ||
                                     expression.binary_op == frontend::Expr::BinaryOp::BitXor ||
                                     expression.binary_op == frontend::Expr::BinaryOp::Shl ||
                                     expression.binary_op == frontend::Expr::BinaryOp::Shr)) {
                    add("E0305", expression.span, "operator requires integer operands");
                    return TypeKind::Error;
                }
                return lhs;
            }
            add("E0305", expression.span, "unsupported constant operation");
            return TypeKind::Error;
        }
        default:
            add("E0305", expression.span, "expression is not allowed in a constant");
            return TypeKind::Error;
        }
    }

    struct ConstValue {
        TypeKind type = TypeKind::Error;
        std::int64_t integer = 0;
        bool boolean = false;
    };

    struct Local {
        std::size_t id = 0;
        TypeKind type = TypeKind::Error;
        std::string name;
        frontend::Span span;
        bool used = false;
        bool mutable_binding = false;
    };

    struct FunctionInfo {
        std::string name;
        std::vector<TypeKind> parameter_types;
        TypeKind result = TypeKind::Unit;
        frontend::Span span;
        bool is_extern = false;
        bool is_c_abi = false;
        bool is_unsafe = false;
        bool is_declaration = false;
        bool is_test = false;
        std::string link_name;
    };

    void indexFunctions() {
        for (const frontend::Function& function : program_.functions) {
            if (function_index_.contains(function.name)) {
                duplicate_functions_.insert(function.name);
                if (!function.file.empty()) {
                    current_file_ = function.file;
                }
                add("E0202", function.span, "duplicate function `" + function.name + "`");
                continue;
            }
            FunctionInfo info;
            info.name = function.name;
            info.result = convertType(function.result);
            info.span = function.span;
            info.is_extern = function.is_extern;
            info.is_c_abi = function.is_c_abi;
            info.is_unsafe = function.is_unsafe;
            info.is_declaration = function.is_declaration;
            info.link_name = function.link_name;
            if (function.is_c_abi) {
                if (!isCAbiScalar(info.result)) {
                    add("E0701", function.span,
                        "unsupported C ABI result type in `" + function.name + "`");
                }
                for (const frontend::Parameter& parameter : function.parameters) {
                    const TypeKind type = convertType(parameter.type);
                    if (!isCAbiScalar(type)) {
                        add("E0701", parameter.span,
                            "unsupported C ABI parameter type in `" + function.name + "`");
                    }
                }
            }
            for (const frontend::Parameter& parameter : function.parameters) {
                info.parameter_types.push_back(convertType(parameter.type));
            }
            function_index_.emplace(function.name, signatures_.size());
            signatures_.push_back(std::move(info));
        }
        current_file_.clear();
    }

    void add(const std::string_view code, const frontend::Span span, std::string message) {
        frontend::Diagnostic diagnostic;
        diagnostic.file = current_file_.empty() ? source_.path() : current_file_;
        diagnostic.severity = frontend::Severity::error;
        diagnostic.code = std::string(code);
        diagnostic.message = std::move(message);
        diagnostic.primary = span;
        diagnostics_.add(std::move(diagnostic));
    }

    void indexConsts() {
        for (const frontend::Const& constant : program_.constants) {
            if (!const_defs_.emplace(constant.name, &constant).second) {
                if (!constant.file.empty()) {
                    current_file_ = constant.file;
                }
                add("E0202", constant.span, "duplicate constant `" + constant.name + "`");
            }
        }
        current_file_.clear();
        for (const frontend::Const& constant : program_.constants) {
            std::size_t steps = 0;
            (void)evalConstName(constant.name, constant.span, 0, steps);
        }
    }

    [[nodiscard]] std::optional<ConstValue> evalConstName(const std::string& name,
                                                          const frontend::Span span,
                                                          const std::size_t depth,
                                                          std::size_t& steps) {
        if (const auto found = constants_.find(name); found != constants_.end()) {
            return found->second;
        }
        if (const_failed_.contains(name)) {
            return std::nullopt;
        }
        const auto definition = const_defs_.find(name);
        if (definition == const_defs_.end()) {
            if (function_names_.contains(name)) {
                add("E0305", span, "function item `" + name + "` is not allowed in a constant");
            } else {
                add("E0201", span, "unknown constant `" + name + "`");
            }
            return std::nullopt;
        }
        if (!const_active_.insert(name).second) {
            add("E0305", span, "constant cycle through `" + name + "`");
            const_failed_.insert(name);
            return std::nullopt;
        }
        const std::string previous_file = current_file_;
        if (!definition->second->file.empty()) {
            current_file_ = definition->second->file;
        }
        auto value = evalConst(*definition->second->value, depth + 1, steps);
        const TypeKind declared = convertType(definition->second->type);
        if (!value.has_value()) {
            current_file_ = previous_file;
            const_active_.erase(name);
            const_failed_.insert(name);
            return std::nullopt;
        }
        if (declared != TypeKind::Error && declared != value->type) {
            add("E0301", definition->second->span, "constant type does not match its value");
            current_file_ = previous_file;
            const_active_.erase(name);
            const_failed_.insert(name);
            return std::nullopt;
        }
        current_file_ = previous_file;
        const_active_.erase(name);
        constants_[name] = *value;
        return value;
    }

    [[nodiscard]] std::optional<ConstValue> evalConst(const frontend::Expr& expression,
                                                      std::size_t depth, std::size_t& steps) {
        if (const_limit_hit_) {
            return std::nullopt;
        }
        constexpr std::size_t kConstBudget = 64ULL * 1024ULL * 1024ULL;
        const_budget_ += sizeof(frontend::Expr);
        if (depth > 128 || ++steps > 1'000'000 || const_budget_ > kConstBudget) {
            const_limit_hit_ = true;
            add("E0703", expression.span, "constant evaluation limit exceeded");
            return std::nullopt;
        }
        switch (expression.kind) {
        case frontend::Expr::Kind::Integer: {
            Literal literal;
            if (!parseLiteral(expression.text, literal) ||
                (!literal.suffix.empty() && literal.suffix != "i32") ||
                literal.magnitude >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
                add("E0305", expression.span, "integer is not a valid `i32` constant");
                return std::nullopt;
            }
            if (literal.magnitude & (1ULL << 63U)) {
                return std::nullopt;
            }
            const std::int64_t signed_value = static_cast<std::int64_t>(literal.magnitude);
            if (literal.suffix == "i32" || literal.suffix.empty()) {
                if (signed_value<std::numeric_limits<std::int32_t>::min() ||
                    signed_value>std::numeric_limits<std::int32_t>::max()) {
                    return std::nullopt;
                }
                return ConstValue{TypeKind::I32, signed_value, false};
            }
            const TypeKind type = literalSuffixType(literal.suffix);
            if (type == TypeKind::Error) {
                return std::nullopt;
            }
            return ConstValue{type, signed_value, false};
        }
        case frontend::Expr::Kind::Bool:
            return ConstValue{TypeKind::Bool, 0, expression.bool_value};
        case frontend::Expr::Kind::Name:
            return evalConstName(expression.text, expression.span, depth + 1, steps);
        case frontend::Expr::Kind::Unary: {
            if (expression.operand && expression.operand->kind == frontend::Expr::Kind::Integer) {
                Literal literal;
                if (parseLiteral(expression.operand->text, literal) &&
                    (literal.suffix.empty() || literal.suffix == "i32") &&
                    literal.magnitude == 2147483648ULL) {
                    return ConstValue{TypeKind::I32, std::numeric_limits<std::int32_t>::min(),
                                      false};
                }
            }
            auto operand = evalConst(*expression.operand, depth + 1, steps);
            if (!operand) {
                return std::nullopt;
            }
            if (operand->type != TypeKind::I32) {
                add("E0305", expression.span, "constant negation requires `i32`");
                return std::nullopt;
            }
            const std::int64_t value = -static_cast<std::int64_t>(operand->integer);
            if (value < std::numeric_limits<std::int32_t>::min() ||
                value > std::numeric_limits<std::int32_t>::max()) {
                add("E0305", expression.span, "constant negation overflows");
                return std::nullopt;
            }
            return ConstValue{TypeKind::I32, static_cast<std::int32_t>(value), false};
        }
        case frontend::Expr::Kind::Cast: {
            if (!expression.operand) {
                return std::nullopt;
            }
            auto value = evalConst(*expression.operand, depth + 1, steps);
            if (!value || value->type != TypeKind::I32 ||
                expression.cast_type.kind != frontend::Type::Kind::I32) {
                add("E0305", expression.span, "only `i32 as i32` is allowed in constants");
                return std::nullopt;
            }
            return value;
        }
        case frontend::Expr::Kind::If: {
            auto condition = evalConst(*expression.condition, depth + 1, steps);
            if (!condition || condition->type != TypeKind::Bool) {
                add("E0305", expression.span, "constant `if` condition must be `bool`");
                return std::nullopt;
            }
            const frontend::Block* selected =
                condition->boolean ? expression.then_block.get() : expression.else_block.get();
            if (selected != nullptr && selected->statements.empty() && selected->tail) {
                auto value = evalConst(*selected->tail, depth + 1, steps);
                if (value.has_value()) {
                    TypeKind other = TypeKind::Error;
                    if (condition->boolean) {
                        if (expression.else_if) {
                            other = constExprType(*expression.else_if, depth + 1);
                        } else if (expression.else_block) {
                            other = constBlockType(*expression.else_block, depth + 1);
                        }
                    } else {
                        other = constBlockType(*expression.then_block, depth + 1);
                    }
                    if (value->type != TypeKind::Error && other != TypeKind::Error &&
                        value->type != other) {
                        add("E0301", expression.span,
                            "if branches have incompatible types `" +
                                std::string(typeName(value->type)) + "` and `" +
                                std::string(typeName(other)) + "`");
                    }
                }
                return value;
            }
            if (!condition->boolean && expression.else_if) {
                auto value = evalConst(*expression.else_if, depth + 1, steps);
                if (value.has_value()) {
                    const TypeKind other = constBlockType(*expression.then_block, depth + 1);
                    if (value->type != TypeKind::Error && other != TypeKind::Error &&
                        value->type != other) {
                        add("E0301", expression.span,
                            "if branches have incompatible types `" +
                                std::string(typeName(value->type)) + "` and `" +
                                std::string(typeName(other)) + "`");
                    }
                }
                return value;
            }
            add("E0305", expression.span, "constant `if` has no selected branch");
            return std::nullopt;
        }
        case frontend::Expr::Kind::While:
            add("E0305", expression.span, "constant `while` is not supported");
            return std::nullopt;
        case frontend::Expr::Kind::Block: {
            if (!expression.block || !expression.block->statements.empty() ||
                !expression.block->tail) {
                add("E0305", expression.span, "constant block must contain only a tail expression");
                return std::nullopt;
            }
            return evalConst(*expression.block->tail, depth + 1, steps);
        }
        case frontend::Expr::Kind::Binary: {
            auto lhs = evalConst(*expression.lhs, depth + 1, steps);
            auto rhs = evalConst(*expression.rhs, depth + 1, steps);
            if (!lhs || !rhs) {
                return std::nullopt;
            }
            if (lhs->type != rhs->type) {
                add("E0305", expression.span, "constant operands are incompatible");
                return std::nullopt;
            }
            if (expression.binary_op == frontend::Expr::BinaryOp::Equal ||
                expression.binary_op == frontend::Expr::BinaryOp::NotEqual) {
                const bool equal = lhs->type == TypeKind::I32 ? lhs->integer == rhs->integer
                                                              : lhs->boolean == rhs->boolean;
                return ConstValue{TypeKind::Bool, 0,
                                  expression.binary_op == frontend::Expr::BinaryOp::Equal ? equal
                                                                                          : !equal};
            }
            if (lhs->type != TypeKind::I32) {
                add("E0305", expression.span, "constant arithmetic requires `i32`");
                return std::nullopt;
            }
            if (expression.binary_op == frontend::Expr::BinaryOp::Less ||
                expression.binary_op == frontend::Expr::BinaryOp::LessEqual ||
                expression.binary_op == frontend::Expr::BinaryOp::Greater ||
                expression.binary_op == frontend::Expr::BinaryOp::GreaterEqual) {
                bool result = false;
                switch (expression.binary_op) {
                case frontend::Expr::BinaryOp::Less:
                    result = lhs->integer < rhs->integer;
                    break;
                case frontend::Expr::BinaryOp::LessEqual:
                    result = lhs->integer <= rhs->integer;
                    break;
                case frontend::Expr::BinaryOp::Greater:
                    result = lhs->integer > rhs->integer;
                    break;
                default:
                    result = lhs->integer >= rhs->integer;
                    break;
                }
                return ConstValue{TypeKind::Bool, 0, result};
            }
            const std::int64_t a = lhs->integer;
            const std::int64_t b = rhs->integer;
            std::int64_t value = 0;
            switch (expression.binary_op) {
            case frontend::Expr::BinaryOp::Add:
                value = a + b;
                break;
            case frontend::Expr::BinaryOp::Subtract:
                value = a - b;
                break;
            case frontend::Expr::BinaryOp::Multiply:
                value = a * b;
                break;
            case frontend::Expr::BinaryOp::Divide:
                if (b == 0) {
                    add("E0305", expression.span, "constant division by zero");
                    return std::nullopt;
                }
                value = a / b;
                break;
            case frontend::Expr::BinaryOp::Remainder:
                if (b == 0) {
                    add("E0305", expression.span, "constant remainder by zero");
                    return std::nullopt;
                }
                if (a == std::numeric_limits<std::int32_t>::min() && b == -1) {
                    add("E0305", expression.span, "constant remainder overflows");
                    return std::nullopt;
                }
                value = a % b;
                break;
            default:
                add("E0305", expression.span, "unsupported constant operation");
                return std::nullopt;
            }
            if (value < std::numeric_limits<std::int32_t>::min() ||
                value > std::numeric_limits<std::int32_t>::max()) {
                add("E0305", expression.span, "constant arithmetic overflows");
                return std::nullopt;
            }
            return ConstValue{TypeKind::I32, static_cast<std::int32_t>(value), false};
        }
        default:
            add("E0305", expression.span, "expression is not allowed in a constant");
            return std::nullopt;
        }
    }

    [[nodiscard]] bool isError(const TypeKind type) const noexcept {
        return type == TypeKind::Error;
    }

    void checkAssignable(const TypeKind actual, const TypeKind expected, const frontend::Span span,
                         const std::string_view context) {
        if (isError(actual) || isError(expected)) {
            return;
        }
        if (actual == expected || actual == TypeKind::Never) {
            return;
        }
        add("E0301", span,
            "type mismatch in " + std::string(context) + ": expected `" + typeName(expected) +
                "`, found `" + typeName(actual) + "`");
    }

    void analyzeFunction(const frontend::Function& function) {
        current_file_ = function.file;
        HirFunction hir;
        hir.name = function.name;
        hir.file = function.file;
        hir.result = convertType(function.result);
        hir.span = function.span;
        hir.is_extern = function.is_extern;
        hir.is_c_abi = function.is_c_abi;
        hir.is_unsafe = function.is_unsafe;
        hir.is_declaration = function.is_declaration;
        hir.is_test = function.is_test;
        if (hir.is_test) {
            if (hir.is_extern || hir.is_c_abi) {
                add("E0101", function.span, "`#[test]` is not allowed on extern functions");
            }
            if (!function.parameters.empty()) {
                add("E0101", function.span, "`#[test]` functions must take no arguments");
            }
            if (hir.result != TypeKind::Unit) {
                add("E0101", function.span, "`#[test]` functions must return `unit`");
            }
            if (function.is_unsafe) {
                add("E0101", function.span, "`#[test]` is not allowed on unsafe functions");
            }
        }
        hir.link_name = function.link_name;
        local_count_ = 0;
        scopes_.clear();
        scopes_.emplace_back();
        current_result_ = hir.result;

        for (const frontend::Parameter& parameter : function.parameters) {
            if (scopes_.back().contains(parameter.name)) {
                add("E0202", parameter.span, "duplicate parameter `" + parameter.name + "`");
                continue;
            }
            const std::size_t id = local_count_++;
            const TypeKind type = convertType(parameter.type);
            scopes_.back().emplace(parameter.name,
                                   Local{id, type, parameter.name, parameter.span, false});
            hir.parameters.push_back(HirParameter{parameter.name, type, parameter.span});
        }

        if (function.is_declaration) {
            hir.body.type = hir.result;
            hir.local_count = local_count_;
            functions_.push_back(std::move(hir));
            return;
        }

        analyzeBlock(function.body, hir.body);
        warnUnusedScope(scopes_.front());
        checkAssignable(hir.body.type, hir.result, function.body.span,
                        "function `" + function.name + "` body");
        hir.local_count = local_count_;
        functions_.push_back(std::move(hir));
    }

    void analyzeBlock(const frontend::Block& block, HirBlock& hir) {
        hir.span = block.span;
        scopes_.emplace_back();
        bool last_return = false;
        for (const frontend::Stmt& statement : block.statements) {
            last_return = false;
            switch (statement.kind) {
            case frontend::Stmt::Kind::Let:
                analyzeLet(statement, hir);
                break;
            case frontend::Stmt::Kind::Assign:
                analyzeAssign(statement, hir);
                break;
            case frontend::Stmt::Kind::Return:
                analyzeReturn(statement, hir);
                last_return = true;
                break;
            case frontend::Stmt::Kind::ExprStmt:
                analyzeStatementExpression(statement, hir);
                break;
            case frontend::Stmt::Kind::Break:
            case frontend::Stmt::Kind::Continue: {
                if (loop_depth_ == 0) {
                    add("E0503", statement.span,
                        statement.kind == frontend::Stmt::Kind::Break
                            ? "`break` outside of a loop"
                            : "`continue` outside of a loop");
                    // The statement diverges, so the block carries no value of its own.
                    last_return = true;
                    break;
                }
                HirStmt out;
                out.kind = statement.kind == frontend::Stmt::Kind::Break ? HirStmt::Kind::Break : HirStmt::Kind::Continue;
                out.span = statement.span;
                out.type = TypeKind::Unit;
                hir.statements.push_back(std::move(out));
                break;
            }
            case frontend::Stmt::Kind::Error:
                break;
            }
        }
        if (block.tail) {
            HirStmt tail;
            tail.kind = HirStmt::Kind::ExprStmt;
            tail.span = block.tail->span;
            tail.type = analyzeExpr(*block.tail, tail.expr);
            hir.tail = std::move(tail.expr);
            hir.type = tail.type;
        } else {
            hir.type = last_return ? TypeKind::Never : TypeKind::Unit;
        }
        warnUnusedScope(scopes_.back());
        scopes_.pop_back();
    }

    void analyzeLet(const frontend::Stmt& statement, HirBlock& hir) {
        HirStmt out;
        out.kind = HirStmt::Kind::Let;
        out.span = statement.span;
        TypeKind type = TypeKind::Error;
        if (statement.expr) {
            type = analyzeExpr(*statement.expr, out.expr);
        }
        if (statement.has_type) {
            const TypeKind declared = convertType(statement.type);
            checkAssignable(type, declared, statement.span, "let initializer");
            type = declared;
        } else if (type == TypeKind::Never) {
            add("E0302", statement.span,
                "cannot infer a local type from an expression that never returns");
            type = TypeKind::Error;
        }
        if (type != TypeKind::I32 && type != TypeKind::Bool && !isInteger(type) &&
            !isFloat(type) && type != TypeKind::Error) {
            add("E0701", statement.span, "unsupported local binding type");
            type = TypeKind::Error;
        }
        out.local = local_count_++;
        out.type = type;
        out.mutable_binding = statement.mutable_binding;
        out.name = statement.name;
        if (scopes_.back().contains(statement.name)) {
            add("E0202", statement.span, "duplicate local binding `" + statement.name + "`");
        } else {
            scopes_.back().emplace(statement.name,
                                   Local{out.local, type, statement.name, statement.span, false, statement.mutable_binding});
        }
        hir.statements.push_back(std::move(out));
    }

    void analyzeAssign(const frontend::Stmt& statement, HirBlock& hir) {
        Local* local = lookup(statement.name);
        if (local == nullptr) {
            add("E0201", statement.span, "unknown variable `" + statement.name + "`");
            HirStmt out;
            out.kind = HirStmt::Kind::Assign;
            out.span = statement.span;
            out.type = TypeKind::Error;
            hir.statements.push_back(std::move(out));
            return;
        }
        if (!local->mutable_binding) {
            add("E0409", statement.span, "cannot assign to immutable binding `" + statement.name + "`");
            HirStmt out;
            out.kind = HirStmt::Kind::Assign;
            out.span = statement.span;
            out.type = TypeKind::Error;
            hir.statements.push_back(std::move(out));
            return;
        }
        HirStmt out;
        out.kind = HirStmt::Kind::Assign;
        out.span = statement.span;
        out.local = local->id;
        out.type = analyzeExpr(*statement.expr, out.expr);
        if (!isError(out.type) && out.type != local->type) {
            add("E0301", statement.span,
                "assignment type mismatch: expected `" + std::string(typeName(local->type)) +
                    "`, found `" + std::string(typeName(out.type)) + "`");
            out.type = TypeKind::Error;
        }
        hir.statements.push_back(std::move(out));
    }


    void analyzeReturn(const frontend::Stmt& statement, HirBlock& hir) {
        HirStmt out;
        out.kind = HirStmt::Kind::Return;
        out.span = statement.span;
        TypeKind type = TypeKind::Unit;
        if (statement.expr) {
            type = analyzeExpr(*statement.expr, out.expr);
        }
        out.type = type;
        checkAssignable(type, current_result_, statement.span, "return statement");
        hir.statements.push_back(std::move(out));
    }

    void analyzeStatementExpression(const frontend::Stmt& statement, HirBlock& hir) {
        if (!statement.expr) {
            return;
        }
        HirStmt out;
        out.kind = HirStmt::Kind::ExprStmt;
        out.span = statement.span;
        out.type = analyzeExpr(*statement.expr, out.expr);
        const bool allowed_statement =
            (out.expr->kind == HirExpr::Kind::Call ||
             out.expr->kind == HirExpr::Kind::While ||
             out.expr->kind == HirExpr::Kind::For ||
             out.expr->kind == HirExpr::Kind::If ||
             out.expr->kind == HirExpr::Kind::Block) &&
            out.type == TypeKind::Unit;
        if (!isError(out.type) && !allowed_statement) {
            add("E0701", statement.span,
                "expression statements must be direct calls returning `unit`");
            out.type = TypeKind::Error;
        }
        hir.statements.push_back(std::move(out));
    }

    [[nodiscard]] std::unique_ptr<HirStmt> analyzeForPart(const frontend::Stmt& statement) {
        HirBlock scratch;
        switch (statement.kind) {
        case frontend::Stmt::Kind::Let:
            analyzeLet(statement, scratch);
            break;
        case frontend::Stmt::Kind::Assign:
            analyzeAssign(statement, scratch);
            break;
        case frontend::Stmt::Kind::ExprStmt:
            analyzeStatementExpression(statement, scratch);
            break;
        default:
            add("E0101", statement.span, "unsupported `for` clause");
            return nullptr;
        }
        if (scratch.statements.empty()) {
            return nullptr;
        }
        return std::make_unique<HirStmt>(std::move(scratch.statements.front()));
    }

    TypeKind analyzeFor(const frontend::Expr& expression, std::unique_ptr<HirExpr>& out) {
        if (!expression.condition || !expression.for_body) {
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        out = makeExpr(HirExpr::Kind::For, TypeKind::Unit, expression.span);
        scopes_.emplace_back();
        if (expression.for_init) {
            out->for_init = analyzeForPart(*expression.for_init);
        }
        const TypeKind condition_type = analyzeExpr(*expression.condition, out->condition);
        if (!isError(condition_type) && condition_type != TypeKind::Bool) {
            add("E0301", expression.condition->span,
                "for condition must be `bool`, found `" +
                    std::string(typeName(condition_type)) + "`");
        }
        out->for_body = std::make_unique<HirBlock>();
        ++loop_depth_;
        analyzeBlock(*expression.for_body, *out->for_body);
        --loop_depth_;
        if (expression.for_step) {
            out->for_step = analyzeForPart(*expression.for_step);
        }
        warnUnusedScope(scopes_.back());
        scopes_.pop_back();
        return TypeKind::Unit;
    }

    [[nodiscard]] TypeKind analyzeExpr(const frontend::Expr& expression,
                                       std::unique_ptr<HirExpr>& out) {
        switch (expression.kind) {
        case frontend::Expr::Kind::Integer:
            return analyzeInteger(expression, out);
        case frontend::Expr::Kind::Float:
            return analyzeFloat(expression, out);
        case frontend::Expr::Kind::Bool: {
            out = makeExpr(HirExpr::Kind::Bool, TypeKind::Bool, expression.span);
            out->bool_value = expression.bool_value;
            return TypeKind::Bool;
        }
        case frontend::Expr::Kind::Unit:
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Unit, expression.span);
            return TypeKind::Unit;
        case frontend::Expr::Kind::Name:
            return analyzeName(expression, out);
        case frontend::Expr::Kind::Unary:
            return analyzeUnary(expression, out);
        case frontend::Expr::Kind::Binary:
            return analyzeBinary(expression, out);
        case frontend::Expr::Kind::Call:
            return analyzeCall(expression, out);
        case frontend::Expr::Kind::Cast:
            return analyzeCast(expression, out);
        case frontend::Expr::Kind::If:
            return analyzeIf(expression, out);
        case frontend::Expr::Kind::While: {
            if (!expression.condition || !expression.while_body) {
                out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
                return TypeKind::Error;
            }
            out = makeExpr(HirExpr::Kind::While, TypeKind::Unit, expression.span);
            const TypeKind condition_type = analyzeExpr(*expression.condition, out->condition);
            if (!isError(condition_type) && condition_type != TypeKind::Bool) {
                add("E0301", expression.condition->span,
                    "while condition must be `bool`, found `" + std::string(typeName(condition_type)) + "`");
            }
            out->while_body = std::make_unique<HirBlock>();
            ++loop_depth_;
            analyzeBlock(*expression.while_body, *out->while_body);
            --loop_depth_;
            return TypeKind::Unit;
        }
        case frontend::Expr::Kind::For:
            return analyzeFor(expression, out);
        case frontend::Expr::Kind::Block:
            return analyzeBlockExpression(expression, out);
        case frontend::Expr::Kind::Unsafe:
            out = makeExpr(HirExpr::Kind::Block, TypeKind::Error, expression.span);
            out->block = std::make_unique<HirBlock>();
            ++unsafe_depth_;
            analyzeBlock(*expression.block, *out->block);
            --unsafe_depth_;
            out->type = out->block->type;
            return out->type;
        case frontend::Expr::Kind::Error:
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
        return TypeKind::Error;
    }

    [[nodiscard]] TypeKind analyzeInteger(const frontend::Expr& expression,
                                          std::unique_ptr<HirExpr>& out) {
        Literal literal;
        if (!parseLiteral(expression.text, literal)) {
            add("E0002", expression.span, "integer literal is malformed");
            out = makeExpr(HirExpr::Kind::Integer, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        const TypeKind type = literal.suffix.empty() ? TypeKind::I32
                                                     : literalSuffixType(literal.suffix);
        if (type == TypeKind::Error ||
            literal.magnitude > (1ULL << 63U)) {
            add("E0002", expression.span, "integer literal rejected: magnitude over int64");
            out = makeExpr(HirExpr::Kind::Integer, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        if ((type == TypeKind::I8 || type == TypeKind::I16 || type == TypeKind::I32 ||
             type == TypeKind::U8 || type == TypeKind::U16 || type == TypeKind::U32) &&
            literal.magnitude == (1ULL << 31)) {
            out = makeExpr(HirExpr::Kind::Integer, type, expression.span);
            out->integer = std::numeric_limits<std::int32_t>::min();
            return type;
        }
        if ((type == TypeKind::I64 || type == TypeKind::Isize || type == TypeKind::U64 ||
             type == TypeKind::Usize) &&
            literal.magnitude == (1ULL << 63)) {
            out = makeExpr(HirExpr::Kind::Integer, type, expression.span);
            out->integer = std::numeric_limits<std::int64_t>::min();
            return type;
        }
        const std::int64_t value = type == TypeKind::I32
                                       ? static_cast<std::int64_t>(static_cast<std::int32_t>(literal.magnitude))
                                       : type == TypeKind::I64 || type == TypeKind::Isize
                                             ? static_cast<std::int64_t>(literal.magnitude)
                                             : static_cast<std::int64_t>(literal.magnitude);
        out = makeExpr(HirExpr::Kind::Integer, type, expression.span);
        out->integer = value;
        return type;
    }

    [[nodiscard]] TypeKind analyzeFloat(const frontend::Expr& expression,
                                        std::unique_ptr<HirExpr>& out) {
        const bool f32_suffix = std::string_view(expression.text).ends_with("f32");
        const std::string_view text(expression.text.data(),
                                    expression.text.size() - (f32_suffix ? 3U : 0U));
        double value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
            add("E0002", expression.span, "invalid floating literal");
            out = makeExpr(HirExpr::Kind::Float, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        const TypeKind type = f32_suffix ? TypeKind::F32 : TypeKind::F64;
        out = makeExpr(HirExpr::Kind::Float, type, expression.span);
        out->floating = value;
        return type;
    }

    [[nodiscard]] TypeKind analyzeName(const frontend::Expr& expression,
                                       std::unique_ptr<HirExpr>& out) {
        Local* found = lookup(expression.text);
        if (found == nullptr) {
            if (const_failed_.contains(expression.text)) {
                out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
                return TypeKind::Error;
            }
            if (const auto constant = constants_.find(expression.text);
                constant != constants_.end()) {
                if (constant->second.type == TypeKind::I32) {
                    out = makeExpr(HirExpr::Kind::Integer, TypeKind::I32, expression.span);
                    out->integer = constant->second.integer;
                    return TypeKind::I32;
                }
                out = makeExpr(HirExpr::Kind::Bool, TypeKind::Bool, expression.span);
                out->bool_value = constant->second.boolean;
                return TypeKind::Bool;
            }
            if (function_index_.contains(expression.text)) {
                add("E0701", expression.span, "function values are unsupported in this MVP");
            } else {
                add("E0201", expression.span, "unknown name `" + expression.text + "`");
            }
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        found->used = true;
        out = makeExpr(HirExpr::Kind::Local, found->type, expression.span);
        out->local = found->id;
        return found->type;
    }

    [[nodiscard]] TypeKind analyzeUnary(const frontend::Expr& expression,
                                        std::unique_ptr<HirExpr>& out) {
        std::vector<const frontend::Expr*> chain;
        const frontend::Expr* base = &expression;
        while (base->kind == frontend::Expr::Kind::Unary) {
            chain.push_back(base);
            base = base->operand.get();
        }

        std::unique_ptr<HirExpr> current;
        TypeKind type = TypeKind::Error;
        std::size_t remaining = chain.size();

        if (!chain.empty() && chain.back()->unary_op == frontend::Expr::UnaryOp::Negate &&
            base->kind == frontend::Expr::Kind::Integer) {
            Literal literal;
            if (parseLiteral(base->text, literal) &&
                (literal.suffix.empty() || literal.suffix == "i32") &&
                literal.magnitude == 2147483648ULL) {
                const frontend::Span negation = chain.back()->span;
                current = makeExpr(HirExpr::Kind::Integer, TypeKind::I32,
                                   frontend::Span{negation.byte_start, base->span.byte_end});
                current->integer = std::numeric_limits<std::int32_t>::min();
                type = TypeKind::I32;
                chain.pop_back();
                --remaining;
            }
        }
        if (current == nullptr) {
            type = analyzeExpr(*base, current);
        }

        for (std::size_t applied = 0; applied < remaining; ++applied) {
            const frontend::Expr& unary = *chain[chain.size() - 1 - applied];
            if (unary.unary_op == frontend::Expr::UnaryOp::Unsupported) {
                add("E0701", unary.span, "unsupported unary operator");
                type = TypeKind::Error;
            } else if (!isError(type) && !isInteger(type) && !isFloat(type)) {
                add("E0701", unary.span, "unsupported unary operator");
                type = TypeKind::Error;
            }
            if (type == TypeKind::Error) {
                continue;
            }
            auto node = makeExpr(HirExpr::Kind::Unary, type, unary.span);
            node->span.byte_end = current->span.byte_end;
            node->unary_op = unary.unary_op == frontend::Expr::UnaryOp::BoolNot
                                 ? HirExpr::UnaryOp::BoolNot
                                 : unary.unary_op == frontend::Expr::UnaryOp::BitNot
                                       ? HirExpr::UnaryOp::BitNot
                                       : HirExpr::UnaryOp::Negate;
            node->operand = std::move(current);
            current = std::move(node);
        }
        out = std::move(current);
        return type;
    }

    [[nodiscard]] TypeKind analyzeBinary(const frontend::Expr& expression,
                                         std::unique_ptr<HirExpr>& out) {
        std::vector<std::pair<frontend::Expr::BinaryOp, const frontend::Expr*>> rights;
        const frontend::Expr* base = &expression;
        while (base->kind == frontend::Expr::Kind::Binary) {
            rights.emplace_back(base->binary_op, base->rhs.get());
            base = base->lhs.get();
        }

        std::unique_ptr<HirExpr> current;
        TypeKind currentType = analyzeExpr(*base, current);
        for (auto iterator = rights.rbegin(); iterator != rights.rend(); ++iterator) {
            std::unique_ptr<HirExpr> right;
            const TypeKind rightType = analyzeExpr(*iterator->second, right);
            const frontend::Span operation_span{current->span.byte_start, right->span.byte_end};
            const TypeKind result =
                checkBinary(iterator->first, currentType, rightType, operation_span);
            if (result == TypeKind::Error) {
                currentType = TypeKind::Error;
                continue;
            }
            auto node = makeExpr(HirExpr::Kind::Binary, result,
                                 frontend::Span{current->span.byte_start, right->span.byte_end});
            node->binary_op = convertBinary(iterator->first);
            node->lhs = std::move(current);
            node->rhs = std::move(right);
            current = std::move(node);
            currentType = result;
        }
        out = std::move(current);
        return currentType;
    }

    [[nodiscard]] TypeKind checkBinary(const frontend::Expr::BinaryOp op, const TypeKind lhs,
                                       const TypeKind rhs, const frontend::Span span) {
        if (isError(lhs) || isError(rhs)) {
            return TypeKind::Error;
        }
        if (isArithmetic(op)) {
            if (isFloat(lhs) && lhs == rhs &&
                op != frontend::Expr::BinaryOp::Remainder &&
                op != frontend::Expr::BinaryOp::BitAnd &&
                op != frontend::Expr::BinaryOp::BitOr &&
                op != frontend::Expr::BinaryOp::BitXor &&
                op != frontend::Expr::BinaryOp::Shl &&
                op != frontend::Expr::BinaryOp::Shr) {
                return lhs;
            }
            if (!isInteger(lhs) || lhs != rhs) {
                add("E0301", span, "arithmetic operands must have the same integer type");
                return TypeKind::Error;
            }
            if ((op == frontend::Expr::BinaryOp::Divide ||
                 op == frontend::Expr::BinaryOp::Remainder ||
                 op == frontend::Expr::BinaryOp::Shl || op == frontend::Expr::BinaryOp::Shr) &&
                (lhs == TypeKind::U8 || lhs == TypeKind::U16)) {
                add("E0301", span, "operation is not supported for this integer width");
                return TypeKind::Error;
            }
            return lhs;
        }
        if (isEquality(op)) {
            if (lhs != rhs || (!isInteger(lhs) && !isFloat(lhs) && lhs != TypeKind::Bool)) {
                add("E0301", span, "equality operands must have the same scalar type");
                return TypeKind::Error;
            }
            return TypeKind::Bool;
        }
        if (op == frontend::Expr::BinaryOp::LogicalAnd ||
            op == frontend::Expr::BinaryOp::LogicalOr) {
            if (lhs != TypeKind::Bool || rhs != TypeKind::Bool) {
                add("E0301", span, "logical operands must be `bool`");
                return TypeKind::Error;
            }
            return TypeKind::Bool;
        }
        if (lhs != rhs || (!isInteger(lhs) && !isFloat(lhs))) {
            add("E0301", span, "ordered comparisons require matching numeric operands");
            return TypeKind::Error;
        }
        return TypeKind::Bool;
    }

    [[nodiscard]] TypeKind analyzeCast(const frontend::Expr& expression,
                                       std::unique_ptr<HirExpr>& out) {
        std::unique_ptr<HirExpr> operand;
        const TypeKind operand_type = analyzeExpr(*expression.operand, operand);
        const TypeKind target = convertType(expression.cast_type);
        const bool integer_target = isInteger(target);
        const bool integer_source = isInteger(operand_type);
        const bool float_target = isFloat(target);
        const bool float_source = isFloat(operand_type);
        if (isError(operand_type) || isError(target)) {
            out = makeExpr(HirExpr::Kind::Cast, TypeKind::Error, expression.span);
            out->operand = std::move(operand);
            out->cast_target = TypeKind::Error;
            return TypeKind::Error;
        }
        if (target == TypeKind::Bool || target == TypeKind::I8 || target == TypeKind::I16 ||
            target == TypeKind::Isize || target == TypeKind::U8 ||
            target == TypeKind::U16 || target == TypeKind::U32 || target == TypeKind::U64 ||
            target == TypeKind::Usize) {
            add("E0701", expression.span, "unsupported scalar cast");
            out = makeExpr(HirExpr::Kind::Cast, TypeKind::Error, expression.span);
            out->operand = std::move(operand);
            out->cast_target = TypeKind::Error;
            return TypeKind::Error;
        }
        if (!(integer_target && (integer_source || float_source || operand_type == TypeKind::Bool)) &&
            !(float_target && (integer_source || float_source))) {
            add("E0301", expression.span, "unsupported scalar cast");
            out = makeExpr(HirExpr::Kind::Cast, TypeKind::Error, expression.span);
            out->operand = std::move(operand);
            out->cast_target = TypeKind::Error;
            return TypeKind::Error;
        }
        out = makeExpr(HirExpr::Kind::Cast, target, expression.span);
        out->operand = std::move(operand);
        out->cast_target = target;
        return target;
    }

    [[nodiscard]] TypeKind analyzeCall(const frontend::Expr& expression,
                                       std::unique_ptr<HirExpr>& out) {
        out = makeExpr(HirExpr::Kind::Call, TypeKind::Error, expression.span);
        out->callee = expression.callee;
        std::vector<TypeKind> argumentTypes;
        argumentTypes.reserve(expression.arguments.size());
        for (const std::unique_ptr<frontend::Expr>& argument : expression.arguments) {
            std::unique_ptr<HirExpr> lowered;
            argumentTypes.push_back(analyzeExpr(*argument, lowered));
            out->arguments.push_back(std::move(lowered));
        }

        if (Local* shadowed = lookup(expression.callee); shadowed != nullptr) {
            shadowed->used = true;
            add("E0701", expression.span, "calling a local value is unsupported in this MVP");
            return TypeKind::Error;
        }
        const auto found = function_index_.find(expression.callee);
        if (found == function_index_.end()) {
            add("E0201", expression.span, "unknown function `" + expression.callee + "`");
            return TypeKind::Error;
        }
        out->function_index = found->second;
        const FunctionInfo& function = signatures_[found->second];
        if (function.is_extern && unsafe_depth_ == 0) {
            add("E0410", expression.span,
                "foreign function `" + expression.callee + "` requires an unsafe block");
        }
        if (argumentTypes.size() != function.parameter_types.size()) {
            add("E0301", expression.span,
                "function `" + expression.callee + "` expects " +
                    std::to_string(function.parameter_types.size()) + " argument(s), found " +
                    std::to_string(argumentTypes.size()));
            return TypeKind::Error;
        }
        bool valid = true;
        for (std::size_t index = 0; index < argumentTypes.size(); ++index) {
            if (argumentTypes[index] != function.parameter_types[index] &&
                argumentTypes[index] != TypeKind::Never) {
                add("E0301", expression.arguments[index]->span,
                    "argument " + std::to_string(index + 1) + " of `" + expression.callee +
                        "` expects `" + typeName(function.parameter_types[index]) + "`, found `" +
                        typeName(argumentTypes[index]) + "`");
                valid = false;
            }
        }
        if (!valid) {
            return TypeKind::Error;
        }
        out->type = function.result;
        return function.result;
    }

    [[nodiscard]] TypeKind analyzeIf(const frontend::Expr& expression,
                                     std::unique_ptr<HirExpr>& out) {
        out = makeExpr(HirExpr::Kind::If, TypeKind::Error, expression.span);
        const TypeKind condition = analyzeExpr(*expression.condition, out->condition);
        if (!isError(condition) && condition != TypeKind::Bool) {
            add("E0301", expression.condition->span,
                "if condition must be `bool`, found `" + std::string(typeName(condition)) + "`");
        }
        out->then_block = std::make_unique<HirBlock>();
        analyzeBlock(*expression.then_block, *out->then_block);
        TypeKind thenType = out->then_block->type;

        TypeKind elseType = TypeKind::Unit;
        if (expression.else_block) {
            out->else_block = std::make_unique<HirBlock>();
            analyzeBlock(*expression.else_block, *out->else_block);
            elseType = out->else_block->type;
        }

        TypeKind result = TypeKind::Error;
        if (isError(thenType) || isError(elseType)) {
            result = TypeKind::Error;
        } else if (!expression.else_block) {
            if (thenType == TypeKind::Unit || thenType == TypeKind::Never) {
                result = TypeKind::Unit;
            } else {
                add("E0301", expression.span, "if without else must have unit branches");
                result = TypeKind::Error;
            }
        } else if (thenType == TypeKind::Never) {
            result = elseType;
        } else if (elseType == TypeKind::Never || thenType == elseType) {
            result = thenType;
        } else {
            add("E0301", expression.span,
                "if branches have incompatible types `" + std::string(typeName(thenType)) +
                    "` and `" + std::string(typeName(elseType)) + "`");
            result = TypeKind::Error;
        }
        out->type = result;
        return result;
    }

    [[nodiscard]] TypeKind analyzeBlockExpression(const frontend::Expr& expression,
                                                  std::unique_ptr<HirExpr>& out) {
        out = makeExpr(HirExpr::Kind::Block, TypeKind::Error, expression.span);
        out->block = std::make_unique<HirBlock>();
        analyzeBlock(*expression.block, *out->block);
        out->type = out->block->type;
        return out->type;
    }

    [[nodiscard]] std::unique_ptr<HirExpr> makeExpr(const HirExpr::Kind kind, const TypeKind type,
                                                    const frontend::Span span) const {
        auto expression = std::make_unique<HirExpr>();
        expression->kind = kind;
        expression->type = type;
        expression->span = span;
        return expression;
    }

    [[nodiscard]] Local* lookup(const std::string& name) {
        for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
            const auto found = scope->find(name);
            if (found != scope->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }

    void warnUnusedScope(const std::unordered_map<std::string, Local>& scope) {
        for (const auto& [name, local] : scope) {
            if (!local.used && !name.empty() && name.front() != '_') {
                addWarning("W0001", local.span, "unused local or parameter `" + name + "`");
            }
        }
    }

    void addWarning(const std::string_view code, const frontend::Span span, std::string message) {
        frontend::Diagnostic diagnostic;
        diagnostic.file = current_file_.empty() ? source_.path() : current_file_;
        diagnostic.severity = frontend::Severity::warning;
        diagnostic.code = std::string(code);
        diagnostic.message = std::move(message);
        diagnostic.primary = span;
        diagnostics_.add(std::move(diagnostic));
    }

    const frontend::Program& program_;
    const frontend::SourceFile& source_;
    std::string current_file_;
    std::size_t const_budget_ = 0;
    bool const_limit_hit_ = false;
    frontend::DiagnosticSink diagnostics_;
    std::vector<HirFunction> functions_;
    std::vector<FunctionInfo> signatures_;
    std::unordered_map<std::string, ConstValue> constants_;
    std::unordered_map<std::string, const frontend::Const*> const_defs_;
    std::unordered_set<std::string> const_active_;
    std::unordered_set<std::string> const_failed_;
    std::unordered_map<std::string, std::size_t> function_index_;
    std::size_t unsafe_depth_ = 0;
    std::unordered_set<std::string> function_names_;
    std::unordered_set<std::string> duplicate_functions_;
    std::vector<std::unordered_map<std::string, Local>> scopes_;
    std::size_t local_count_ = 0;
    std::size_t loop_depth_ = 0;
    TypeKind current_result_ = TypeKind::Unit;
};

} // namespace

bool SemaResult::hasErrors() const noexcept {
    for (const frontend::Diagnostic& diagnostic : diagnostics) {
        if (diagnostic.severity == frontend::Severity::error) {
            return true;
        }
    }
    return false;
}

SemaResult analyze(const frontend::Program& program, const frontend::SourceFile& source) {
    Analyzer analyzer(program, source);
    return analyzer.run();
}

} // namespace langc::sema
