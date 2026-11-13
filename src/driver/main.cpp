#include "langc/frontend/diagnostic.h"
#include "langc/frontend/frontend.h"
#include "langc/sema/analyzer.h"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#ifndef LANGC_VERSION
#define LANGC_VERSION "0.0.0"
#endif
#ifndef LANGC_BUILD_ID
#define LANGC_BUILD_ID "unknown"
#endif
#ifndef LANGC_TARGET_TRIPLE
#define LANGC_TARGET_TRIPLE "unknown"
#endif
#ifndef LANGC_LLVM_STATUS
#define LANGC_LLVM_STATUS "unavailable (LLVM support not built)"
#endif

namespace {

void print_version() {
    std::cout << "langc " << LANGC_VERSION << '\n'
              << "build: " << LANGC_BUILD_ID << '\n'
              << "target: " << LANGC_TARGET_TRIPLE << '\n'
              << "LLVM: " << LANGC_LLVM_STATUS << '\n';
}

void print_help() {
    std::cout << "Usage: langc <command> [options] [inputs...]\n"
              << "Commands:\n"
              << "  check <file> [--diagnostic-format=human|json]\n"
              << "  version, --version\n"
              << "  --help, -h\n";
}

int run_check(const std::string& path, const bool json) {
    const langc::frontend::FrontendResult result = langc::frontend::analyzeFile(path);
    if (!result.io_error.empty()) {
        std::cerr << "langc: " << result.io_error << '\n';
        return 2;
    }
    std::vector<langc::frontend::Diagnostic> diagnostics = result.diagnostics;
    bool has_errors = result.hasErrors();
    if (!has_errors && result.source && result.program) {
        langc::sema::SemaResult semantic = langc::sema::analyze(*result.program, *result.source);
        has_errors = semantic.hasErrors();
        diagnostics.insert(diagnostics.end(), semantic.diagnostics.begin(),
                           semantic.diagnostics.end());
    }
    if (json) {
        std::cerr << langc::frontend::formatJson(diagnostics, result.source.get()) << '\n';
    } else {
        for (const langc::frontend::Diagnostic& diagnostic : diagnostics) {
            std::cerr << langc::frontend::formatHuman(diagnostic, result.source.get());
        }
    }
    return has_errors ? 1 : 0;
}

int check_command(const int argc, char* argv[]) {
    std::string path;
    bool saw_file = false;
    bool json = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (argument == "--help" || argument == "-h") {
            print_help();
            return 0;
        }
        constexpr std::string_view format_prefix = "--diagnostic-format=";
        if (argument.substr(0, format_prefix.size()) == format_prefix) {
            const std::string_view format = argument.substr(format_prefix.size());
            if (format == "human") {
                json = false;
            } else if (format == "json") {
                json = true;
            } else {
                std::cerr << "langc: unsupported diagnostic format `" << format << "`\n";
                return 2;
            }
            continue;
        }
        if (!argument.empty() && argument.front() == '-') {
            std::cerr << "langc: unknown option `" << argument << "`\n";
            return 2;
        }
        if (saw_file) {
            std::cerr << "langc: check accepts exactly one input file\n";
            return 2;
        }
        path = std::string(argument);
        saw_file = true;
    }
    if (!saw_file) {
        std::cerr << "langc: check requires an input file\n";
        return 2;
    }
    return run_check(path, json);
}

} // namespace

int main(const int argc, char* argv[]) {
    if (argc == 2) {
        const std::string_view command{argv[1]};
        if (command == "version" || command == "--version") {
            print_version();
            return 0;
        }
        if (command == "--help" || command == "-h") {
            print_help();
            return 0;
        }
    }

    if (argc >= 2) {
        const std::string_view command{argv[1]};
        if (command == "check") {
            return check_command(argc, argv);
        }
        if (command == "build" || command == "run") {
            std::cerr << "langc: `" << command
                      << "` is not available until the M4 execution milestone\n";
            return 2;
        }
    }

    print_help();
    std::cerr << "langc: unknown or incomplete command\n";
    return 2;
}
