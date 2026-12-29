#include "langc/frontend/diagnostic.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"
#include "langc/frontend/source.h"
#include "langc/sema/analyzer.h"
#include "langc/sema/evaluator.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Parsed {
    explicit Parsed(std::string_view text)
        : source("unit.lang", std::vector<char>(text.begin(), text.end())) {
        langc::frontend::Lexer lexer(source, diagnostics);
        langc::frontend::LexResult lexed = lexer.run();
        langc::frontend::Parser parser(lexed.tokens, source.path(), diagnostics);
        program = parser.parse();
        diagnostics.finalize();
    }

    langc::frontend::SourceFile source;
    langc::frontend::DiagnosticSink diagnostics;
    langc::frontend::Program program;
};

[[nodiscard]] bool hasCode(const langc::sema::SemaResult& result, std::string_view code) {
    for (const langc::frontend::Diagnostic& diagnostic : result.diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] langc::sema::Value integer(const std::int32_t value) {
    return langc::sema::Value{langc::sema::TypeKind::I32, value, 0, false};
}

[[nodiscard]] langc::sema::Value boolean(const bool value) {
    return langc::sema::Value{langc::sema::TypeKind::Bool, 0, 0, value};
}

void test_arithmetic_and_calls() {
    Parsed parsed(R"(
fn inc(x: i32) -> i32 { x + 1 }
fn add(a: i32, b: i32) -> i32 { return a + b; }
fn main() -> i32 { inc(add(20, 21)) }
fn later() -> i32 { 7 }
fn call_later() -> i32 { later() }
)");
    assert(!parsed.diagnostics.hasErrors());
    langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    assert(sema.program != nullptr);
    const langc::sema::EvalResult result = langc::sema::evaluate(*sema.program, "main", {});
    if (!result.ok) {
        std::cerr << "trap: " << result.trap << "\n";
    }
    assert(result.ok);
    assert(result.value.type == langc::sema::TypeKind::I32);
    assert(result.value.integer == 42);
    const auto later = langc::sema::evaluate(*sema.program, "call_later", {});
    assert(later.ok && later.value.integer == 7);
}

void test_if_and_never_branch() {
    Parsed parsed(R"(
fn choose(flag: bool, a: i32, b: i32) -> i32 {
    if flag { a } else { b }
}
fn guarded(flag: bool) -> i32 {
    if flag { return 1; } else { 2 }
}
fn fact(n: i32) -> i32 {
    if n <= 1 { 1 } else { n * fact(n - 1) }
}
)");
    langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto chosen =
        langc::sema::evaluate(*sema.program, "choose", {boolean(true), integer(7), integer(9)});
    assert(chosen.ok && chosen.value.integer == 7);
    const auto guarded = langc::sema::evaluate(*sema.program, "guarded", {boolean(false)});
    assert(guarded.ok && guarded.value.integer == 2);
    const auto factorial = langc::sema::evaluate(*sema.program, "fact", {integer(5)});
    assert(factorial.ok && factorial.value.integer == 120);
}

void test_traps() {
    Parsed parsed(R"(
fn overflow() -> i32 { 2147483647 + 1 }
fn divide() -> i32 { 10 / 0 }
fn negate() -> i32 { -2147483648 }
)");
    langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto overflow = langc::sema::evaluate(*sema.program, "overflow", {});
    assert(!overflow.ok && overflow.trap.find("overflow") != std::string::npos);
    const auto divide = langc::sema::evaluate(*sema.program, "divide", {});
    assert(!divide.ok && divide.trap.find("division by zero") != std::string::npos);
    const auto negate = langc::sema::evaluate(*sema.program, "negate", {});
    assert(negate.ok);
    assert(negate.value.integer == INT32_MIN);
}

void test_semantic_errors() {
    Parsed parsed(R"(
fn duplicate() -> i32 { 1 }
fn duplicate() -> i32 { 2 }
fn mismatch() -> i32 { return true; }
fn unknown() -> i32 { return missing; }
fn duplicate_local() -> i32 { let x: i32 = 1; let x: i32 = 2; x }
fn wrong_arity() -> i32 { duplicate(1) }
)");
    langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(sema.hasErrors());
    assert(sema.program == nullptr);
    assert(hasCode(sema, "E0202"));
    assert(hasCode(sema, "E0301"));
    assert(hasCode(sema, "E0201"));
}

void test_call_depth_trap() {
    Parsed parsed(R"(
fn recurse() -> unit { recurse(); }
)");
    assert(!parsed.diagnostics.hasErrors());
    langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto result = langc::sema::evaluate(*sema.program, "recurse", {});
    assert(!result.ok);
    assert(result.trap.find("call depth") != std::string::npos);
}

void test_nested_block_depth_trap() {
    for (const int depth : {0, 4, 10, 16, 27, 32, 62, 63, 64}) {
        std::string source = "fn f() -> i32 { ";
        for (int index = 0; index < depth; ++index) {
            source += "{ ";
        }
        source += "f()";
        for (int index = 0; index < depth; ++index) {
            source += " }";
        }
        source += " }";
        Parsed parsed(source);
        assert(!parsed.diagnostics.hasErrors());
        langc::sema::SemaResult sema = langc::sema::analyze(parsed.program, parsed.source);
        assert(!sema.hasErrors());
        const auto result = langc::sema::evaluate(*sema.program, "f", {});
        assert(!result.ok);
        assert(result.trap.find("depth") != std::string::npos);
    }
}

void test_semantic_rejections() {
    Parsed unit_local(R"(
fn main() -> i32 { let x = (); 0 }
)");
    auto unit = langc::sema::analyze(unit_local.program, unit_local.source);
    assert(unit.hasErrors());
    assert(hasCode(unit, "E0701"));

    Parsed unit_annotation(R"(
fn main() -> i32 { let x: unit = (); 0 }
)");
    assert(unit_annotation.diagnostics.hasErrors());
    bool unit_message = false;
    for (const auto& diagnostic : unit_annotation.diagnostics.diagnostics()) {
        if (diagnostic.code == "E0701") {
            unit_message = diagnostic.message.find("unit locals") != std::string::npos &&
                           diagnostic.message.find("unit parameters") == std::string::npos;
        }
    }
    assert(unit_message);

    Parsed nonunit_call(R"(
fn f() -> i32 { 7 }
fn main() -> i32 { f(); 0 }
)");
    auto call = langc::sema::analyze(nonunit_call.program, nonunit_call.source);
    assert(call.hasErrors());
    assert(hasCode(call, "E0701"));

    Parsed range(R"(
fn main() -> i64 { return 9223372036854775809i64; }
)");
    auto literal = langc::sema::analyze(range.program, range.source);
    assert(literal.hasErrors());
    assert(hasCode(literal, "E0002"));
    assert(!hasCode(literal, "E0303"));

    Parsed shadow(R"(
fn f() -> i32 { 7 }
fn main() -> i32 { let f: i32 = 1; f() }
)");
    auto shadowed = langc::sema::analyze(shadow.program, shadow.source);
    assert(shadowed.hasErrors());
    assert(hasCode(shadowed, "E0701"));

    Parsed function_item(R"(
fn f() -> i32 { 1 }
fn main() -> i32 { f }
)");
    auto item = langc::sema::analyze(function_item.program, function_item.source);
    assert(item.hasErrors());
    assert(hasCode(item, "E0701"));
}

void test_nested_min_literal() {
    Parsed parsed(R"(
fn nested() -> i32 { -(-2147483648) }
fn nested_space() -> i32 { - -2147483648 }
fn nested_suffix() -> i32 { -(-2147483648i32) }
fn nested_parens() -> i32 { -((-2147483648)) }
fn triple() -> i32 { - - -2147483648 }
fn direct() -> i32 { -2147483648 }
)");
    assert(!parsed.diagnostics.hasErrors());
    auto sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto nested = langc::sema::evaluate(*sema.program, "nested", {});
    assert(!nested.ok);
    assert(nested.trap.find("unary negation") != std::string::npos);
    const auto nested_space = langc::sema::evaluate(*sema.program, "nested_space", {});
    assert(!nested_space.ok);
    assert(nested_space.trap.find("unary negation") != std::string::npos);
    const auto nested_suffix = langc::sema::evaluate(*sema.program, "nested_suffix", {});
    assert(!nested_suffix.ok);
    const auto nested_parens = langc::sema::evaluate(*sema.program, "nested_parens", {});
    assert(!nested_parens.ok);
    const auto direct = langc::sema::evaluate(*sema.program, "direct", {});
    assert(direct.ok);
    assert(direct.value.integer == INT32_MIN);

    const auto find_function = [&](std::string_view name) -> const langc::sema::HirFunction& {
        for (const auto& function : sema.program->functions) {
            if (function.name == name) {
                return function;
            }
        }
        assert(false);
        return sema.program->functions.front();
    };
    const auto& nested_hir = find_function("nested");
    assert(nested_hir.body.tail != nullptr);
    assert(nested_hir.body.tail->kind == langc::sema::HirExpr::Kind::Unary);
    const std::size_t nested_outer =
        parsed.source.text().find("-(", parsed.source.text().find('{'));
    assert(nested_outer != std::string_view::npos);
    assert(nested_hir.body.tail->span.byte_start == nested_outer);
    assert(nested_hir.body.tail->operand != nullptr);
    assert(nested_hir.body.tail->operand->kind == langc::sema::HirExpr::Kind::Integer);
    const langc::frontend::Span nested_folded = nested_hir.body.tail->operand->span;
    assert(nested_folded.byte_start == nested_outer + 2);
    assert(parsed.source.text().substr(nested_folded.byte_start,
                                       nested_folded.byte_end - nested_folded.byte_start) ==
           "-2147483648");

    const auto& spaced_hir = find_function("nested_space");
    assert(spaced_hir.body.tail != nullptr);
    assert(spaced_hir.body.tail->kind == langc::sema::HirExpr::Kind::Unary);
    assert(spaced_hir.body.tail->operand != nullptr);
    assert(spaced_hir.body.tail->operand->kind == langc::sema::HirExpr::Kind::Integer);
    const langc::frontend::Span spaced_folded = spaced_hir.body.tail->operand->span;
    assert(parsed.source.text().substr(spaced_folded.byte_start,
                                       spaced_folded.byte_end - spaced_folded.byte_start) ==
           "-2147483648");

    const auto& triple_hir = find_function("triple");
    assert(triple_hir.body.tail != nullptr);
    assert(triple_hir.body.tail->kind == langc::sema::HirExpr::Kind::Unary);
    assert(triple_hir.body.tail->operand != nullptr);
    assert(triple_hir.body.tail->operand->kind == langc::sema::HirExpr::Kind::Unary);
    const std::size_t triple_outer =
        parsed.source.text().find("- - -", parsed.source.text().find("triple"));
    assert(triple_outer != std::string_view::npos);
    assert(triple_hir.body.tail->span.byte_start == triple_outer);
    assert(triple_hir.body.tail->operand->span.byte_start == triple_outer + 2);
    assert(triple_hir.body.tail->operand->operand != nullptr);
    assert(triple_hir.body.tail->operand->operand->kind == langc::sema::HirExpr::Kind::Integer);
    const langc::frontend::Span triple_folded = triple_hir.body.tail->operand->operand->span;
    assert(triple_folded.byte_start == triple_outer + 4);
    assert(parsed.source.text().substr(triple_folded.byte_start,
                                       triple_folded.byte_end - triple_folded.byte_start) ==
           "-2147483648");

    const auto& direct_hir = find_function("direct");
    assert(direct_hir.body.tail != nullptr);
    assert(direct_hir.body.tail->kind == langc::sema::HirExpr::Kind::Integer);
    const langc::frontend::Span direct_span = direct_hir.body.tail->span;
    assert(parsed.source.text().substr(direct_span.byte_start,
                                       direct_span.byte_end - direct_span.byte_start) ==
           "-2147483648");
}

void test_nested_control_flow() {
    std::string source = "fn f(x: i32) -> i32 { ";
    for (int index = 0; index < 64; ++index) {
        source += "if x == 0 { 0 } else { ";
    }
    source += "x";
    for (int index = 0; index < 64; ++index) {
        source += " }";
    }
    source += " }";
    Parsed parsed(source);
    assert(!parsed.diagnostics.hasErrors());
    auto sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto result = langc::sema::evaluate(*sema.program, "f", {integer(0)});
    assert(result.ok);
    assert(result.value.integer == 0);

    std::string right = "fn g() -> i32 { 1";
    for (int index = 0; index < 200; ++index) {
        right += " + (1";
    }
    for (int index = 0; index < 200; ++index) {
        right += ")";
    }
    right += " }";
    Parsed right_parsed(right);
    assert(!right_parsed.diagnostics.hasErrors());
    auto right_sema = langc::sema::analyze(right_parsed.program, right_parsed.source);
    assert(!right_sema.hasErrors());
    const auto right_result = langc::sema::evaluate(*right_sema.program, "g", {});
    assert(right_result.ok);
    assert(right_result.value.integer == 201);
}

void test_deep_blocks() {
    std::string source = "fn main() -> i32 { ";
    for (int index = 0; index < 512; ++index) {
        source += "{ ";
    }
    source += "1";
    for (int index = 0; index < 512; ++index) {
        source += " }";
    }
    source += " }";
    Parsed parsed(source);
    assert(!parsed.diagnostics.hasErrors());
    auto sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto result = langc::sema::evaluate(*sema.program, "main", {});
    assert(result.ok);
    assert(result.value.integer == 1);
}

void test_binary_error_span() {
    Parsed parsed("fn main() -> i32 { 1 + true + 2 }");
    auto sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(sema.hasErrors());
    bool found = false;
    for (const auto& diagnostic : sema.diagnostics) {
        if (diagnostic.code == "E0301") {
            found = true;
            assert(diagnostic.primary.byte_start == 19);
            assert(diagnostic.primary.byte_end == 27);
        }
    }
    assert(found);
}

void test_unused_warnings() {
    Parsed unused(R"(
fn main() -> i32 { let unused: i32 = 1; 0 }
)");
    auto warnings = langc::sema::analyze(unused.program, unused.source);
    assert(!warnings.hasErrors());
    assert(hasCode(warnings, "W0001"));

    Parsed underscore(R"(
fn main() -> i32 { let _unused: i32 = 1; 0 }
)");
    auto exempt = langc::sema::analyze(underscore.program, underscore.source);
    assert(!exempt.hasErrors());
    assert(!hasCode(exempt, "W0001"));
}

void test_deep_evaluation() {
    std::string source = "fn main() -> i32 { return 1";
    for (int index = 0; index < 100000; ++index) {
        source += " + 1";
    }
    source += "; }";
    Parsed parsed(source);
    assert(!parsed.diagnostics.hasErrors());
    auto sema = langc::sema::analyze(parsed.program, parsed.source);
    assert(!sema.hasErrors());
    const auto result = langc::sema::evaluate(*sema.program, "main", {});
    assert(result.ok);
    assert(result.value.integer == 100001);
}

} // namespace

int main() {
    test_arithmetic_and_calls();
    test_if_and_never_branch();
    test_traps();
    test_semantic_errors();
    test_call_depth_trap();
    test_nested_block_depth_trap();
    test_semantic_rejections();
    test_nested_min_literal();
    test_nested_control_flow();
    test_deep_blocks();
    test_binary_error_span();
    test_unused_warnings();
    test_deep_evaluation();
    std::cout << "sema tests passed\n";
    return 0;
}
