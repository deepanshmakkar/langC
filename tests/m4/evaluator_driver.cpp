#include "langc/frontend/frontend.h"
#include "langc/sema/analyzer.h"
#include "langc/sema/evaluator.h"

#include <cstdint>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) {
        return 2;
    }
    langc::frontend::FrontendResult front = langc::frontend::analyzeFile(argv[1]);
    if (front.hasErrors() || !front.program) {
        return 2;
    }
    langc::sema::SemaResult sema = langc::sema::analyze(*front.program, *front.source);
    if (sema.hasErrors() || !sema.program) {
        return 2;
    }
    const langc::sema::EvalResult result = langc::sema::evaluate(*sema.program, "main");
    if (!result.ok) {
        std::cout << "trap\n";
        return 0;
    }
    if (result.value.type == langc::sema::TypeKind::Unit) {
        std::cout << "ok 0\n";
    } else if (result.value.type == langc::sema::TypeKind::I32) {
        std::cout << "ok " << (result.value.integer & 255) << '\n';
    } else {
        return 2;
    }
    return 0;
}
