#include "langc/frontend/ast.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"
#include "langc/frontend/source.h"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "langc test dispatcher requires a source path and test id\n";
        return 2;
    }
    const std::string path = argv[1];
    const std::uint64_t wanted = std::strtoull(argv[2], nullptr, 10);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "langc: cannot read `" << path << "`\n";
        return 2;
    }
    const std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                                  std::istreambuf_iterator<char>());
    const langc::frontend::SourceFile source(path, bytes);
    langc::frontend::DiagnosticSink diagnostics;
    langc::frontend::LexResult lexed = langc::frontend::Lexer(source, diagnostics).run();
    langc::frontend::Parser parser(lexed.tokens, path, diagnostics);
    const langc::frontend::Program program = parser.parse();
    if (diagnostics.hasErrors()) {
        std::cerr << "langc: malformed test source\n";
        return 3;
    }
    std::uint64_t index = 0;
    for (const langc::frontend::Function& function : program.functions) {
        if (!function.is_test) {
            continue;
        }
        if (index++ != wanted) {
            continue;
        }
        if (function.is_extern || !function.parameters.empty() ||
            function.result.kind != langc::frontend::Type::Kind::Unit) {
            std::cerr << "langc: invalid test function\n";
            return 3;
        }
        std::cout << "test `" << function.name << "` selected\n";
        return 0;
    }
    std::cerr << "langc: unknown test id\n";
    return 2;
}
