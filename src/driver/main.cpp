#include <iostream>
#include <string_view>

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
              << "M1 commands: version, --version, --help\n";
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

    print_help();
    std::cerr << "langc: only the M1 version/help commands are available in this build\n";
    return 2;
}
