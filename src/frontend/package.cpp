#include "langc/frontend/package.h"
#include "langc/frontend/limits.h"

#include "langc/frontend/bundled_modules.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace langc::frontend {
namespace {

bool isBundled(const std::string& name) {
    return name == "core" || name == "alloc" || name == "io" || name == "fmt" || name == "math";
}

std::string join(const std::vector<std::string>& parts, const std::string_view separator) {
    std::string result;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        if (index != 0) {
            result += separator;
        }
        result += parts[index];
    }
    return result;
}

struct Loaded {
    std::string path;
    std::string module_path;
    SourceFile source;
    Program program;
};

struct Loader {
    std::optional<std::string> module_root;
    std::vector<Loaded> modules;
    std::map<std::string, std::size_t> by_module;
    std::unordered_set<std::string> failed_identities_;
    std::map<std::string, std::string> identities;
    std::set<std::string> visiting;
    std::set<std::string> completed;
    bool cycle_reported_ = false;
    DiagnosticSink diagnostics;

    void addError(const std::string& file, const Span span, const std::string_view code,
                  std::string message) {
        Diagnostic diagnostic;
        diagnostic.file = file;
        diagnostic.severity = Severity::error;
        diagnostic.code = std::string(code);
        diagnostic.message = std::move(message);
        diagnostic.primary = span;
        diagnostics.add(std::move(diagnostic));
    }

