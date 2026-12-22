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
    case frontend::Type::Kind::Named:
    case frontend::Type::Kind::Array:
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
    if (suffix == "i8")
        return TypeKind::I8;
    if (suffix == "i16")
        return TypeKind::I16;
    if (suffix == "i32")
        return TypeKind::I32;
    if (suffix == "i64")
        return TypeKind::I64;
    if (suffix == "isize")
        return TypeKind::Isize;
    if (suffix == "u8")
        return TypeKind::U8;
    if (suffix == "u16")
        return TypeKind::U16;
    if (suffix == "u32")
        return TypeKind::U32;
    if (suffix == "u64")
        return TypeKind::U64;
    if (suffix == "usize")
        return TypeKind::Usize;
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
        indexAggregates();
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

    // One flattened scalar local per aggregate leaf; see `flattenAggregate`.
    struct Leaf {
        std::string path;
        std::size_t local = 0;
        TypeKind type = TypeKind::Error;
    };

    struct AggregateFieldInfo {
        std::string name;
        TypeKind type = TypeKind::Error;
        std::uint32_t aggregate = kNoTypeId;
        bool has_payload = true;
        frontend::Span span;
    };

    struct AggregateInfo {
        std::string name;
        bool is_enum = false;
        std::vector<AggregateFieldInfo> fields;
        frontend::Span span;
    };

    struct Local {
        std::size_t id = 0;
        TypeKind type = TypeKind::Error;
        std::string name;
        frontend::Span span;
        bool used = false;
        bool mutable_binding = false;
        std::uint32_t aggregate = kNoTypeId;
        std::vector<Leaf> leaves;
        // Fixed arrays flatten like aggregates: one leaf per element, path is the index.
        bool is_array = false;
        TypeKind array_elem = TypeKind::Error;
    };

    struct Place {
        bool ok = false;
        bool aggregate = false;
        bool mutable_binding = false;
        std::size_t local = 0;
        TypeKind type = TypeKind::Error;
        std::uint32_t aggregate_id = kNoTypeId;
        std::string path;
        std::string name;
        const Local* binding = nullptr;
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
                if (signed_value < std::numeric_limits<std::int32_t>::min() ||
                    signed_value > std::numeric_limits<std::int32_t>::max()) {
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
        {
            TypeKind result = TypeKind::Error;
            std::uint32_t result_id = kNoTypeId;
            resolveType(function.result, result, result_id);
            if (result_id != kNoTypeId) {
                add("E0701", function.span,
                    "aggregate return types are unsupported in this milestone");
            }
        }
        local_count_ = 0;
        scopes_.clear();
        scopes_.emplace_back();
        current_result_ = hir.result;

        for (const frontend::Parameter& parameter : function.parameters) {
            if (scopes_.back().contains(parameter.name)) {
                add("E0202", parameter.span, "duplicate parameter `" + parameter.name + "`");
                continue;
            }
            TypeKind type = TypeKind::Error;
            std::uint32_t parameter_id = kNoTypeId;
            resolveType(parameter.type, type, parameter_id);
            if (parameter_id != kNoTypeId) {
                add("E0701", parameter.span,
                    "aggregate parameters are unsupported in this milestone");
                continue;
            }
            const std::size_t id = local_count_++;
            scopes_.back().emplace(
                parameter.name,
                Local{id, type, parameter.name, parameter.span, false, false, kNoTypeId, {}});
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
                out.kind = statement.kind == frontend::Stmt::Kind::Break ? HirStmt::Kind::Break
                                                                         : HirStmt::Kind::Continue;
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

    // ---- M18: structs and enums ------------------------------------------------
    // Aggregate values are flattened into one scalar local per leaf during analysis, so
    // HIR, MIR, SSA and both backends stay scalar. Layout, ABI use and pointers to
    // aggregates stay deferred until a milestone that needs them.

    const AggregateInfo* aggregateInfo(const std::uint32_t id) const {
        if (id == kNoTypeId || id >= aggregates_.size()) {
            return nullptr;
        }
        return &aggregates_[id];
    }

    [[nodiscard]] const AggregateFieldInfo* findField(const AggregateInfo& info,
                                                      const std::string_view name) const {
        for (const AggregateFieldInfo& field : info.fields) {
            if (field.name == name) {
                return &field;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const Leaf* findLeaf(const Local& local, const std::string_view path) const {
        for (const Leaf& leaf : local.leaves) {
            if (leaf.path == path) {
                return &leaf;
            }
        }
        return nullptr;
    }

    void indexAggregates() {
        const std::string root =
            program_.root_module.empty() ? std::string("crate") : program_.root_module;
        for (const frontend::AggregateDecl& declaration : program_.aggregates) {
            if (!declaration.module_path.empty() && declaration.module_path != root) {
                foreign_aggregates_.emplace(declaration.name, declaration.module_path);
                continue;
            }
            if (aggregate_index_.contains(declaration.name)) {
                add("E0202", declaration.span,
                    "duplicate `" +
                        std::string(declaration.kind == frontend::AggregateDecl::Kind::Enum
                                        ? "enum"
                                        : "struct") +
                        " `" + declaration.name + "`");
                continue;
            }
            AggregateInfo info;
            info.name = declaration.name;
            info.is_enum = declaration.kind == frontend::AggregateDecl::Kind::Enum;
            info.span = declaration.span;
            aggregate_index_.emplace(declaration.name,
                                     static_cast<std::uint32_t>(aggregates_.size()));
            aggregates_.push_back(std::move(info));
        }
        for (const frontend::AggregateDecl& declaration : program_.aggregates) {
            const auto found = aggregate_index_.find(declaration.name);
            if (found == aggregate_index_.end()) {
                continue;
            }
            AggregateInfo& info = aggregates_[found->second];
            if (!info.fields.empty()) {
                continue;
            }
            for (const frontend::FieldDecl& field : declaration.fields) {
                if (findField(info, field.name) != nullptr) {
                    add("E0202", field.span, "duplicate field or variant `" + field.name + "`");
                    continue;
                }
                AggregateFieldInfo out;
                out.name = field.name;
                out.span = field.span;
                if (info.is_enum && !field.has_type) {
                    out.has_payload = false;
                    out.type = TypeKind::Unit;
                    info.fields.push_back(std::move(out));
                    continue;
                }
                TypeKind type = TypeKind::Error;
                std::uint32_t aggregate = kNoTypeId;
                resolveType(field.type, type, aggregate);
                if (type == TypeKind::Error) {
                    continue;
                }
                if (info.is_enum && aggregate != kNoTypeId) {
                    add("E0701", field.span, "enum payloads must be scalar in this milestone");
                    continue;
                }
                out.type = type;
                out.aggregate = aggregate;
                info.fields.push_back(std::move(out));
            }
        }
    }

    void resolveType(const frontend::Type& type, TypeKind& out_type, std::uint32_t& out_id) {
        out_type = TypeKind::Error;
        out_id = kNoTypeId;
        if (type.kind == frontend::Type::Kind::Array) {
            // Array annotations are handled by `analyzeLet`; every other position (parameters,
            // results, fields, payloads) is deferred because there is no array ABI yet.
            add("E0701", type.span,
                type.is_slice ? "slice types are unsupported in this milestone"
                              : "array types are unsupported in this position in this milestone");
            return;
        }
        if (type.kind != frontend::Type::Kind::Named) {
            out_type = convertType(type);
            return;
        }
        const auto found = aggregate_index_.find(type.name);
        if (found == aggregate_index_.end()) {
            const auto foreign = foreign_aggregates_.find(type.name);
            if (foreign != foreign_aggregates_.end()) {
                add("E0701", type.span,
                    "`" + type.name + "` is declared in module `" + foreign->second +
                        "`; cross-module aggregates are unsupported in this milestone");
                return;
            }
            add("E0201", type.span, "unknown type `" + type.name + "`");
            return;
        }
        out_id = found->second;
        out_type = TypeKind::Unit; // aggregate; the type id carries the real type
    }

    void flattenAggregate(const std::uint32_t id, const std::string& prefix,
                          const std::size_t depth,
                          std::vector<std::pair<std::string, TypeKind>>& out) {
        const AggregateInfo& info = aggregates_[id];
        if (depth > 32) {
            add("E0701", info.span,
                "aggregate `" + info.name + "` is recursive or nested too deeply");
            return;
        }
        if (info.is_enum) {
            out.emplace_back(prefix + "__tag", TypeKind::U32);
            for (const AggregateFieldInfo& field : info.fields) {
                if (!field.has_payload) {
                    continue;
                }
                if (field.aggregate != kNoTypeId) {
                    add("E0701", field.span,
                        "aggregate enum payloads are unsupported in this milestone");
                    continue;
                }
                out.emplace_back(prefix + "__payload." + field.name, field.type);
            }
            return;
        }
        for (const AggregateFieldInfo& field : info.fields) {
            const std::string path = prefix + field.name;
            if (field.aggregate == kNoTypeId) {
                out.emplace_back(path, field.type);
            } else {
                flattenAggregate(field.aggregate, path + ".", depth + 1, out);
            }
        }
    }

    [[nodiscard]] Local viewOf(const Local& binding, const std::string& prefix,
                               const std::uint32_t id) const {
        Local view;
        view.aggregate = id;
        view.name = binding.name;
        view.mutable_binding = binding.mutable_binding;
        view.used = true;
        view.type = TypeKind::Unit;
        const std::string lead = prefix.empty() ? std::string() : prefix + ".";
        for (const Leaf& leaf : binding.leaves) {
            if (!leaf.path.starts_with(lead)) {
                continue;
            }
            view.leaves.push_back(Leaf{leaf.path.substr(lead.size()), leaf.local, leaf.type});
        }
        return view;
    }

    void emitLeafWrite(HirBlock& out, const Leaf& leaf, const bool declare,
                       const bool mutable_binding, std::unique_ptr<HirExpr> expr,
                       const frontend::Span span) {
        HirStmt statement;
        statement.kind = declare ? HirStmt::Kind::Let : HirStmt::Kind::Assign;
        statement.span = span;
        statement.local = leaf.local;
        statement.type = leaf.type;
        statement.name = declare ? leaf.path : std::string();
        statement.mutable_binding = mutable_binding;
        statement.expr = std::move(expr);
        out.statements.push_back(std::move(statement));
    }

    bool emitAggregateCopy(const Place& source, const Local& target, const bool declare,
                           HirBlock& out, const frontend::Span span) {
        if (!source.aggregate || source.binding == nullptr) {
            add("E0301", span,
                "type mismatch: expected `" + aggregates_[target.aggregate].name +
                    "`, found a scalar value");
            return false;
        }
        if (source.aggregate_id != target.aggregate) {
            add("E0301", span,
                "type mismatch: expected `" + aggregates_[target.aggregate].name + "`, found `" +
                    aggregates_[source.aggregate_id].name + "`");
            return false;
        }
        const Local view = viewOf(*source.binding, source.path, source.aggregate_id);
        for (const Leaf& leaf : target.leaves) {
            const Leaf* from = findLeaf(view, leaf.path);
            if (from == nullptr) {
                add("E0701", span, "unsupported aggregate copy");
                return false;
            }
            auto expr = makeExpr(HirExpr::Kind::Local, leaf.type, span);
            expr->local = from->local;
            emitLeafWrite(out, leaf, declare, target.mutable_binding, std::move(expr), span);
        }
        return true;
    }

    // Resolves an aggregate name declared in the current module; a dependency's declaration is
    // a scope error so its types cannot leak into this module.
    [[nodiscard]] bool lookupAggregateName(const std::string& name, const frontend::Span span,
                                           std::uint32_t& out_id) {
        const auto found = aggregate_index_.find(name);
        if (found != aggregate_index_.end()) {
            out_id = found->second;
            return true;
        }
        const auto foreign = foreign_aggregates_.find(name);
        if (foreign != foreign_aggregates_.end()) {
            add("E0701", span,
                "`" + name + "` is declared in module `" + foreign->second +
                    "`; cross-module aggregates are unsupported in this milestone");
        } else {
            add("E0201", span, "unknown type `" + name + "`");
        }
        return false;
    }

    // Aggregates are built in a temporary binding first so that every initializer is evaluated
    // before the first target leaf is written (spec 01_LANGUAGE_SPEC.md:380-383).
    [[nodiscard]] Local stagingOf(const Local& shape) {
        Local staging;
        staging.name = shape.name;
        staging.type = TypeKind::Unit;
        staging.aggregate = shape.aggregate;
        staging.used = true;
        staging.leaves = shape.leaves;
        for (Leaf& leaf : staging.leaves) {
            leaf.local = local_count_++;
        }
        return staging;
    }

    void commitStaging(const Local& staging, const Local& target, const bool declare, HirBlock& out,
                       const frontend::Span span) {
        for (const Leaf& leaf : target.leaves) {
            const Leaf* from = findLeaf(staging, leaf.path);
            if (from == nullptr) {
                add("E0701", span, "unsupported aggregate initialization");
                continue;
            }
            auto expr = makeExpr(HirExpr::Kind::Local, leaf.type, span);
            expr->local = from->local;
            emitLeafWrite(out, leaf, declare, target.mutable_binding, std::move(expr), span);
        }
    }

    void emitZeroLeaf(HirBlock& out, const Leaf& leaf, const TypeKind type,
                      const frontend::Span span) {
        std::unique_ptr<HirExpr> zero;
        if (type == TypeKind::F32 || type == TypeKind::F64) {
            zero = makeExpr(HirExpr::Kind::Float, type, span);
            zero->floating = 0.0;
        } else if (type == TypeKind::Bool) {
            zero = makeExpr(HirExpr::Kind::Bool, type, span);
        } else {
            zero = makeExpr(HirExpr::Kind::Integer, type, span);
            zero->integer = 0;
        }
        emitLeafWrite(out, leaf, true, false, std::move(zero), span);
    }

    bool emitVariantValue(const std::string& path, const frontend::Expr* payload,
                          const frontend::Expr& value, const Local& target, HirBlock& out) {
        const std::size_t separator = path.find("::");
        if (separator == std::string::npos) {
            return false;
        }
        const std::string enum_name = path.substr(0, separator);
        const std::string variant_name = path.substr(separator + 2);
        std::uint32_t enum_id = kNoTypeId;
        if (!lookupAggregateName(enum_name, value.span, enum_id)) {
            return false;
        }
        const AggregateInfo& info = aggregates_[enum_id];
        if (!info.is_enum) {
            add("E0301", value.span, "`" + enum_name + "` is not an enum");
            return false;
        }
        if (enum_id != target.aggregate) {
            add("E0301", value.span,
                "type mismatch: expected `" + aggregates_[target.aggregate].name + "`, found `" +
                    enum_name + "`");
            return false;
        }
        const AggregateFieldInfo* variant = findField(info, variant_name);
        if (variant == nullptr) {
            add("E0201", value.span,
                "unknown variant `" + variant_name + "` on `" + enum_name + "`");
            return false;
        }
        const std::size_t index = static_cast<std::size_t>(variant - info.fields.data());
        const Leaf* tag = findLeaf(target, "__tag");
        if (tag == nullptr) {
            return false;
        }
        bool ok = true;
        auto tag_expr = makeExpr(HirExpr::Kind::Integer, TypeKind::U32, value.span);
        tag_expr->integer = static_cast<std::int64_t>(index);
        emitLeafWrite(out, *tag, true, false, std::move(tag_expr), value.span);
        if (!variant->has_payload && payload != nullptr) {
            add("E0201", value.span, "variant `" + variant_name + "` takes no payload");
            ok = false;
        }
        if (variant->has_payload) {
            if (payload == nullptr) {
                add("E0201", value.span, "variant `" + variant_name + "` requires a payload");
                return false;
            }
            const Leaf* slot = findLeaf(target, "__payload." + variant_name);
            if (slot == nullptr) {
                add("E0701", value.span, "unsupported enum payload");
                return false;
            }
            std::unique_ptr<HirExpr> payload_expr;
            const TypeKind payload_type = analyzeExpr(*payload, payload_expr);
            checkAssignable(payload_type, variant->type, value.span, "enum payload");
            emitLeafWrite(out, *slot, true, false, std::move(payload_expr), value.span);
            if (isError(payload_type)) {
                ok = false;
            }
        }
        // Every payload slot is initialized so an arm reached only through another variant cannot
        // read an uninitialized slot; the tag makes those values unobservable.
        for (const AggregateFieldInfo& field : info.fields) {
            if (!field.has_payload || field.name == variant_name) {
                continue;
            }
            const Leaf* other = findLeaf(target, "__payload." + field.name);
            if (other == nullptr) {
                continue;
            }
            emitZeroLeaf(out, *other, field.type, value.span);
        }
        return ok;
    }

    bool emitAggregateInto(const frontend::Expr& value, const Local& target, HirBlock& out) {
        const AggregateInfo& info = aggregates_[target.aggregate];
        switch (value.kind) {
        case frontend::Expr::Kind::StructLiteral: {
            if (info.is_enum) {
                add("E0301", value.span,
                    "type mismatch: expected `" + info.name + "`, found a struct literal");
                return false;
            }
            std::uint32_t literal_id = kNoTypeId;
            if (!lookupAggregateName(value.aggregate_name, value.span, literal_id)) {
                return false;
            }
            if (literal_id != target.aggregate) {
                add("E0301", value.span,
                    "type mismatch: expected `" + info.name + "`, found `" +
                        aggregates_[literal_id].name + "`");
                return false;
            }
            bool ok = true;
            for (const frontend::FieldInit& init : value.field_inits) {
                if (findField(info, init.name) == nullptr) {
                    add("E0201", value.span,
                        "unknown field `" + init.name + "` on `" + info.name + "`");
                    ok = false;
                }
            }
            for (const AggregateFieldInfo& field : info.fields) {
                const frontend::FieldInit* init = nullptr;
                for (const frontend::FieldInit& candidate : value.field_inits) {
                    if (candidate.name == field.name) {
                        if (init != nullptr) {
                            add("E0202", candidate.span,
                                "duplicate field `" + field.name + "` in `" + info.name +
                                    "` initializer");
                            ok = false;
                            continue;
                        }
                        init = &candidate;
                    }
                }
                if (init == nullptr || init->value == nullptr) {
                    add("E0201", value.span,
                        "missing field `" + field.name + "` in `" + info.name + "`");
                    ok = false;
                    continue;
                }
                if (field.aggregate != kNoTypeId) {
                    const Local nested = viewOf(target, field.name, field.aggregate);
                    if (!emitAggregateInto(*init->value, nested, out)) {
                        ok = false;
                    }
                    continue;
                }
                const Leaf* leaf = findLeaf(target, field.name);
                if (leaf == nullptr) {
                    add("E0701", init->span, "unsupported field");
                    ok = false;
                    continue;
                }
                std::unique_ptr<HirExpr> expr;
                const TypeKind type = analyzeExpr(*init->value, expr);
                checkAssignable(type, leaf->type, init->span, "field initializer");
                if (isError(type)) {
                    ok = false;
                }
                emitLeafWrite(out, *leaf, true, false, std::move(expr), init->span);
            }
            return ok;
        }
        case frontend::Expr::Kind::Name:
            if (value.text.find("::") != std::string::npos) {
                return emitVariantValue(value.text, nullptr, value, target, out);
            }
            return emitAggregateCopy(resolvePlace(value), target, true, out, value.span);
        case frontend::Expr::Kind::Call:
            if (value.callee.find("::") != std::string::npos) {
                if (value.arguments.size() != 1) {
                    add("E0201", value.span, "variant constructor expects one payload");
                    return false;
                }
                return emitVariantValue(value.callee, value.arguments.front().get(), value, target,
                                        out);
            }
            add("E0701", value.span,
                "function results of aggregate type are unsupported in this milestone");
            return false;
        default:
            add("E0701", value.span, "unsupported aggregate initializer");
            return false;
        }
    }

    bool emitAggregateValue(const frontend::Expr& value, const Local& target, const bool declare,
                            HirBlock& out) {
        bool staged = value.kind == frontend::Expr::Kind::StructLiteral;
        if (value.kind == frontend::Expr::Kind::Name) {
            staged = value.text.find("::") != std::string::npos;
        } else if (value.kind == frontend::Expr::Kind::Call) {
            staged = value.callee.find("::") != std::string::npos;
        }
        if (!staged) {
            if (value.kind == frontend::Expr::Kind::Name ||
                value.kind == frontend::Expr::Kind::Field) {
                return emitAggregateCopy(resolvePlace(value), target, declare, out, value.span);
            }
            add("E0701", value.span, "unsupported aggregate initializer");
            return false;
        }
        const Local staging = stagingOf(target);
        if (!emitAggregateInto(value, staging, out)) {
            return false;
        }
        commitStaging(staging, target, declare, out, value.span);
        return true;
    }

    // ---- Fixed arrays (M19): flattened to one scalar local per element, in index order. ----

    struct ArrayShape {
        TypeKind elem = TypeKind::Error;
        std::size_t len = 0;
    };

    [[nodiscard]] bool resolveArrayType(const frontend::Type& type, ArrayShape& out) {
        if (type.element == nullptr) {
            add("E0701", type.span, "array element type is missing");
            return false;
        }
        const frontend::Type& element = *type.element;
        if (element.kind == frontend::Type::Kind::Array) {
            add("E0701", type.span, "nested arrays are unsupported in this milestone");
            return false;
        }
        if (element.kind == frontend::Type::Kind::Named) {
            TypeKind resolved = TypeKind::Error;
            std::uint32_t aggregate_id = kNoTypeId;
            resolveType(element, resolved, aggregate_id);
            if (aggregate_id != kNoTypeId) {
                add("E0701", type.span, "arrays of aggregates are unsupported in this milestone");
                return false;
            }
            out.elem = resolved;
        } else {
            out.elem = convertType(element);
        }
        if (out.elem == TypeKind::Unit) {
            add("E0701", type.span, "array element type must not be `unit` (a size-zero type)");
            return false;
        }
        if (isError(out.elem)) {
            return false;
        }
        if (type.array_length > 65536) {
            add("E0701", type.span, "array length exceeds the flattened-array limit of 65536");
            return false;
        }
        out.len = static_cast<std::size_t>(type.array_length);
        return true;
    }

    void allocArrayLeaves(Local& binding, const TypeKind elem, const std::size_t len) {
        binding.array_elem = elem;
        for (std::size_t i = 0; i < len; ++i) {
            binding.leaves.push_back(Leaf{std::to_string(i), local_count_++, elem});
        }
    }

    bool emitArrayLiteral(const frontend::Expr& value, Local& target, const bool declare,
                          HirBlock& out) {
        // `infer` is the unannotated-`let` form: element type and length come from the literal.
        const bool infer = declare && target.array_elem == TypeKind::Error;
        if (value.is_repeat) {
            if (value.repeat_count > 65536) {
                add("E0701", value.span, "array length exceeds the flattened-array limit of 65536");
                return false;
            }
            std::unique_ptr<HirExpr> expr;
            const TypeKind type = analyzeExpr(*value.repeat_value, expr);
            if (infer) {
                if (isError(type) || type == TypeKind::Unit || type == TypeKind::Never) {
                    add("E0701", value.repeat_value->span,
                        "cannot infer an array element type from this expression");
                    return false;
                }
                allocArrayLeaves(target, type, static_cast<std::size_t>(value.repeat_count));
            } else {
                checkAssignable(type, target.array_elem, value.repeat_value->span,
                                "array repeat element");
                if (value.repeat_count != target.leaves.size()) {
                    add("E0301", value.span,
                        "array length mismatch: expected " + std::to_string(target.leaves.size()) +
                            ", found " + std::to_string(value.repeat_count));
                    return false;
                }
            }
            // The repeated expression is evaluated exactly once, before any element write.
            const std::size_t temp = local_count_++;
            HirStmt statement;
            statement.kind = HirStmt::Kind::Let;
            statement.span = value.repeat_value->span;
            statement.local = temp;
            statement.type = target.array_elem;
            statement.expr = std::move(expr);
            out.statements.push_back(std::move(statement));
            for (const Leaf& leaf : target.leaves) {
                auto copy = makeExpr(HirExpr::Kind::Local, leaf.type, value.span);
                copy->local = temp;
                emitLeafWrite(out, leaf, declare, target.mutable_binding, std::move(copy),
                              value.span);
            }
            return true;
        }
        if (value.elements.empty()) {
            if (infer) {
                add("E0701", value.span,
                    "an empty array literal requires an array type annotation");
                return false;
            }
            if (!target.leaves.empty()) {
                add("E0301", value.span,
                    "array length mismatch: expected " + std::to_string(target.leaves.size()) +
                        ", found 0");
                return false;
            }
            return true;
        }
        std::vector<std::unique_ptr<HirExpr>> exprs;
        std::vector<TypeKind> types;
        for (const auto& element : value.elements) {
            std::unique_ptr<HirExpr> expr;
            types.push_back(analyzeExpr(*element, expr));
            exprs.push_back(std::move(expr));
        }
        TypeKind elem = target.array_elem;
        if (infer) {
            elem = types.front();
            if (isError(elem) || elem == TypeKind::Unit || elem == TypeKind::Never) {
                add("E0701", value.elements.front()->span,
                    "cannot infer an array element type from this expression");
                return false;
            }
            if (value.elements.size() > 65536) {
                add("E0701", value.span, "array length exceeds the flattened-array limit of 65536");
                return false;
            }
            allocArrayLeaves(target, elem, value.elements.size());
        } else {
            if (value.elements.size() != target.leaves.size()) {
                add("E0301", value.span,
                    "array length mismatch: expected " + std::to_string(target.leaves.size()) +
                        ", found " + std::to_string(value.elements.size()));
                return false;
            }
            for (std::size_t i = 0; i < types.size(); ++i) {
                checkAssignable(types[i], elem, value.elements[i]->span, "array element");
            }
        }
        if (declare) {
            for (std::size_t i = 0; i < exprs.size(); ++i) {
                emitLeafWrite(out, target.leaves[i], true, target.mutable_binding,
                              std::move(exprs[i]), value.elements[i]->span);
            }
        } else {
            // Assignments stage every element first so RHS reads see pre-assignment values.
            const Local staging = stagingOf(target);
            for (std::size_t i = 0; i < exprs.size(); ++i) {
                emitLeafWrite(out, staging.leaves[i], true, false, std::move(exprs[i]),
                              value.elements[i]->span);
            }
            commitStaging(staging, target, false, out, value.span);
        }
        return true;
    }

    bool emitArrayValue(const frontend::Expr& value, Local& target, const bool declare,
                        HirBlock& out) {
        if (value.kind == frontend::Expr::Kind::ArrayLiteral) {
            return emitArrayLiteral(value, target, declare, out);
        }
        if (value.kind == frontend::Expr::Kind::Name) {
            Local* source = lookup(value.text);
            if (source == nullptr) {
                add("E0201", value.span, "unknown variable `" + value.text + "`");
                return false;
            }
            if (!source->is_array) {
                add("E0301", value.span,
                    "type mismatch: expected an array of `" +
                        std::string(typeName(target.array_elem)) + "`, found a non-array value");
                return false;
            }
            if (declare && target.array_elem == TypeKind::Error) {
                // Unannotated copy-`let`: the shape comes from the source binding.
                allocArrayLeaves(target, source->array_elem, source->leaves.size());
            }
            if (source->array_elem != target.array_elem ||
                source->leaves.size() != target.leaves.size()) {
                add("E0301", value.span,
                    "type mismatch: expected an array of `" +
                        std::string(typeName(target.array_elem)) + "` with length " +
                        std::to_string(target.leaves.size()) + ", found an array of `" +
                        std::string(typeName(source->array_elem)) + "` with length " +
                        std::to_string(source->leaves.size()));
                return false;
            }
            source->used = true;
            for (std::size_t i = 0; i < target.leaves.size(); ++i) {
                auto copy = makeExpr(HirExpr::Kind::Local, source->leaves[i].type, value.span);
                copy->local = source->leaves[i].local;
                emitLeafWrite(out, target.leaves[i], declare, target.mutable_binding,
                              std::move(copy), value.span);
            }
            return true;
        }
        add("E0301", value.span,
            "type mismatch: expected an array of `" + std::string(typeName(target.array_elem)) +
                "`, found a non-array value");
        return false;
    }

    void lowerArrayLet(const frontend::Stmt& statement, const ArrayShape& shape, const bool infer,
                       HirBlock& hir) {
        Local binding;
        binding.name = statement.name;
        binding.span = statement.span;
        binding.mutable_binding = statement.mutable_binding;
        binding.is_array = true;
        binding.type = TypeKind::Unit;
        if (!infer) {
            allocArrayLeaves(binding, shape.elem, shape.len);
        }
        if (statement.expr) {
            emitArrayValue(*statement.expr, binding, true, hir);
        } else {
            add("E0101", statement.span, "array binding requires an initializer");
        }
        if (scopes_.back().contains(statement.name)) {
            add("E0202", statement.span, "duplicate local binding `" + statement.name + "`");
            return;
        }
        scopes_.back().emplace(statement.name, std::move(binding));
    }

    [[nodiscard]] Local* resolveArrayBase(const frontend::Expr& expression) {
        if (!expression.base || expression.base->kind != frontend::Expr::Kind::Name) {
            add("E0701", expression.span, "indexing requires a fixed-array place");
            return nullptr;
        }
        Local* local = lookup(expression.base->text);
        if (local == nullptr) {
            add("E0201", expression.base->span, "unknown variable `" + expression.base->text + "`");
            return nullptr;
        }
        if (!local->is_array) {
            if (local->aggregate != kNoTypeId) {
                add("E0701", expression.span,
                    "aggregates cannot be indexed; arrays are indexed, structs are not");
            } else {
                add("E0301", expression.span,
                    "indexing requires an array, found `" + std::string(typeName(local->type)) +
                        "`");
            }
            return nullptr;
        }
        local->used = true;
        return local;
    }

    // Evaluates the index exactly once into a fresh temp in the index's own type (spec
    // evaluation order: place, index, then the read/RHS). The index must be `usize`; an
    // unsuffixed literal may infer it. Comparisons stay in that type: no cast is emitted.
    bool emitIndexTemp(const frontend::Expr& index_expression, HirBlock& out, std::size_t& temp,
                       TypeKind& index_type) {
        std::unique_ptr<HirExpr> expr;
        const TypeKind type = analyzeExpr(index_expression, expr);
        if (isError(type)) {
            return false;
        }
        bool unsuffixed_literal = false;
        if (index_expression.kind == frontend::Expr::Kind::Integer) {
            Literal literal;
            unsuffixed_literal =
                parseLiteral(index_expression.text, literal) && literal.suffix.empty();
        }
        if (!isInteger(type) || (!unsuffixed_literal && type != TypeKind::Usize)) {
            add("E0301", index_expression.span,
                "array index must have type `usize`, found `" + std::string(typeName(type)) + "`");
            return false;
        }
        index_type = type;
        temp = local_count_++;
        HirStmt statement;
        statement.kind = HirStmt::Kind::Let;
        statement.span = index_expression.span;
        statement.local = temp;
        statement.type = type;
        statement.expr = std::move(expr);
        out.statements.push_back(std::move(statement));
        return true;
    }

    [[nodiscard]] std::unique_ptr<HirExpr> indexEquals(const std::size_t temp,
                                                       const TypeKind index_type,
                                                       const std::size_t i,
                                                       const frontend::Span span) {
        auto equal = makeExpr(HirExpr::Kind::Binary, TypeKind::Bool, span);
        equal->binary_op = HirExpr::BinaryOp::Equal;
        equal->lhs = makeExpr(HirExpr::Kind::Local, index_type, span);
        equal->lhs->local = temp;
        equal->rhs = makeExpr(HirExpr::Kind::Integer, index_type, span);
        equal->rhs->integer = static_cast<std::int64_t>(i);
        return equal;
    }

    [[nodiscard]] std::unique_ptr<HirExpr> makeTrap(const frontend::Span span) {
        return makeExpr(HirExpr::Kind::Trap, TypeKind::Never, span);
    }

    // Equality select chain for a read; the final else traps, which is the bounds check.
    [[nodiscard]] std::unique_ptr<HirExpr> arraySelect(const Local& array, const std::size_t temp,
                                                       const TypeKind index_type,
                                                       const std::size_t i,
                                                       const frontend::Span span) {
        auto branch = makeExpr(HirExpr::Kind::If, array.array_elem, span);
        branch->condition = indexEquals(temp, index_type, i, span);
        branch->then_block = std::make_unique<HirBlock>();
        branch->then_block->span = span;
        branch->then_block->type = array.array_elem;
        branch->then_block->tail = makeExpr(HirExpr::Kind::Local, array.leaves[i].type, span);
        branch->then_block->tail->local = array.leaves[i].local;
        branch->else_block = std::make_unique<HirBlock>();
        branch->else_block->span = span;
        if (i + 1 < array.leaves.size()) {
            branch->else_block->type = array.array_elem;
            branch->else_block->tail = arraySelect(array, temp, index_type, i + 1, span);
        } else {
            branch->else_block->type = TypeKind::Never;
            branch->else_block->tail = makeTrap(span);
        }
        return branch;
    }

    [[nodiscard]] std::unique_ptr<HirExpr>
    arrayAssignChain(const Local& array, const std::size_t index_temp, const TypeKind index_type,
                     const std::size_t value_temp, const std::size_t i, const frontend::Span span) {
        auto branch = makeExpr(HirExpr::Kind::If, TypeKind::Unit, span);
        branch->condition = indexEquals(index_temp, index_type, i, span);
        branch->then_block = std::make_unique<HirBlock>();
        branch->then_block->span = span;
        branch->then_block->type = TypeKind::Unit;
        HirStmt assign;
        assign.kind = HirStmt::Kind::Assign;
        assign.span = span;
        assign.local = array.leaves[i].local;
        assign.type = array.array_elem;
        assign.expr = makeExpr(HirExpr::Kind::Local, array.array_elem, span);
        assign.expr->local = value_temp;
        branch->then_block->statements.push_back(std::move(assign));
        branch->else_block = std::make_unique<HirBlock>();
        branch->else_block->span = span;
        if (i + 1 < array.leaves.size()) {
            branch->else_block->type = TypeKind::Unit;
            branch->else_block->tail =
                arrayAssignChain(array, index_temp, index_type, value_temp, i + 1, span);
        } else {
            branch->else_block->type = TypeKind::Never;
            branch->else_block->tail = makeTrap(span);
        }
        return branch;
    }

    [[nodiscard]] TypeKind analyzeIndex(const frontend::Expr& expression,
                                        std::unique_ptr<HirExpr>& out) {
        Local* array = resolveArrayBase(expression);
        if (array == nullptr) {
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        const TypeKind elem = array->array_elem;
        out = makeExpr(HirExpr::Kind::Block, elem, expression.span);
        out->block = std::make_unique<HirBlock>();
        out->block->span = expression.span;
        out->block->type = elem;
        std::size_t temp = 0;
        TypeKind index_type = TypeKind::Usize;
        if (!emitIndexTemp(*expression.index, *out->block, temp, index_type)) {
            out->type = TypeKind::Error;
            out->block->type = TypeKind::Error;
            return TypeKind::Error;
        }
        out->block->tail = array->leaves.empty()
                               ? makeTrap(expression.span)
                               : arraySelect(*array, temp, index_type, 0, expression.span);
        return elem;
    }

    void analyzeIndexAssign(const frontend::Stmt& statement, HirBlock& hir) {
        const frontend::Expr& place = *statement.place;
        Local* found = resolveArrayBase(place);
        auto fail = [&hir, &statement]() {
            HirStmt failed;
            failed.kind = HirStmt::Kind::Assign;
            failed.span = statement.span;
            failed.type = TypeKind::Error;
            hir.statements.push_back(std::move(failed));
        };
        if (found == nullptr) {
            fail();
            return;
        }
        if (!found->mutable_binding) {
            add("E0409", statement.span,
                "cannot assign to immutable binding `" + place.base->text + "`");
            fail();
            return;
        }
        const Local array = *found;
        std::size_t index_temp = 0;
        TypeKind index_type = TypeKind::Usize;
        if (!emitIndexTemp(*place.index, hir, index_temp, index_type)) {
            fail();
            return;
        }
        std::unique_ptr<HirExpr> value;
        const TypeKind type =
            statement.expr ? analyzeExpr(*statement.expr, value) : TypeKind::Error;
        checkAssignable(type, array.array_elem, statement.span, "array element assignment");
        if (isError(type)) {
            fail();
            return;
        }
        const std::size_t value_temp = local_count_++;
        HirStmt capture;
        capture.kind = HirStmt::Kind::Let;
        capture.span = statement.span;
        capture.local = value_temp;
        capture.type = array.array_elem;
        capture.expr = std::move(value);
        hir.statements.push_back(std::move(capture));
        HirStmt out;
        out.kind = HirStmt::Kind::ExprStmt;
        out.span = statement.span;
        out.type = TypeKind::Unit;
        out.expr = array.leaves.empty() ? makeTrap(statement.span)
                                        : arrayAssignChain(array, index_temp, index_type,
                                                           value_temp, 0, statement.span);
        hir.statements.push_back(std::move(out));
    }

    [[nodiscard]] Place resolvePlace(const frontend::Expr& expression) {
        Place place;
        if (expression.kind == frontend::Expr::Kind::Name) {
            Local* local = lookup(expression.text);
            if (local == nullptr) {
                add("E0201", expression.span, "unknown variable `" + expression.text + "`");
                return place;
            }
            local->used = true;
            place.ok = true;
            place.name = expression.text;
            place.mutable_binding = local->mutable_binding;
            place.binding = local;
            place.aggregate = local->aggregate != kNoTypeId;
            place.aggregate_id = local->aggregate;
            place.local = local->id;
            place.type = local->type;
            return place;
        }
        if (expression.kind == frontend::Expr::Kind::Field) {
            if (expression.base == nullptr) {
                return place;
            }
            const Place base = resolvePlace(*expression.base);
            if (!base.ok) {
                return place;
            }
            if (!base.aggregate) {
                add("E0301", expression.span, "field access on a non-aggregate value");
                return place;
            }
            const AggregateInfo& info = aggregates_[base.aggregate_id];
            if (info.is_enum) {
                add("E0701", expression.span,
                    "enum fields are not accessible; match the variant instead");
                return place;
            }
            const AggregateFieldInfo* field = findField(info, expression.field_name);
            if (field == nullptr) {
                add("E0201", expression.span,
                    "unknown field `" + expression.field_name + "` on `" + info.name + "`");
                return place;
            }
            const std::string path =
                base.path.empty() ? field->name : base.path + "." + field->name;
            place.ok = true;
            place.name = base.name;
            place.mutable_binding = base.mutable_binding;
            place.binding = base.binding;
            place.path = path;
            if (field->aggregate != kNoTypeId) {
                place.aggregate = true;
                place.aggregate_id = field->aggregate;
                return place;
            }
            const Leaf* leaf = findLeaf(*base.binding, path);
            if (leaf == nullptr) {
                add("E0701", expression.span, "unsupported field access");
                place.ok = false;
                return place;
            }
            place.local = leaf->local;
            place.type = leaf->type;
            return place;
        }
        add("E0701", expression.span, "unsupported assignment target");
        return place;
    }

    [[nodiscard]] bool inferAggregate(const frontend::Expr& expression, std::uint32_t& out) {
        if (expression.kind == frontend::Expr::Kind::StructLiteral) {
            const auto found = aggregate_index_.find(expression.aggregate_name);
            if (found == aggregate_index_.end()) {
                add("E0201", expression.span, "unknown struct `" + expression.aggregate_name + "`");
                return false;
            }
            out = found->second;
            return true;
        }
        if (expression.kind == frontend::Expr::Kind::Name &&
            expression.text.find("::") != std::string::npos) {
            const auto found =
                aggregate_index_.find(expression.text.substr(0, expression.text.find("::")));
            if (found == aggregate_index_.end()) {
                return false;
            }
            out = found->second;
            return true;
        }
        if (expression.kind == frontend::Expr::Kind::Call &&
            expression.callee.find("::") != std::string::npos) {
            const auto found =
                aggregate_index_.find(expression.callee.substr(0, expression.callee.find("::")));
            if (found == aggregate_index_.end()) {
                return false;
            }
            out = found->second;
            return true;
        }
        if (expression.kind == frontend::Expr::Kind::Name ||
            expression.kind == frontend::Expr::Kind::Field) {
            const Place place = resolvePlace(expression);
            if (place.ok && place.aggregate) {
                out = place.aggregate_id;
                return true;
            }
        }
        return false;
    }

    void lowerAggregateLet(const frontend::Stmt& statement, const std::uint32_t id, HirBlock& hir) {
        Local binding;
        binding.name = statement.name;
        binding.span = statement.span;
        binding.mutable_binding = statement.mutable_binding;
        binding.aggregate = id;
        binding.type = TypeKind::Unit;
        std::vector<std::pair<std::string, TypeKind>> leaves;
        flattenAggregate(id, "", 0, leaves);
        for (const auto& [path, type] : leaves) {
            binding.leaves.push_back(Leaf{path, local_count_++, type});
        }
        if (statement.expr) {
            emitAggregateValue(*statement.expr, binding, true, hir);
        } else {
            add("E0101", statement.span, "aggregate binding requires an initializer");
        }
        if (scopes_.back().contains(statement.name)) {
            add("E0202", statement.span, "duplicate local binding `" + statement.name + "`");
            return;
        }
        scopes_.back().emplace(statement.name, std::move(binding));
    }

    void analyzeLet(const frontend::Stmt& statement, HirBlock& hir) {
        if (statement.has_type && statement.type.kind == frontend::Type::Kind::Array) {
            if (statement.type.is_slice) {
                add("E0701", statement.type.span, "slice types are unsupported in this milestone");
                return;
            }
            ArrayShape shape;
            if (resolveArrayType(statement.type, shape)) {
                lowerArrayLet(statement, shape, false, hir);
            }
            return;
        }
        if (!statement.has_type && statement.expr) {
            if (statement.expr->kind == frontend::Expr::Kind::ArrayLiteral) {
                lowerArrayLet(statement, ArrayShape{}, true, hir);
                return;
            }
            if (statement.expr->kind == frontend::Expr::Kind::Name) {
                const Local* source = lookup(statement.expr->text);
                if (source != nullptr && source->is_array) {
                    lowerArrayLet(statement, ArrayShape{}, true, hir);
                    return;
                }
            }
        }
        if (statement.has_type) {
            TypeKind declared = TypeKind::Error;
            std::uint32_t declared_id = kNoTypeId;
            resolveType(statement.type, declared, declared_id);
            if (declared_id != kNoTypeId) {
                lowerAggregateLet(statement, declared_id, hir);
                return;
            }
        }
        if (!statement.has_type && statement.expr) {
            std::uint32_t inferred = kNoTypeId;
            if (inferAggregate(*statement.expr, inferred)) {
                lowerAggregateLet(statement, inferred, hir);
                return;
            }
        }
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
        if (type != TypeKind::I32 && type != TypeKind::Bool && !isInteger(type) && !isFloat(type) &&
            type != TypeKind::Error) {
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
            scopes_.back().emplace(statement.name, Local{out.local,
                                                         type,
                                                         statement.name,
                                                         statement.span,
                                                         false,
                                                         statement.mutable_binding,
                                                         kNoTypeId,
                                                         {}});
        }
        hir.statements.push_back(std::move(out));
    }

    void analyzeAssign(const frontend::Stmt& statement, HirBlock& hir) {
        if (statement.place && statement.place->kind == frontend::Expr::Kind::Index) {
            analyzeIndexAssign(statement, hir);
            return;
        }
        if (statement.place) {
            const Place place = resolvePlace(*statement.place);
            if (!place.ok) {
                HirStmt failed;
                failed.kind = HirStmt::Kind::Assign;
                failed.span = statement.span;
                failed.type = TypeKind::Error;
                hir.statements.push_back(std::move(failed));
                return;
            }
            if (!place.mutable_binding) {
                add("E0409", statement.span,
                    "cannot assign to immutable binding `" + place.name + "`");
                HirStmt failed;
                failed.kind = HirStmt::Kind::Assign;
                failed.span = statement.span;
                failed.type = TypeKind::Error;
                hir.statements.push_back(std::move(failed));
                return;
            }
            if (place.aggregate) {
                const Local target = viewOf(*place.binding, place.path, place.aggregate_id);
                if (statement.expr) {
                    emitAggregateValue(*statement.expr, target, false, hir);
                }
                return;
            }
            if (place.path.empty() && place.binding != nullptr && place.binding->is_array) {
                Local target = *place.binding;
                if (statement.expr) {
                    emitArrayValue(*statement.expr, target, false, hir);
                }
                return;
            }
            HirStmt out;
            out.kind = HirStmt::Kind::Assign;
            out.span = statement.span;
            out.local = place.local;
            out.type = analyzeExpr(*statement.expr, out.expr);
            if (!isError(out.type) && out.type != place.type) {
                add("E0301", statement.span,
                    "assignment type mismatch: expected `" + std::string(typeName(place.type)) +
                        "`, found `" + std::string(typeName(out.type)) + "`");
                out.type = TypeKind::Error;
            }
            hir.statements.push_back(std::move(out));
            return;
        }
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
            add("E0409", statement.span,
                "cannot assign to immutable binding `" + statement.name + "`");
            HirStmt out;
            out.kind = HirStmt::Kind::Assign;
            out.span = statement.span;
            out.type = TypeKind::Error;
            hir.statements.push_back(std::move(out));
            return;
        }
        if (local->aggregate != kNoTypeId) {
            const Local target = viewOf(*local, "", local->aggregate);
            if (statement.expr != nullptr) {
                emitAggregateValue(*statement.expr, target, false, hir);
            }
            return;
        }
        if (local->is_array) {
            Local target = *local;
            if (statement.expr != nullptr) {
                emitArrayValue(*statement.expr, target, false, hir);
            }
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
            (out.expr->kind == HirExpr::Kind::Call || out.expr->kind == HirExpr::Kind::While ||
             out.expr->kind == HirExpr::Kind::For || out.expr->kind == HirExpr::Kind::If ||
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
                "for condition must be `bool`, found `" + std::string(typeName(condition_type)) +
                    "`");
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

    [[nodiscard]] TypeKind analyzeField(const frontend::Expr& expression,
                                        std::unique_ptr<HirExpr>& out) {
        const Place place = resolvePlace(expression);
        if (!place.ok) {
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        if (place.aggregate) {
            add("E0701", expression.span,
                "aggregate values are only supported in `let` initializers and assignments");
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        out = makeExpr(HirExpr::Kind::Local, place.type, expression.span);
        out->local = place.local;
        return place.type;
    }

    [[nodiscard]] std::unique_ptr<HirBlock> armBody(const frontend::MatchArm& arm,
                                                    const Place& subject,
                                                    const AggregateFieldInfo* variant) {
        auto block = std::make_unique<HirBlock>();
        block->span = arm.span;
        block->type = TypeKind::Unit;
        scopes_.emplace_back();
        if (arm.pattern.has_binding && variant != nullptr && variant->has_payload) {
            const Local view = viewOf(*subject.binding, subject.path, subject.aggregate_id);
            const Leaf* slot = findLeaf(view, "__payload." + variant->name);
            if (slot != nullptr) {
                Local binding;
                binding.id = slot->local;
                binding.type = slot->type;
                binding.name = arm.pattern.binding;
                binding.span = arm.pattern.span;
                binding.used = true;
                if (scopes_.back().contains(arm.pattern.binding)) {
                    add("E0202", arm.pattern.span,
                        "duplicate local binding `" + arm.pattern.binding + "`");
                } else {
                    scopes_.back().emplace(arm.pattern.binding, std::move(binding));
                }
            }
        }
        if (arm.value != nullptr && arm.value->kind == frontend::Expr::Kind::Block &&
            arm.value->block != nullptr) {
            analyzeBlock(*arm.value->block, *block);
            if (!isError(block->type) && block->type != TypeKind::Unit &&
                block->type != TypeKind::Never) {
                add("E0701", arm.value->span,
                    "match arms must evaluate to `unit` in this milestone");
            }
        } else if (arm.value != nullptr) {
            HirStmt statement;
            statement.kind = HirStmt::Kind::ExprStmt;
            statement.span = arm.value->span;
            statement.type = analyzeExpr(*arm.value, statement.expr);
            if (!isError(statement.type) && statement.type != TypeKind::Unit) {
                add("E0701", arm.value->span,
                    "match arms must evaluate to `unit` in this milestone");
            }
            block->statements.push_back(std::move(statement));
        }
        warnUnusedScope(scopes_.back());
        scopes_.pop_back();
        block->type = TypeKind::Unit;
        return block;
    }

    [[nodiscard]] std::unique_ptr<HirExpr> makeEquality(std::unique_ptr<HirExpr> lhs,
                                                        std::unique_ptr<HirExpr> rhs,
                                                        const TypeKind type,
                                                        const frontend::Span span) {
        auto condition = makeExpr(HirExpr::Kind::Binary, TypeKind::Bool, span);
        condition->binary_op = HirExpr::BinaryOp::Equal;
        condition->lhs = std::move(lhs);
        condition->rhs = std::move(rhs);
        condition->lhs->type = type;
        condition->rhs->type = type;
        return condition;
    }

    [[nodiscard]] TypeKind analyzeMatch(const frontend::Expr& expression,
                                        std::unique_ptr<HirExpr>& out) {
        out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
        if (expression.scrutinee == nullptr || expression.match_arms.empty()) {
            add("E0501", expression.span, "match requires at least one arm");
            return TypeKind::Error;
        }
        const Place subject = resolvePlace(*expression.scrutinee);
        if (!subject.ok) {
            return TypeKind::Error;
        }
        if (subject.aggregate && !aggregates_[subject.aggregate_id].is_enum) {
            add("E0701", expression.span,
                "match on a struct is unsupported; match a scalar or an enum");
            return TypeKind::Error;
        }
        const bool is_enum = subject.aggregate;
        const AggregateInfo* info = is_enum ? &aggregates_[subject.aggregate_id] : nullptr;
        std::vector<bool> covered(is_enum ? info->fields.size() : 0, false);
        std::vector<std::string> seen_integers;
        bool covered_true = false;
        bool covered_false = false;
        bool wildcard = false;

        struct Plan {
            const frontend::MatchArm* arm = nullptr;
            std::unique_ptr<HirBlock> body;
            std::unique_ptr<HirExpr> condition;
            bool unconditional = false;
        };
        std::vector<Plan> plans;
        plans.reserve(expression.match_arms.size());
        for (const frontend::MatchArm& arm : expression.match_arms) {
            if (wildcard) {
                add("E0502", arm.span, "unreachable match arm after `_`");
            }
            Plan plan;
            plan.arm = &arm;
            const AggregateFieldInfo* variant = nullptr;
            switch (arm.pattern.kind) {
            case frontend::Pattern::Kind::Wildcard:
                wildcard = true;
                plan.unconditional = true;
                break;
            case frontend::Pattern::Kind::BoolLiteral: {
                if (subject.type != TypeKind::Bool) {
                    add("E0504", arm.span, "bool pattern requires a `bool` scrutinee");
                    break;
                }
                if (arm.pattern.bool_value ? covered_true : covered_false) {
                    add("E0502", arm.span, "unreachable duplicate pattern");
                }
                if (arm.pattern.bool_value) {
                    covered_true = true;
                } else {
                    covered_false = true;
                }
                auto rhs = makeExpr(HirExpr::Kind::Bool, TypeKind::Bool, arm.span);
                rhs->bool_value = arm.pattern.bool_value;
                auto lhs = makeExpr(HirExpr::Kind::Local, TypeKind::Bool, arm.span);
                lhs->local = subject.local;
                plan.condition =
                    makeEquality(std::move(lhs), std::move(rhs), TypeKind::Bool, arm.span);
                break;
            }
            case frontend::Pattern::Kind::IntegerLiteral: {
                Literal literal;
                if (!parseLiteral(arm.pattern.integer_text, literal)) {
                    add("E0301", arm.span, "invalid integer pattern");
                    break;
                }
                if (!isInteger(subject.type)) {
                    add("E0504", arm.span, "integer pattern requires an integer scrutinee");
                    break;
                }
                if (!literal.suffix.empty() && literalSuffixType(literal.suffix) != subject.type) {
                    add("E0301", arm.span, "integer pattern suffix does not match the scrutinee");
                    break;
                }
                const std::string seen_key =
                    std::to_string(static_cast<std::int64_t>(literal.magnitude));
                for (const std::string& seen : seen_integers) {
                    if (seen == seen_key) {
                        add("E0502", arm.span, "unreachable duplicate pattern");
                    }
                }
                seen_integers.push_back(seen_key);
                auto rhs = makeExpr(HirExpr::Kind::Integer, subject.type, arm.span);
                rhs->integer = static_cast<std::int64_t>(literal.magnitude);
                auto lhs = makeExpr(HirExpr::Kind::Local, subject.type, arm.span);
                lhs->local = subject.local;
                plan.condition =
                    makeEquality(std::move(lhs), std::move(rhs), subject.type, arm.span);
                break;
            }
            case frontend::Pattern::Kind::Variant: {
                if (!is_enum) {
                    add("E0504", arm.span,
                        "variant pattern requires an enum scrutinee, found `" +
                            std::string(typeName(subject.type)) + "`");
                    break;
                }
                std::string variant_name = arm.pattern.variant;
                const std::size_t separator = variant_name.find("::");
                if (separator != std::string::npos) {
                    const std::string enum_name = variant_name.substr(0, separator);
                    if (enum_name != info->name) {
                        add("E0301", arm.span,
                            "expected variant of `" + info->name + "`, found `" + enum_name + "`");
                        break;
                    }
                    variant_name = variant_name.substr(separator + 2);
                }
                variant = findField(*info, variant_name);
                if (variant == nullptr) {
                    add("E0201", arm.span,
                        "unknown variant `" + variant_name + "` on `" + info->name + "`");
                    break;
                }
                const std::size_t index = static_cast<std::size_t>(variant - info->fields.data());
                if (covered[index]) {
                    add("E0502", arm.span, "unreachable duplicate pattern");
                }
                covered[index] = true;
                if (arm.pattern.has_binding && !variant->has_payload) {
                    add("E0201", arm.span, "variant `" + variant->name + "` takes no payload");
                }
                const Local view = viewOf(*subject.binding, subject.path, subject.aggregate_id);
                const Leaf* tag = findLeaf(view, "__tag");
                if (tag == nullptr) {
                    add("E0701", arm.span, "unsupported enum layout");
                    break;
                }
                auto lhs = makeExpr(HirExpr::Kind::Local, TypeKind::U32, arm.span);
                lhs->local = tag->local;
                auto rhs = makeExpr(HirExpr::Kind::Integer, TypeKind::U32, arm.span);
                rhs->integer = static_cast<std::int64_t>(index);
                plan.condition =
                    makeEquality(std::move(lhs), std::move(rhs), TypeKind::U32, arm.span);
                break;
            }
            }
            plan.body = armBody(arm, subject, variant);
            plans.push_back(std::move(plan));
        }

        if (is_enum && !wildcard) {
            for (std::size_t index = 0; index < info->fields.size(); ++index) {
                if (!covered[index]) {
                    add("E0501", expression.span,
                        "match on `" + info->name + "` is not exhaustive: missing `" +
                            info->fields[index].name + "`");
                }
            }
        } else if (!is_enum && !wildcard) {
            if (subject.type == TypeKind::Bool) {
                if (!covered_true || !covered_false) {
                    add("E0501", expression.span, "match on `bool` is not exhaustive without `_`");
                }
            } else if (isInteger(subject.type)) {
                add("E0501", expression.span, "match on an integer requires a `_` arm");
            }
        }

        std::unique_ptr<HirExpr> chain;
        for (std::size_t position = plans.size(); position > 0; --position) {
            Plan& plan = plans[position - 1];
            if (plan.unconditional) {
                auto block = makeExpr(HirExpr::Kind::Block, TypeKind::Unit, plan.arm->span);
                block->block = std::move(plan.body);
                chain = std::move(block);
                continue;
            }
            auto conditional = makeExpr(HirExpr::Kind::If, TypeKind::Unit, plan.arm->span);
            conditional->condition = std::move(plan.condition);
            conditional->then_block = std::move(plan.body);
            conditional->else_block = std::make_unique<HirBlock>();
            conditional->else_block->span = plan.arm->span;
            conditional->else_block->type = TypeKind::Unit;
            if (chain != nullptr) {
                HirStmt nested;
                nested.kind = HirStmt::Kind::ExprStmt;
                nested.span = chain->span;
                nested.type = TypeKind::Unit;
                nested.expr = std::move(chain);
                conditional->else_block->statements.push_back(std::move(nested));
            }
            chain = std::move(conditional);
        }
        if (chain == nullptr) {
            add("E0501", expression.span, "match has no usable arm");
            return TypeKind::Error;
        }
        out = std::move(chain);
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
        case frontend::Expr::Kind::Field:
            return analyzeField(expression, out);
        case frontend::Expr::Kind::Match:
            return analyzeMatch(expression, out);
        case frontend::Expr::Kind::Index:
            return analyzeIndex(expression, out);
        case frontend::Expr::Kind::ArrayLiteral:
            add("E0701", expression.span,
                "array literals are only supported in `let` initializers and assignments");
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        case frontend::Expr::Kind::StructLiteral:
            add("E0701", expression.span,
                "struct literals are only supported in `let` initializers and assignments");
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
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
                    "while condition must be `bool`, found `" +
                        std::string(typeName(condition_type)) + "`");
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
        const TypeKind type =
            literal.suffix.empty() ? TypeKind::I32 : literalSuffixType(literal.suffix);
        if (type == TypeKind::Error || literal.magnitude > (1ULL << 63U)) {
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
        const std::int64_t value =
            type == TypeKind::I32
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
        if (found->aggregate != kNoTypeId) {
            add("E0701", expression.span,
                "aggregate values are only supported in `let` initializers and assignments");
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
        if (found->is_array) {
            add("E0701", expression.span,
                "array values are only supported in `let` initializers and assignments");
            out = makeExpr(HirExpr::Kind::Unit, TypeKind::Error, expression.span);
            return TypeKind::Error;
        }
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
            node->unary_op =
                unary.unary_op == frontend::Expr::UnaryOp::BoolNot  ? HirExpr::UnaryOp::BoolNot
                : unary.unary_op == frontend::Expr::UnaryOp::BitNot ? HirExpr::UnaryOp::BitNot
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
            if (isFloat(lhs) && lhs == rhs && op != frontend::Expr::BinaryOp::Remainder &&
                op != frontend::Expr::BinaryOp::BitAnd && op != frontend::Expr::BinaryOp::BitOr &&
                op != frontend::Expr::BinaryOp::BitXor && op != frontend::Expr::BinaryOp::Shl &&
                op != frontend::Expr::BinaryOp::Shr) {
                return lhs;
            }
            if (!isInteger(lhs) || lhs != rhs) {
                add("E0301", span, "arithmetic operands must have the same integer type");
                return TypeKind::Error;
            }
            if ((op == frontend::Expr::BinaryOp::Divide ||
                 op == frontend::Expr::BinaryOp::Remainder || op == frontend::Expr::BinaryOp::Shl ||
                 op == frontend::Expr::BinaryOp::Shr) &&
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
            target == TypeKind::Isize || target == TypeKind::U8 || target == TypeKind::U16 ||
            target == TypeKind::U32 || target == TypeKind::U64 || target == TypeKind::Usize) {
            add("E0701", expression.span, "unsupported scalar cast");
            out = makeExpr(HirExpr::Kind::Cast, TypeKind::Error, expression.span);
            out->operand = std::move(operand);
            out->cast_target = TypeKind::Error;
            return TypeKind::Error;
        }
        if (!(integer_target &&
              (integer_source || float_source || operand_type == TypeKind::Bool)) &&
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
    std::vector<AggregateInfo> aggregates_;
    std::unordered_map<std::string, std::uint32_t> aggregate_index_;
    std::unordered_map<std::string, std::string> foreign_aggregates_;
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
