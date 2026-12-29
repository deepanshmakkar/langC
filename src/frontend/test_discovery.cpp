#include "langc/frontend/test_discovery.h"

#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"
#include "langc/frontend/source.h"

#include <algorithm>
#include <vector>

namespace langc::frontend {

std::vector<TestCase> discoverTests(const SourceFile& source) {
    DiagnosticSink diagnostics;
    LexResult lexed = Lexer(source, diagnostics).run();
    Parser parser(lexed.tokens, source.path(), diagnostics);
    const Program program = parser.parse();
    std::vector<TestCase> tests;
    if (diagnostics.hasErrors()) {
        return tests;
    }
    for (const Function& function : program.functions) {
        if (!function.is_test) {
            continue;
        }
        const SourcePosition position = source.position(function.span.byte_start);
        tests.push_back({function.module_path, function.name, position.line, position.column});
    }
    std::stable_sort(tests.begin(), tests.end(), [](const TestCase& left, const TestCase& right) {
        if (left.module_path != right.module_path) {
            return left.module_path < right.module_path;
        }
        if (left.name != right.name) {
            return left.name < right.name;
        }
        return left.line < right.line;
    });
    return tests;
}

} // namespace langc::frontend