    bool readFile(const std::string& path, std::vector<char>& bytes) {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            return false;
        }
        bytes.resize(static_cast<std::size_t>(kMaxSourceBytes) + 1U);
        input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        const std::streamsize count = input.gcount();
        if (input.bad() || (input.fail() && !input.eof())) {
            return false;
        }
        bytes.resize(static_cast<std::size_t>(count));
        return true;
    }

    std::size_t load(const std::string& path, const std::vector<std::string>& expected,
                     const bool root) {
        const std::string key = join(expected, "::");
        if (!expected.empty() && isBundled(expected.front())) {
            const std::string source = bundledModuleSource(expected.front());
            if (source.empty()) {
                addError(path, Span{}, "E0204",
                         "bundled module `" + expected.front() + "` is not available in M13");
                return 0;
            }
            if (const auto found = by_module.find(key); found != by_module.end()) {
                return found->second;
            }
            const std::size_t index = modules.size();
            modules.push_back(Loaded{"bundled:" + expected.front(), join(expected, "::"),
                                     SourceFile{"bundled:" + expected.front(),
                                                std::vector<char>(source.begin(), source.end())},
                                     Program{}});
            by_module[key] = index;
            DiagnosticSink local;
            Lexer lexer(modules.back().source, local);
            const LexResult lexed = lexer.run();
            Parser parser(lexed.tokens, modules.back().path, local);
            modules.back().program = parser.parse();
            for (const Diagnostic& diagnostic : local.diagnostics()) {
                diagnostics.add(diagnostic);
            }
            completed.insert(key);
            return index;
        }
        if (identities.contains(key) && identities.at(key) != path) {
            addError(path, Span{}, "E0204", "duplicate module identity `" + key + "`");
            failed_identities_.insert(key);
            return 0;
        }
        identities[key] = path;
        if (visiting.contains(key)) {
            if (!cycle_reported_) {
                addError(path, Span{}, "E0204", "module cycle through `" + key + "`");
                cycle_reported_ = true;
            }
            failed_identities_.insert(key);
            return 0;
        }
        if (completed.contains(key)) {
            return by_module.at(key);
        }
        if (by_module.contains(key) && visiting.contains(key)) {
            if (!cycle_reported_) {
                addError(path, Span{}, "E0204", "module cycle through `" + key + "`");
                cycle_reported_ = true;
            }
            failed_identities_.insert(key);
            return 0;
        }
        visiting.insert(key);
        std::vector<char> bytes;
        if (!readFile(path, bytes)) {
            if (!root) {
                addError(path, Span{}, "E0204", "cannot read module file `" + path + "`");
            }
            visiting.erase(key);
            return 0;
        }
        SourceFile source(path, std::move(bytes));
        const std::size_t index = modules.size();
        if (source.text().size() > kMaxSourceBytes) {
            addError(path, Span{0, 0}, "E0704", "source file exceeds the 16 MiB limit");
            modules.push_back(Loaded{path, join(expected, "::"), std::move(source), Program{}});
            by_module[key] = index;
            by_module[modules[index].module_path] = index;
            visiting.erase(key);
            return index;
        }
        if (const auto utf8 = validateUtf8(source.text())) {
            addError(path, Span{utf8->offset, utf8->offset + utf8->length}, "E0001",
                     "invalid UTF-8 source sequence");
            modules.push_back(Loaded{path, join(expected, "::"), std::move(source), Program{}});
            by_module[key] = index;
            by_module[modules[index].module_path] = index;
            visiting.erase(key);
            return index;
        }
        DiagnosticSink local;
        Lexer lexer(source, local);
        LexResult lexed = lexer.run();
        Parser parser(lexed.tokens, path, local);
        Program program = parser.parse();
        const std::vector<std::string> actual =
            program.module_path.empty() ? std::vector<std::string>{"crate"} : program.module_path;
        const std::string actual_key = join(actual, "::");
        if (identities.contains(actual_key) && identities.at(actual_key) != path) {
            addError(path, Span{}, "E0204", "duplicate module identity `" + actual_key + "`");
            failed_identities_.insert(actual_key);
            visiting.erase(key);
            return 0;
        }
        identities[actual_key] = path;
        if (!root && actual != expected) {
            addError(path, Span{}, "E0204",
                     "module header does not match file path: expected `" + join(expected, "::") +
                         "`");
            failed_identities_.insert(join(expected, "::"));
        }
        for (const Diagnostic& diagnostic : local.diagnostics()) {
            diagnostics.add(diagnostic);
        }
        Loaded loaded{path, join(actual, "::"), std::move(source), std::move(program)};
        modules.push_back(std::move(loaded));
        by_module[key] = index;
        by_module[modules[index].module_path] = index;
        if (actual_key != key) {
            visiting.insert(actual_key);
        }
        std::vector<Use> uses = modules[index].program.uses;
        std::sort(uses.begin(), uses.end(),
                  [](const Use& left, const Use& right) { return left.path < right.path; });
        for (const Use& use : uses) {
            std::vector<std::string> prefix(use.path.begin(), use.path.end() - 1);
            const std::string prefix_key = join(prefix, "::");
            if (!prefix.empty() && isBundled(prefix.front())) {
                const std::string bundled_source = bundledModuleSource(prefix.front());
                if (bundled_source.empty()) {
                    addError(path, use.span, "E0701",
                             "bundled module `" + prefix.front() + "` does not provide `" +
                                 use.path.back() + "`");
                    continue;
                }
                if (!by_module.contains(prefix_key)) {
                    const std::size_t bundled_index = modules.size();
                    modules.push_back(Loaded{
                        "bundled:" + prefix.front(), prefix_key,
                        SourceFile{"bundled:" + prefix.front(),
                                   std::vector<char>(bundled_source.begin(), bundled_source.end())},
                        Program{}});
                    by_module[prefix_key] = bundled_index;
                    DiagnosticSink bundled_diagnostics;
                    Lexer bundled_lexer(modules.back().source, bundled_diagnostics);
                    const LexResult bundled_lexed = bundled_lexer.run();
                    Parser bundled_parser(bundled_lexed.tokens, modules.back().path,
                                          bundled_diagnostics);
                    modules.back().program = bundled_parser.parse();
                    for (const Diagnostic& bundled_diagnostic : bundled_diagnostics.diagnostics()) {
                        diagnostics.add(bundled_diagnostic);
                    }
                    completed.insert(prefix_key);
                }
                continue;
            }
            if (prefix_key == actual_key || (actual_key == key && prefix_key == key)) {
                continue;
            }
            if (completed.contains(prefix_key)) {
                continue;
            }
            if (visiting.contains(prefix_key)) {
                if (!cycle_reported_) {
                    addError(path, use.span, "E0204", "module cycle through `" + prefix_key + "`");
                    cycle_reported_ = true;
                }
                failed_identities_.insert(prefix_key);
                continue;
            }
            if (!module_root.has_value()) {
                addError(path, use.span, "E0204",
                         "`--module-root` is required to load `" + join(prefix, "::") + "`");
                continue;
            }
            std::string relative;
            for (const std::string& segment : prefix) {
                if (!relative.empty()) {
                    relative += '/';
                }
                relative += segment;
            }
            relative += ".lang";
            const std::string child = (std::filesystem::path(*module_root) / relative).string();
            std::error_code error;
            if (!std::filesystem::exists(child, error) || error) {
                addError(path, use.span, "E0204", "unresolved module `" + join(prefix, "::") + "`");
                continue;
            }
            (void)load(child, prefix, false);
            if (failed_identities_.contains(join(prefix, "::"))) {
                continue;
            }
        }
        completed.insert(actual_key);
        completed.insert(key);
        if (actual_key != key) {
            visiting.erase(actual_key);
        }
        visiting.erase(key);
        return index;
    }

    static std::string sanitizeModule(const std::string& module) {
        std::string result;
        std::size_t start = 0;
        while (start <= module.size()) {
            const std::size_t end = module.find("::", start);
            const std::string segment =
                module.substr(start, end == std::string::npos ? std::string::npos : end - start);
            result += std::to_string(segment.size());
            result += '_';
            result += segment;
            if (end == std::string::npos) {
                break;
            }
            start = end + 2;
        }
        return result;
    }

    void mangle(const std::string& module, const std::string& name, std::string& out) const {
        out = sanitizeModule(module) + "__" + name;
    }

    struct LocalBinding {
        std::string name;
        std::size_t scope_start = 0;
        std::size_t scope_end = 0;
        std::size_t declared = 0;
    };

    static void pushExprChildren(const Expr& expression, std::vector<const Expr*>& exprs,
                                 std::vector<const Block*>& blocks) {
        switch (expression.kind) {
        case Expr::Kind::Unary:
        case Expr::Kind::Cast:
            if (expression.operand)
                exprs.push_back(expression.operand.get());
            break;
        case Expr::Kind::Binary:
            if (expression.lhs)
                exprs.push_back(expression.lhs.get());
            if (expression.rhs)
                exprs.push_back(expression.rhs.get());
            break;
        case Expr::Kind::Call:
            for (const auto& argument : expression.arguments) {
                if (argument)
                    exprs.push_back(argument.get());
            }
            break;
        case Expr::Kind::If:
            if (expression.condition)
                exprs.push_back(expression.condition.get());
            if (expression.then_block)
                blocks.push_back(expression.then_block.get());
            if (expression.else_block)
                blocks.push_back(expression.else_block.get());
            if (expression.else_if)
                exprs.push_back(expression.else_if.get());
            break;
        case Expr::Kind::While:
            if (expression.condition)
                exprs.push_back(expression.condition.get());
            if (expression.while_body)
                blocks.push_back(expression.while_body.get());
            break;
        case Expr::Kind::For:
            if (expression.condition)
                exprs.push_back(expression.condition.get());
            if (expression.for_body)
                blocks.push_back(expression.for_body.get());
            if (expression.for_init && expression.for_init->expr)
                exprs.push_back(expression.for_init->expr.get());
            if (expression.for_step && expression.for_step->expr)
                exprs.push_back(expression.for_step->expr.get());
            break;
        case Expr::Kind::Block:
            if (expression.block)
                blocks.push_back(expression.block.get());
            break;
        default:
            break;
        }
    }

    void collectLocals(const Block& block, std::vector<LocalBinding>& locals) {
        std::vector<const Block*> blocks{&block};
        while (!blocks.empty()) {
            const Block* current = blocks.back();
            blocks.pop_back();
            for (const Stmt& statement : current->statements) {
                if (statement.kind == Stmt::Kind::Let && !statement.name.empty()) {
                    const std::size_t declared =
                        statement.expr ? statement.expr->span.byte_end : statement.span.byte_end;
                    locals.push_back({statement.name, current->span.byte_start,
                                      current->span.byte_end, declared});
                }
                if (statement.expr) {
                    std::vector<const Expr*> exprs{statement.expr.get()};
                    while (!exprs.empty()) {
                        const Expr* expression = exprs.back();
                        exprs.pop_back();
                        pushExprChildren(*expression, exprs, blocks);
                    }
                }
            }
            if (current->tail) {
                std::vector<const Expr*> exprs{current->tail.get()};
                while (!exprs.empty()) {
                    const Expr* expression = exprs.back();
                    exprs.pop_back();
                    pushExprChildren(*expression, exprs, blocks);
                }
            }
        }
    }

    [[nodiscard]] static bool isLocal(const std::vector<LocalBinding>& locals,
                                      const std::string& name, const Span& use) {
        for (const LocalBinding& local : locals) {
            if (local.name == name && use.byte_start >= local.scope_start &&
                use.byte_start < local.scope_end && use.byte_start >= local.declared) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] static std::string qualify(const std::string& module, const std::string& item) {
        std::string key;
        key.reserve(module.size() + item.size() + 2);
        key.append(module);
        key += "::";
        key.append(item);
        return key;
    }

    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    [[nodiscard]] bool isPublic(const std::string& module, const std::string& item) const {
        const auto found = by_module.find(module);
        if (found == by_module.end()) {
            return false;
        }
        for (const Function& function : modules[found->second].program.functions) {
            if (function.name == item) {
                return function.is_public;
            }
        }
        for (const Const& constant : modules[found->second].program.constants) {
            if (constant.name == item) {
                return constant.is_public;
            }
        }
        return false;
    }

    // Only the current module's declarations suppress the path error; a dependency's aggregate is
    // out of scope (SCOPE.md M18: cross-module aggregates are E0701).
    [[nodiscard]] bool isAggregateName(const std::string& module, const std::string& name) const {
        for (const Loaded& loaded : modules) {
            if (loaded.module_path != module) {
                continue;
            }
            for (const AggregateDecl& declaration : loaded.program.aggregates) {
                if (declaration.name == name) {
                    return true;
                }
            }
        }
        return false;
    }

    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    void rewriteFunction(Function& function, const std::string& module,
                         const std::unordered_map<std::string, std::string>& imports,
                         const std::map<std::string, std::string>& items) {
        std::vector<LocalBinding> locals;
        locals.reserve(function.parameters.size() + 8);
        for (const Parameter& parameter : function.parameters) {
            locals.push_back({parameter.name, function.body.span.byte_start,
                              function.body.span.byte_end, function.body.span.byte_start});
        }
        collectLocals(function.body, locals);
        std::vector<Expr*> expressions;
        std::vector<Block*> blocks{&function.body};
        while (!expressions.empty() || !blocks.empty()) {
            if (expressions.empty()) {
                Block* block = blocks.back();
                blocks.pop_back();
                for (Stmt& statement : block->statements) {
                    if (statement.expr)
                        expressions.push_back(statement.expr.get());
                }
                if (block->tail)
                    expressions.push_back(block->tail.get());
                continue;
            }
            Expr* expression = expressions.back();
            expressions.pop_back();
            switch (expression->kind) {
            case Expr::Kind::Call: {
                if (!expression->callee.empty()) {
                    const std::string original = expression->callee;
                    const std::size_t split = original.rfind("::");
                    std::string target;
                    if (split != std::string::npos) {
                        const std::string prefix = original.substr(0, split);
                        const std::string item = original.substr(split + 2);
                        std::string key;
                        key.reserve(prefix.size() + item.size() + 2);
                        key.append(prefix);
                        key += "::";
                        key.append(item);
                        if (const auto found = items.find(key); found != items.end()) {
                            target = found->second;
                            if (prefix != module && !isPublic(prefix, item)) {
                                std::string message = "`";
                                message += key;
                                message += "` is private";
                                addError(function.file, expression->span, "E0203", message);
                            }
                        } else if (!isAggregateName(module, prefix)) {
                            // `Enum::Variant(payload)` is resolved by sema.
                            addError(function.file, expression->span, "E0701",
                                     "qualified path `" + original +
                                         "` does not resolve to an imported module item");
                        }
                    } else if (!isLocal(locals, original, expression->span)) {
                        if (const auto own = items.find(qualify(module, original));
                            own != items.end()) {
                            target = own->second;
                        } else if (const auto local = imports.find(original);
                                   local != imports.end()) {
                            target = local->second;
                        } else if (const auto found = items.find(qualify(module, original));
                                   found != items.end()) {
                            target = found->second;
                        }
                    }
                    if (!target.empty()) {
                        expression->callee = target;
                    }
                }
                for (auto& argument : expression->arguments) {
                    if (argument)
                        expressions.push_back(argument.get());
                }
                break;
            }
            case Expr::Kind::Unary:
                if (expression->operand)
                    expressions.push_back(expression->operand.get());
                break;
            case Expr::Kind::Binary:
                if (expression->lhs)
                    expressions.push_back(expression->lhs.get());
                if (expression->rhs)
                    expressions.push_back(expression->rhs.get());
                break;
            case Expr::Kind::If:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->then_block)
                    blocks.push_back(expression->then_block.get());
                if (expression->else_block)
                    blocks.push_back(expression->else_block.get());
                if (expression->else_if)
                    expressions.push_back(expression->else_if.get());
                break;
            case Expr::Kind::Block:
                if (expression->block)
                    blocks.push_back(expression->block.get());
                break;
            case Expr::Kind::While:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->while_body)
                    blocks.push_back(expression->while_body.get());
                break;
            case Expr::Kind::For:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->for_body)
                    blocks.push_back(expression->for_body.get());
                if (expression->for_init && expression->for_init->expr)
                    expressions.push_back(expression->for_init->expr.get());
                if (expression->for_step && expression->for_step->expr)
                    expressions.push_back(expression->for_step->expr.get());
                break;
            case Expr::Kind::Cast:
                if (expression->operand)
                    expressions.push_back(expression->operand.get());
                break;
            case Expr::Kind::StructLiteral:
                for (const FieldInit& init : expression->field_inits) {
                    if (init.value)
                        expressions.push_back(init.value.get());
                }
                break;
            case Expr::Kind::Field:
                if (expression->base)
                    expressions.push_back(expression->base.get());
                break;
            case Expr::Kind::ArrayLiteral:
                for (auto& element : expression->elements) {
                    if (element)
                        expressions.push_back(element.get());
                }
                if (expression->repeat_value)
                    expressions.push_back(expression->repeat_value.get());
                break;
            case Expr::Kind::Index:
                if (expression->base)
                    expressions.push_back(expression->base.get());
                if (expression->index)
                    expressions.push_back(expression->index.get());
                break;
            case Expr::Kind::Match:
                if (expression->scrutinee)
                    expressions.push_back(expression->scrutinee.get());
                for (const MatchArm& arm : expression->match_arms) {
                    if (arm.value)
                        expressions.push_back(arm.value.get());
                }
                break;
            case Expr::Kind::Name: {
                const std::string original = expression->text;
                const std::size_t split = original.rfind("::");
                if (split != std::string::npos) {
                    const std::string prefix = original.substr(0, split);
                    const std::string item = original.substr(split + 2);
                    const std::string key = qualify(prefix, item);
                    const auto found = items.find(key);
                    if (found != items.end()) {
                        if (prefix != module && !isPublic(prefix, item)) {
                            addError(function.file, expression->span, "E0203",
                                     "`" + key + "` is private");
                        }
                        expression->text = found->second;
                    } else if (!isAggregateName(module, prefix)) {
                        // `Enum::Variant` paths are resolved by sema, not by module imports.
                        addError(function.file, expression->span, "E0701",
                                 "path expression `" + original + "` does not resolve");
                    }
                } else if (!isLocal(locals, original, expression->span)) {
                    if (const auto local = imports.find(original); local != imports.end()) {
                        expression->text = local->second;
                    } else if (const auto own = items.find(qualify(module, original));
                               own != items.end()) {
                        expression->text = own->second;
                    }
                }
                break;
            }
            default:
                break;
            }
        }
    }

    void rewriteConst(Const& constant, const std::string& module,
                      const std::unordered_map<std::string, std::string>& imports,
                      const std::map<std::string, std::string>& items) {
        std::vector<Expr*> expressions{constant.value.get()};
        std::vector<Block*> blocks;
        while (!expressions.empty() || !blocks.empty()) {
            if (expressions.empty()) {
                Block* block = blocks.back();
                blocks.pop_back();
                if (block->tail) {
                    expressions.push_back(block->tail.get());
                }
                continue;
            }
            Expr* expression = expressions.back();
            expressions.pop_back();
            switch (expression->kind) {
            case Expr::Kind::Name: {
                const std::string original = expression->text;
                const std::size_t split = original.rfind("::");
                if (split != std::string::npos) {
                    const std::string prefix = original.substr(0, split);
                    const std::string item = original.substr(split + 2);
                    const std::string key = qualify(prefix, item);
                    if (const auto found = items.find(key); found != items.end()) {
                        if (prefix != module && !isPublic(prefix, item)) {
                            addError(constant.file, expression->span, "E0203",
                                     "`" + key + "` is private");
                        } else {
                            expression->text = found->second;
                        }
                    }
                } else if (const auto own = items.find(qualify(module, original));
                           own != items.end()) {
                    expression->text = own->second;
                } else if (const auto local = imports.find(original); local != imports.end()) {
                    expression->text = local->second;
                }
                break;
            }
            case Expr::Kind::Cast:
            case Expr::Kind::Unary:
                if (expression->operand)
                    expressions.push_back(expression->operand.get());
                break;
            case Expr::Kind::Binary:
                if (expression->lhs)
                    expressions.push_back(expression->lhs.get());
                if (expression->rhs)
                    expressions.push_back(expression->rhs.get());
                break;
            case Expr::Kind::If:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->then_block)
                    blocks.push_back(expression->then_block.get());
                if (expression->else_block)
                    blocks.push_back(expression->else_block.get());
                if (expression->else_if)
                    expressions.push_back(expression->else_if.get());
                break;
            case Expr::Kind::Block:
                if (expression->block)
                    blocks.push_back(expression->block.get());
                break;
            case Expr::Kind::While:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->while_body)
                    blocks.push_back(expression->while_body.get());
                break;
            case Expr::Kind::For:
                if (expression->condition)
                    expressions.push_back(expression->condition.get());
                if (expression->for_body)
                    blocks.push_back(expression->for_body.get());
                if (expression->for_init && expression->for_init->expr)
                    expressions.push_back(expression->for_init->expr.get());
                if (expression->for_step && expression->for_step->expr)
                    expressions.push_back(expression->for_step->expr.get());
                break;
            default:
                break;
            }
        }
    }

    Package finish() {
        // Build item table and validate per-module duplicates.
        std::map<std::string, std::string> items;
        for (const Loaded& loaded : modules) {
            std::set<std::string> local_names;
            for (const Const& constant : loaded.program.constants) {
                if (!local_names.insert(constant.name).second) {
                    addError(loaded.path, constant.span, "E0202",
                             "duplicate declaration `" + constant.name + "`");
                }
            }
            for (const Const& constant : loaded.program.constants) {
                std::string mangled;
                mangle(loaded.module_path, constant.name, mangled);
                const std::string target = loaded.module_path == "crate" ? constant.name : mangled;
                items[loaded.module_path + "::" + constant.name] = target;
            }
            for (const Function& function : loaded.program.functions) {
                if (!local_names.insert(function.name).second) {
                    addError(loaded.path, function.span, "E0202",
                             "duplicate declaration `" + function.name + "`");
                }
                std::string mangled;
                mangle(loaded.module_path, function.name, mangled);
                const std::string target = (function.name == "main" && &loaded == &modules.front())
                                               ? function.name
                                           : loaded.module_path == "crate" ? function.name
                                                                           : mangled;
                items[loaded.module_path + "::" + function.name] = target;
            }
        }
        for (Loaded& loaded : modules) {
            std::unordered_map<std::string, std::string> imports;
            for (const Use& use : loaded.program.uses) {
                std::vector<std::string> prefix(use.path.begin(), use.path.end() - 1);
                const std::string module = join(prefix, "::");
                const std::string item = use.path.back();
                if (!by_module.contains(module) || failed_identities_.contains(module)) {
                    continue;
                }
                const std::string target_key = qualify(module, item);
                const auto target = items.find(target_key);
                if (target == items.end()) {
                    std::string message = "unknown imported item `";
                    message += target_key;
                    message += "`";
                    addError(loaded.path, use.span, "E0201", message);
                    continue;
                }
                const Loaded& source_module = modules[by_module.at(module)];
                bool is_public = false;
                for (const Function& function : source_module.program.functions) {
                    if (function.name == item) {
                        is_public = function.is_public;
                    }
                }
                for (const Const& constant : source_module.program.constants) {
                    if (constant.name == item) {
                        is_public = constant.is_public;
                    }
                }
                if (module != loaded.module_path && !is_public) {
                    std::string message = "`";
                    message += target_key;
                    message += "` is private";
                    addError(loaded.path, use.span, "E0203", message);
                    continue;
                }
                const std::string local = use.alias.empty() ? item : use.alias;
                if (module == loaded.module_path && local == item) {
                    continue;
                }
                for (const Function& function : loaded.program.functions) {
                    if (function.name == local) {
                        addError(loaded.path, use.span, "E0202",
                                 "import `" + local + "` conflicts with a module declaration");
                    }
                }
                for (const Const& constant : loaded.program.constants) {
                    if (constant.name == local) {
                        addError(loaded.path, use.span, "E0202",
                                 "import `" + local + "` conflicts with a module declaration");
                    }
                }
                if (imports.contains(local)) {
                    addError(loaded.path, use.span, "E0202",
                             "duplicate import binding `" + local + "`");
                    continue;
                }
                imports[local] = target->second;
            }
            for (Const& constant : loaded.program.constants) {
                constant.file = loaded.path;
                rewriteConst(constant, loaded.module_path, imports, items);
                constant.module_path = loaded.module_path;
            }
            for (Function& function : loaded.program.functions) {
                rewriteFunction(function, loaded.module_path, imports, items);
                function.file = loaded.path;
                function.module_path = loaded.module_path;
            }
        }
        for (std::size_t module_index = 0; module_index < modules.size(); ++module_index) {
            Loaded& loaded = modules[module_index];
            if (loaded.module_path == "crate") {
                continue;
            }
            for (Const& constant : loaded.program.constants) {
                std::string mangled;
                mangle(loaded.module_path, constant.name, mangled);
                constant.name = mangled;
                constant.file = loaded.path;
                constant.module_path = loaded.module_path;
            }
            for (Function& function : loaded.program.functions) {
                if (module_index == 0 && function.name == "main") {
                    continue;
                }
                std::string mangled;
                mangle(loaded.module_path, function.name, mangled);
                function.name = mangled;
            }
        }
        Package package;
        package.ok = !diagnostics.hasErrors();
        package.diagnostics = diagnostics.diagnostics();
        package.program.file = modules.empty() ? "" : modules.front().path;
        package.program.root_module = modules.empty() ? "crate" : modules.front().module_path;
        for (Loaded& loaded : modules) {
            for (frontend::Const& constant : loaded.program.constants) {
                constant.file = loaded.path;
                constant.module_path = loaded.module_path;
                package.program.constants.push_back(std::move(constant));
            }
            for (Function& function : loaded.program.functions) {
                package.program.functions.push_back(std::move(function));
            }
            for (frontend::AggregateDecl& declaration : loaded.program.aggregates) {
                declaration.module_path = loaded.module_path;
                package.program.aggregates.push_back(std::move(declaration));
            }
            package.sources.push_back(std::move(loaded.source));
        }
        return package;
    }
};

} // namespace

Package loadPackage(const std::string& root_path, const std::optional<std::string>& module_root) {
    Loader loader;
    loader.module_root = module_root;
    loader.load(root_path, {"crate"}, true);
    // The root header may name a different module; locate it by its source path.
    if (loader.modules.empty()) {
        Package package;
        package.diagnostics = loader.diagnostics.diagnostics();
        return package;
    }
    Loaded& root = loader.modules.front();
    if (!root.program.module_path.empty()) {
        root.module_path = join(root.program.module_path, "::");
        loader.by_module[root.module_path] = 0;
    }
    // Re-key the root from the provisional crate path used during parsing.
    loader.by_module.erase("crate");
    loader.by_module[root.module_path] = 0;
    return loader.finish();
}

} // namespace langc::frontend
