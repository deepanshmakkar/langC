#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"
#include "langc/frontend/source.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(const bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

langc::frontend::LexResult lex(const std::string_view text,
                               langc::frontend::DiagnosticSink& diagnostics) {
    langc::frontend::SourceFile source("test.lang", std::vector<char>(text.begin(), text.end()));
    langc::frontend::Lexer lexer(source, diagnostics);
    return lexer.run();
}

langc::frontend::Program parse(const std::string_view text,
                               langc::frontend::DiagnosticSink& diagnostics) {
    langc::frontend::SourceFile source("test.lang", std::vector<char>(text.begin(), text.end()));
    langc::frontend::Lexer lexer(source, diagnostics);
    const langc::frontend::LexResult lexed = lexer.run();
    langc::frontend::Parser parser(lexed.tokens, "test.lang", diagnostics);
    return parser.parse();
}

bool hasCode(const langc::frontend::DiagnosticSink& diagnostics, const std::string_view code) {
    for (const langc::frontend::Diagnostic& diagnostic : diagnostics.diagnostics()) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

void testValidProgram() {
    langc::frontend::DiagnosticSink diagnostics;
    const langc::frontend::Program program =
        parse("fn main() -> i32 { let x: i32 = 1 + 2 * 3; return x; }", diagnostics);
    check(!diagnostics.hasErrors(), "valid program has no diagnostics");
    check(program.functions.size() == 1, "valid program has one function");
    if (!program.functions.empty()) {
        check(program.functions[0].name == "main", "function name is main");
        check(program.functions[0].body.statements.size() == 2,
              "function has let and return statements");
    }
}

void testValidControlFlow() {
    langc::frontend::DiagnosticSink diagnostics;
    const langc::frontend::Program program = parse(
        "fn choose(flag: bool) -> i32 { if flag { return 1; } else { return 2; } }", diagnostics);
    check(!diagnostics.hasErrors(), "if/else program has no diagnostics");
    check(program.functions.size() == 1, "if/else program has a function");
}

void testUnsupportedFeature() {
    langc::frontend::DiagnosticSink diagnostics;
    (void)parse("fn f() -> i32 { while true { } return 0; }", diagnostics);
    check(diagnostics.hasErrors(), "while is rejected");
    check(hasCode(diagnostics, "E0701"), "while reports E0701");
}

void testNonAssociativeComparison() {
    langc::frontend::DiagnosticSink diagnostics;
    (void)parse("fn f() -> bool { return true == false == true; }", diagnostics);
    check(diagnostics.hasErrors(), "chained equality is rejected");
    check(hasCode(diagnostics, "E0101"), "chained equality reports E0101");
}

void testDiagnosticCap() {
    std::string text = "fn f() -> i32 { ";
    text.append(150, '@');
    text += " return 0; }";
    langc::frontend::DiagnosticSink diagnostics;
    (void)parse(text, diagnostics);
    diagnostics.finalize();
    check(diagnostics.capped(), "diagnostic sink is capped");
    check(diagnostics.diagnostics().size() == 100, "diagnostics are capped at 100");
    if (!diagnostics.diagnostics().empty()) {
        check(diagnostics.diagnostics().back().code == "E0705", "last diagnostic is E0705");
    }
}

void testCharLiteralLexing() {
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex("'a'", diagnostics);
        check(!diagnostics.hasErrors(), "single-scalar char has no errors");
        check(!lexed.tokens.empty() &&
                  lexed.tokens.front().kind == langc::frontend::TokenKind::Char,
              "single-scalar char emits Char");
    }
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex("'a", diagnostics);
        check(!diagnostics.hasErrors(), "lifetime has no errors");
        check(!lexed.tokens.empty() &&
                  lexed.tokens.front().kind == langc::frontend::TokenKind::Lifetime,
              "apostrophe identifier emits Lifetime");
    }
    for (const std::string_view text : {"'a b'", "'12'", "'éa'", "'ab'", "''"}) {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex(text, diagnostics);
        check(hasCode(diagnostics, "E0003"), "multi-scalar char reports E0003");
        check(!hasCode(diagnostics, "E0102"), "multi-scalar char is not unterminated");
        check(lexed.tokens.size() == 1, "multi-scalar char emits no literal token");
    }
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex(R"("\'")", diagnostics);
        check(hasCode(diagnostics, "E0003"), "string rejects escaped apostrophe");
        check(lexed.tokens.size() == 1, "invalid string escape emits no token");
    }
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex(R"("\\")", diagnostics);
        check(!hasCode(diagnostics, "E0003"), "string accepts escaped backslash");
        check(!lexed.tokens.empty() &&
                  lexed.tokens.front().kind == langc::frontend::TokenKind::String,
              "valid string emits String");
    }
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex(R"("\"")", diagnostics);
        check(!hasCode(diagnostics, "E0003"), "string accepts escaped quote");
        check(!lexed.tokens.empty() &&
                  lexed.tokens.front().kind == langc::frontend::TokenKind::String,
              "escaped quote string emits String");
    }
    {
        langc::frontend::DiagnosticSink diagnostics;
        const auto lexed = lex(R"('\'')", diagnostics);
        check(!hasCode(diagnostics, "E0003"), "char accepts escaped apostrophe");
        check(!lexed.tokens.empty() &&
                  lexed.tokens.front().kind == langc::frontend::TokenKind::Char,
              "escaped apostrophe emits Char");
    }
}

