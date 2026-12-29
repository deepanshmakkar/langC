#include "langc/frontend/diagnostic.h"
#include "langc/frontend/lexer.h"
#include "langc/frontend/parser.h"
#include "langc/frontend/source.h"

#include <cstddef>
#include <iostream>
#include <random>
#include <string>
#include <vector>

int main() {
    const std::string alphabet =
        "fn let return if else true false 0123456789_+-*/%(){};,:=<>!&|[]#\"'abc \n\t";
    std::mt19937 generator(0x5EEDU);
    std::uniform_int_distribution<int> length_distribution(0, 256);
    std::uniform_int_distribution<std::size_t> character_distribution(0, alphabet.size() - 1);

    for (int iteration = 0; iteration < 5000; ++iteration) {
        const int length = length_distribution(generator);
        std::string text;
        text.reserve(static_cast<std::size_t>(length));
        for (int index = 0; index < length; ++index) {
            text.push_back(alphabet[character_distribution(generator)]);
        }

        langc::frontend::SourceFile source("fuzz.lang",
                                           std::vector<char>(text.begin(), text.end()));
        langc::frontend::DiagnosticSink diagnostics;
        langc::frontend::Lexer lexer(source, diagnostics);
        langc::frontend::LexResult lexed = lexer.run();
        langc::frontend::Parser parser(lexed.tokens, "fuzz.lang", diagnostics);
        (void)parser.parse();
        diagnostics.finalize();
        if (diagnostics.diagnostics().size() > 100) {
            std::cerr << "fuzz smoke: diagnostic cap exceeded\n";
            return 1;
        }
        if (diagnostics.capped() && (diagnostics.diagnostics().empty() ||
                                     diagnostics.diagnostics().back().code != "E0705")) {
            std::cerr << "fuzz smoke: capped diagnostics missing E0705\n";
            return 1;
        }
    }
    std::cout << "frontend fuzz smoke passed\n";
    return 0;
}