void testDiagnosticCapBoundaries() {
    auto check_count = [](const std::size_t count) {
        const std::size_t expected_ordinary = count > 100 ? 99 : count;
        const bool expected_cap = count > 100;
        std::string text = "fn f() -> i32 { ";
        text.append(count, '@');
        text += " return 0; }";
        langc::frontend::DiagnosticSink diagnostics;
        (void)parse(text, diagnostics);
        diagnostics.finalize();
        std::size_t ordinary = 0;
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            if (diagnostic.code != "E0705") {
                ++ordinary;
            }
        }
        check(ordinary == expected_ordinary, "diagnostic cap keeps the expected ordinary count");
        check(diagnostics.capped() == expected_cap, "diagnostic cap state matches boundary");
        if (expected_cap) {
            check(!diagnostics.diagnostics().empty() &&
                      diagnostics.diagnostics().back().code == "E0705",
                  "capped diagnostics end with E0705");
        }
    };
    check_count(99);
    check_count(100);
    check_count(101);
}

void testUtf8Validation() {
    check(!langc::frontend::validateUtf8("plain ASCII").has_value(), "ASCII is valid UTF-8");
    const auto invalid = langc::frontend::validateUtf8("\xC3\x28");
    check(invalid.has_value(), "invalid continuation is rejected");
    if (invalid.has_value()) {
        check(invalid->offset == 0, "invalid UTF-8 offset is 0");
        check(invalid->length == 2, "invalid UTF-8 length is 2");
    }
}

void testPositions() {
    langc::frontend::SourceFile source("positions.lang", std::vector<char>{'a', '\n', '\t', 'b'});
    const langc::frontend::SourcePosition position = source.position(3);
    check(position.line == 2, "position line is 2");
    check(position.column == 5, "tab advances to column 5");
    check(source.lineText(1) == "a", "line text is a");
}

void testTriviaAndSpans() {
    const std::string text = "// lead\n/* block */ fn main() -> i32 { return 0; }\n";
    langc::frontend::SourceFile source("trivia.lang", std::vector<char>(text.begin(), text.end()));
    langc::frontend::DiagnosticSink diagnostics;
    langc::frontend::Lexer lexer(source, diagnostics);
    const langc::frontend::LexResult lexed = lexer.run();
    check(!diagnostics.hasErrors(), "trivia source lexes cleanly");
    check(lexed.trivia.size() >= 3, "trivia is retained");
    if (lexed.trivia.size() >= 3) {
        check(source.text(lexed.trivia[0].span) == "// lead", "line comment trivia text");
        check(source.text(lexed.trivia[1].span) == "\n", "newline whitespace trivia text");
        check(source.text(lexed.trivia[2].span) == "/* block */", "block comment trivia text");
    }
    check(!lexed.tokens.empty() && lexed.tokens.front().kind == langc::frontend::TokenKind::KwFn,
          "parser tokens omit leading trivia");
}

void testReservedDeclarations() {
    const std::string_view cases[] = {
        "fn i32() -> i32 { 0 }",
        "fn bool() -> bool { true }",
        "fn unit() -> unit { () }",
        "fn Copy() -> i32 { 0 }",
        "fn Fn() -> i32 { 0 }",
        "fn f(i32: i32) -> i32 { 0 }",
        "fn f() -> i32 { let bool: i32 = 1; 0 }",
        "fn f() -> i32 { let Fn: i32 = 1; 0 }",
    };
    for (const std::string_view text : cases) {
        langc::frontend::DiagnosticSink diagnostics;
        (void)parse(text, diagnostics);
        check(diagnostics.hasErrors(), "reserved declaration reports an error");
        check(hasCode(diagnostics, "E0101"), "reserved declaration reports E0101");
    }
}

} // namespace

int main() {
    testValidProgram();
    testValidControlFlow();
    testUnsupportedFeature();
    testNonAssociativeComparison();
    testDiagnosticCap();
    testDiagnosticCapBoundaries();
    testCharLiteralLexing();
    testUtf8Validation();
    testPositions();
    testTriviaAndSpans();
    testReservedDeclarations();
    if (failures != 0) {
        std::cerr << failures << " frontend test(s) failed\n";
        return 1;
    }
    std::cout << "frontend tests passed\n";
    return 0;
}
