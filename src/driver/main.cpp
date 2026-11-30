#include "langc/analysis/borrow.h"
#include "langc/analysis/ownership.h"
#include "langc/backend/layout.h"
#include "langc/backend/regalloc.h"
#include "langc/backend/schedule.h"
#include "langc/backend/x86_64.h"
#include "langc/frontend/diagnostic.h"
#include "langc/frontend/frontend.h"
#include "langc/frontend/package.h"
#include "langc/llvm/llvm_ir.h"
#include "langc/mir/mir.h"
#include "langc/sema/analyzer.h"
#include "langc/ssa/opt.h"
#include "langc/ssa/ssa.h"
#include "langc/ssa/typed_ir.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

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
#ifndef LANGC_CLANGXX
#define LANGC_CLANGXX "clang++"
#endif
#ifndef LANGC_CXX
#define LANGC_CXX "c++"
#endif
#ifndef LANGC_RUNTIME_LIB
#define LANGC_RUNTIME_LIB ""
#endif
#ifndef LANGC_RUNTIME_SANITIZERS
#define LANGC_RUNTIME_SANITIZERS ""
#endif

namespace {

namespace fs = std::filesystem;
namespace sema = langc::sema;

struct Compilation {
    langc::frontend::FrontendResult frontend;
    std::vector<langc::frontend::SourceFile> sources;
    langc::sema::SemaResult sema;
    std::vector<langc::frontend::Diagnostic> mir_diagnostics;
    std::unique_ptr<langc::mir::MirProgram> mir;
    std::unique_ptr<langc::ssa::SsaProgram> ssa;
    std::string internal_error;
};

struct Options {
    std::string command;
    std::string path;
    std::string output;
    std::string emit = "exe";
    std::string backend = "llvm";
    bool has_output = false;
    bool json = false;
    long timeout_seconds = 0;
    std::string module_root;
    langc::ssa::opt::Level opt_level = langc::ssa::opt::Level::O0;
    bool dump_passes = false;
    bool no_sched = false;
};

void print_version() {
    std::cout << "langc " << LANGC_VERSION << '\n'
              << "build: " << LANGC_BUILD_ID << '\n'
              << "target: " << LANGC_TARGET_TRIPLE << '\n'
              << "LLVM: " << LANGC_LLVM_STATUS << '\n';
}

void print_help() {
    std::cout
        << "Usage: langc <command> [options] [inputs...]\n"
        << "Commands:\n"
        << "  check <file> [--diagnostic-format=human|json]\n"
        << "  build <file> [-o PATH] [--emit=exe|llvm-ir|asm|machine-ir] [--backend=llvm|native]\n"
        << "  run <file> [--backend=llvm|native] [--timeout=SECONDS] "
           "[--diagnostic-format=human|json]\n"
        << "  --opt=O0|O1|O2  optimization level for check/build/run (default O0)\n"
        << "  --no-sched  disable M13 instruction scheduling for native builds\n"
        << "  --dump-passes  print verified IR after every optimization stage\n"
        << "  --module-root=<dir>  resolve non-bundled module imports under <dir>\n"
        << "  version, --version\n"
        << "  --help, -h\n";
}

std::vector<langc::frontend::Diagnostic> collect_diagnostics(const Compilation& compilation) {
    std::vector<langc::frontend::Diagnostic> diagnostics = compilation.frontend.diagnostics;
    diagnostics.insert(diagnostics.end(), compilation.sema.diagnostics.begin(),
                       compilation.sema.diagnostics.end());
    diagnostics.insert(diagnostics.end(), compilation.mir_diagnostics.begin(),
                       compilation.mir_diagnostics.end());
    return diagnostics;
}

void print_diagnostics(const Compilation& compilation,
                       const std::vector<langc::frontend::Diagnostic>& diagnostics,
                       const bool json) {
    if (json) {
        std::cerr << langc::frontend::formatJson(diagnostics, compilation.sources) << '\n';
        return;
    }
    for (const langc::frontend::Diagnostic& diagnostic : diagnostics) {
        const langc::frontend::SourceFile* source = nullptr;
        for (const langc::frontend::SourceFile& candidate : compilation.sources) {
            if (candidate.path() == diagnostic.file) {
                source = &candidate;
                break;
            }
        }
        std::cerr << langc::frontend::formatHuman(diagnostic, source);
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
Compilation compile_file(const std::string& path, const std::string& module_root,
                         const Options& options) {
    Compilation compilation;
    const std::optional<std::string> root =
        module_root.empty() ? std::nullopt : std::optional<std::string>(module_root);
    langc::frontend::Package package = langc::frontend::loadPackage(path, root);
    compilation.sources = package.sources;
    compilation.frontend.diagnostics = std::move(package.diagnostics);
    if (package.sources.empty()) {
        if (compilation.frontend.diagnostics.empty()) {
            compilation.frontend.io_error = "cannot read `" + path + "`";
        }
        return compilation;
    }
    compilation.frontend.source =
        std::make_unique<langc::frontend::SourceFile>(package.sources.front());
    compilation.frontend.program =
        std::make_unique<langc::frontend::Program>(std::move(package.program));
    if (compilation.frontend.hasErrors()) {
        return compilation;
    }
    compilation.sema =
        langc::sema::analyze(*compilation.frontend.program, *compilation.frontend.source);
    if (compilation.sema.hasErrors()) {
        return compilation;
    }
    try {
        compilation.mir =
            std::make_unique<langc::mir::MirProgram>(langc::mir::lower(*compilation.sema.program));
        langc::mir::verifyInitialization(*compilation.mir);
        const auto collect_initialization =
            [&](const langc::analysis::InitializationReport& initialization) {
                for (const langc::analysis::InitializationDiagnostic& diagnostic :
                     initialization.diagnostics) {
                    langc::frontend::Diagnostic converted;
                    converted.file = diagnostic.file.empty() ? compilation.frontend.source->path()
                                                             : diagnostic.file;
                    converted.code = diagnostic.code;
                    converted.message = diagnostic.message;
                    converted.primary = diagnostic.span;
                    converted.labels = diagnostic.labels;
                    converted.notes = diagnostic.notes;
                    compilation.mir_diagnostics.push_back(std::move(converted));
                }
            };
        collect_initialization(langc::analysis::analyzeInitialization(*compilation.mir, false));
        if (!compilation.mir_diagnostics.empty()) {
            return compilation;
        }
        const langc::analysis::BorrowReport borrowing =
            langc::analysis::analyzeBorrowing(*compilation.mir);
        for (const langc::analysis::BorrowDiagnostic& diagnostic : borrowing.diagnostics) {
            langc::frontend::Diagnostic converted;
            converted.file =
                diagnostic.file.empty() ? compilation.frontend.source->path() : diagnostic.file;
            converted.code = diagnostic.code;
            converted.message = diagnostic.message;
            converted.primary = diagnostic.span;
            converted.labels = diagnostic.labels;
            converted.notes = diagnostic.notes;
            compilation.mir_diagnostics.push_back(std::move(converted));
        }
        if (!compilation.mir_diagnostics.empty()) {
            return compilation;
        }
        collect_initialization(langc::analysis::analyzeInitialization(*compilation.mir, true));
        if (!compilation.mir_diagnostics.empty()) {
            return compilation;
        }
        langc::analysis::checkDrops(*compilation.mir);
        langc::mir::verifyInitialization(*compilation.mir);
        compilation.ssa =
            std::make_unique<langc::ssa::SsaProgram>(langc::ssa::build(*compilation.mir));
        langc::ssa::verify(*compilation.ssa);
        langc::ssa::opt::Options optimize_options;
        optimize_options.level = options.opt_level;
        optimize_options.dump_passes = options.dump_passes;
        optimize_options.dump = &std::cerr;
        langc::ssa::opt::optimize(*compilation.ssa, optimize_options);
        const langc::typed_ssa::Program typed = langc::typed_ssa::fromSsa(*compilation.ssa);
        langc::typed_ssa::verify(typed);
    } catch (const std::exception& exception) {
        compilation.internal_error = exception.what();
    }
    return compilation;
}

const langc::sema::HirFunction* find_main(const Compilation& compilation) {
    if (!compilation.sema.program) {
        return nullptr;
    }
    for (const langc::sema::HirFunction& function : compilation.sema.program->functions) {
        if (function.name == "main") {
            return &function;
        }
    }
    return nullptr;
}

bool has_eligible_main(const Compilation& compilation, langc::frontend::Diagnostic& diagnostic,
                       const std::string& command) {
    const langc::sema::HirFunction* main = find_main(compilation);
    diagnostic.severity = langc::frontend::Severity::error;
    diagnostic.code = "E0604";
    diagnostic.file = compilation.frontend.source ? compilation.frontend.source->path() : "";
    if (main == nullptr) {
        diagnostic.primary = langc::frontend::Span{0, 0};
        diagnostic.message = "`" + command + "` requires a root `fn main`";
        return false;
    }
    if (!main->parameters.empty()) {
        diagnostic.primary = main->span;
        diagnostic.message = "root `main` must not take parameters";
        return false;
    }
    if (main->result != langc::sema::TypeKind::Unit && main->result != langc::sema::TypeKind::I32) {
        diagnostic.primary = main->span;
        diagnostic.message = "root `main` must return `unit` or `i32`";
        return false;
    }
    return true;
}

int run_process(const std::vector<std::string>& arguments, std::string& output) {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        output = "could not create a pipe";
        return 3;
    }
    const pid_t child = fork();
    if (child < 0) {
        output = "could not fork";
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return 3;
    }
    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(pipe_fds[1], STDERR_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);
        for (const std::string& argument : arguments) {
            argv.push_back(const_cast<char*>(argument.c_str()));
        }
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(pipe_fds[1]);
    char buffer[4096];
    ssize_t count = 0;
    while ((count = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(count));
    }
    close(pipe_fds[0]);
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            output += "could not wait for child";
            return 3;
        }
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return WEXITSTATUS(status);
}

std::vector<std::string> split_flags(const std::string_view flags) {
    std::vector<std::string> result;
    std::string current;
    for (const char character : flags) {
        if (character == '|') {
            if (!current.empty()) {
                result.push_back(current);
                current.clear();
            }
        } else {
            current.push_back(character);
        }
    }
    if (!current.empty()) {
        result.push_back(current);
    }
    return result;
}

bool write_file(const fs::path& path, const std::string& contents) {
    std::ofstream stream(path);
    if (!stream) {
        return false;
    }
    stream << contents;
    return static_cast<bool>(stream);
}

fs::path make_temp_directory() {
    const fs::path base = fs::current_path() / ".tmp";
    std::error_code error;
    fs::create_directories(base, error);
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        const fs::path candidate =
            base / ("langc-" + std::to_string(static_cast<long long>(getpid())) + "-" +
                    std::to_string(attempt));
        if (fs::create_directory(candidate, error)) {
            return candidate;
        }
    }
    return {};
}

std::string main_wrapper(const sema::TypeKind result) {
    if (result == sema::TypeKind::I32) {
        return "extern \"C\" int langc_fn_main();\n"
               "int main(int argc, char** argv) { (void)argc; (void)argv; return langc_fn_main(); "
               "}\n";
    }
    return "extern \"C\" void langc_fn_main();\n"
           "int main(int argc, char** argv) { (void)argc; (void)argv; langc_fn_main(); return 0; "
           "}\n";
}

langc::machine::Program native_program(const Compilation& compilation, bool no_sched) {
    const auto typed = langc::typed_ssa::fromSsa(*compilation.ssa);
    langc::typed_ssa::verify(typed);
    auto program = langc::backend::select(typed);
    langc::backend::schedule(program, {!no_sched});
    const char* dump = std::getenv("LANGC_DUMP_BACKEND");
    const std::string_view dump_selector(dump == nullptr ? "" : dump);
    const char* allocator_name = std::getenv("LANGC_RA");
    const bool graph = allocator_name != nullptr && std::string_view(allocator_name) == "graph";
    const langc::backend::AllocatorKind kind =
        graph ? langc::backend::AllocatorKind::GraphColoring
              : langc::backend::AllocatorKind::LinearScan;
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        auto& function = program.functions.at(index);
        const auto liveness = langc::backend::computeLiveness(function);
        langc::backend::AllocationMetrics metrics;
        auto layout = graph ? langc::backend::allocateGraphColoring(function, liveness, {}, &metrics)
                            : langc::backend::allocateLinearScan(function, liveness, {}, &metrics);
        layout.scheduled = !no_sched;
        function.layout = layout;
        langc::backend::layoutBlocks(function);
        if (!dump_selector.empty() &&
            (dump_selector == "all" || dump_selector == "allocation")) {
            std::cerr << "function " << function.name << "\n"
                      << langc::backend::allocationReport(function, liveness);
        }
        langc::backend::verifyAllocation(function, liveness, kind);
    }
    langc::machine::verify(program);
    if (dump != nullptr && (dump_selector == "all" || dump_selector == "dag")) {
        for (const auto& function : program.functions) {
            std::cerr << langc::backend::scheduleDagText(function);
        }
    }
    return program;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters) Call order is backend, then output.
int build_executable(const Compilation& compilation, const std::string& backend,
                     const std::string& output, const fs::path& directory, bool no_sched) {
    const fs::path object_path = directory / "program.o";
    const fs::path wrapper_path = directory / "wrapper.cpp";
    const fs::path wrapper_object = directory / "wrapper.o";
    if (!write_file(wrapper_path, main_wrapper(find_main(compilation)->result))) {
        std::cerr << "langc: could not write temporary build files\n";
        return 3;
    }
    std::string process_output;
    int status = 0;
    if (backend == "native") {
        try {
            const auto program = native_program(compilation, no_sched);
            langc::machine::verify(program);
            const fs::path assembly_path = directory / "program.s";
            if (!write_file(assembly_path, langc::backend::emitAssembly(program, true))) {
                std::cerr << "langc: could not write native assembly\n";
                return 3;
            }
            status = run_process({LANGC_CXX, "-masm=intel", "-c", assembly_path.string(), "-o",
                                  object_path.string()},
                                 process_output);
        } catch (const langc::backend::Unsupported& error) {
            std::cerr << "langc: native backend: " << error.what() << '\n';
            return 2;
        } catch (const std::runtime_error& error) {
            std::cerr << "langc: native backend verification failed: " << error.what() << '\n';
            return 3;
        }
    } else {
        const fs::path ir_path = directory / "program.ll";
        if (!write_file(ir_path, langc::llvm_ir::emit(*compilation.ssa))) {
            std::cerr << "langc: could not write temporary build files\n";
            return 3;
        }
        status = run_process({LANGC_CLANGXX, "-O0", "-Wno-override-module", "-x", "ir", "-c",
                              ir_path.string(), "-o", object_path.string()},
                             process_output);
    }
    if (status != 0) {
        std::cerr << process_output;
        return 4;
    }
    if (backend == "llvm") {
        status = run_process(
            {LANGC_CXX, "-std=c++20", "-c", wrapper_path.string(), "-o", wrapper_object.string()},
            process_output);
        if (status != 0) {
            std::cerr << process_output;
            return 4;
        }
    }
    std::vector<std::string> link = {LANGC_CXX, "-pie"};
    if (backend == "llvm")
        link.push_back(wrapper_object.string());
    link.push_back(object_path.string());
    link.push_back(LANGC_RUNTIME_LIB);
    link.push_back("-o");
    link.push_back(output);
    for (const std::string& flag : split_flags(LANGC_RUNTIME_SANITIZERS)) {
        link.push_back(flag);
    }
    status = run_process(link, process_output);
    if (status != 0) {
        std::cerr << process_output;
        return 4;
    }
    return 0;
}

void print_run_error(const std::string_view code, const std::string& message, const bool json) {
    if (!json) {
        std::cerr << "error[" << code << "]: " << message << '\n';
        return;
    }
    std::cerr << "{\"schema_version\":1,\"diagnostics\":[{\"severity\":\"error\",\"code\":\""
              << code << "\",\"message\":\"" << message
              << "\",\"primary_span\":null,\"labels\":[],\"notes\":[],\"help\":null}]}\n";
}

int run_child(const fs::path& executable, const long timeout_seconds, const bool json) {
    const pid_t child = fork();
    if (child < 0) {
        std::cerr << "langc: could not fork for execution\n";
        return 3;
    }
    if (child == 0) {
        std::string name = executable.string();
        char* argv[] = {name.data(), nullptr};
        execv(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (timeout_seconds <= 0) {
        while (waitpid(child, &status, 0) < 0) {
            if (errno != EINTR) {
                return 3;
            }
        }
    } else {
        const auto now = std::chrono::steady_clock::now();
        const auto max_seconds = std::chrono::duration_cast<std::chrono::seconds>(
                                     std::chrono::steady_clock::time_point::max() - now)
                                     .count();
        const auto deadline = timeout_seconds >= max_seconds
                                  ? std::chrono::steady_clock::time_point::max()
                                  : now + std::chrono::seconds(timeout_seconds);
        while (true) {
            const pid_t result = waitpid(child, &status, WNOHANG);
            if (result == child) {
                break;
            }
            if (result < 0 && errno != EINTR) {
                return 3;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                kill(child, SIGKILL);
                while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
                }
                print_run_error("E0801",
                                "execution timed out after " + std::to_string(timeout_seconds) +
                                    " seconds",
                                json);
                return 124;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    if (WIFSIGNALED(status)) {
        const int signal = WTERMSIG(status);
        print_run_error("E0801", "process terminated by signal " + std::to_string(signal), json);
        return std::min(255, 128 + signal);
    }
    return WEXITSTATUS(status);
}

int check_command(const Options& options) {
    const Compilation compilation = compile_file(options.path, options.module_root, options);
    if (!compilation.frontend.io_error.empty()) {
        std::cerr << "langc: " << compilation.frontend.io_error << '\n';
        return 2;
    }
    const std::vector<langc::frontend::Diagnostic> diagnostics = collect_diagnostics(compilation);
    if (compilation.frontend.hasErrors() || compilation.sema.hasErrors() ||
        !compilation.mir_diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
        return 1;
    }
    if (!diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
    } else if (options.json) {
        std::cerr << "{\"schema_version\":1,\"diagnostics\":[]}\n";
    }
    if (!compilation.internal_error.empty()) {
        std::cerr << "langc: internal error: " << compilation.internal_error << '\n';
        return 3;
    }
    return 0;
}

int build_command(const Options& options) {
    const Compilation compilation = compile_file(options.path, options.module_root, options);
    if (!compilation.frontend.io_error.empty()) {
        std::cerr << "langc: " << compilation.frontend.io_error << '\n';
        return 2;
    }
    std::vector<langc::frontend::Diagnostic> diagnostics = collect_diagnostics(compilation);
    if (compilation.frontend.hasErrors() || compilation.sema.hasErrors() ||
        !compilation.mir_diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
        return 1;
    }
    if (!compilation.internal_error.empty()) {
        std::cerr << "langc: internal error: " << compilation.internal_error << '\n';
        return 3;
    }
    const bool emit_file =
        options.emit == "llvm-ir" || options.emit == "asm" || options.emit == "machine-ir";
    if (!emit_file) {
        langc::frontend::Diagnostic entry;
        if (!has_eligible_main(compilation, entry, options.command)) {
            diagnostics.push_back(std::move(entry));
            print_diagnostics(compilation, diagnostics, options.json);
            return 1;
        }
    }
    if (!diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
    }
    const fs::path output = options.has_output ? fs::path(options.output)
                                               : fs::path(options.emit == "llvm-ir"      ? "a.ll"
                                                          : options.emit == "asm"        ? "a.s"
                                                          : options.emit == "machine-ir" ? "a.mir"
                                                                                         : "a.out");
    if (options.emit == "machine-ir" || options.emit == "asm") {
        if (options.backend != "native") {
            std::cerr << "langc: `--emit=" << options.emit << "` requires `--backend=native`\n";
            return 2;
        }
        try {
            const auto program = native_program(compilation, options.no_sched);
            langc::machine::verify(program);
            const std::string text = options.emit == "machine-ir"
                                         ? langc::machine::text(program)
                                         : langc::backend::emitAssembly(program, false);
            if (!write_file(output, text)) {
                std::cerr << "langc: could not write `" << output.string() << "`\n";
                return 4;
            }
        } catch (const langc::backend::Unsupported& error) {
            std::cerr << "langc: native backend: " << error.what() << '\n';
            return 2;
        } catch (const std::runtime_error& error) {
            std::cerr << "langc: native backend verification failed: " << error.what() << '\n';
            return 3;
        }
        return 0;
    }
    if (emit_file) {
        if (!write_file(output, langc::llvm_ir::emit(*compilation.ssa))) {
            std::cerr << "langc: could not write `" << output.string() << "`\n";
            return 4;
        }
        return 0;
    }
    const fs::path directory = make_temp_directory();
    if (directory.empty()) {
        std::cerr << "langc: could not create a temporary build directory\n";
        return 3;
    }
    const int status = build_executable(compilation, options.backend, output.string(), directory,
                                        options.no_sched);
    std::error_code error;
    fs::remove_all(directory, error);
    return status;
}

int run_command(const Options& options) {
    const Compilation compilation = compile_file(options.path, options.module_root, options);
    if (!compilation.frontend.io_error.empty()) {
        std::cerr << "langc: " << compilation.frontend.io_error << '\n';
        return 2;
    }
    std::vector<langc::frontend::Diagnostic> diagnostics = collect_diagnostics(compilation);
    if (compilation.frontend.hasErrors() || compilation.sema.hasErrors() ||
        !compilation.mir_diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
        return 1;
    }
    if (!compilation.internal_error.empty()) {
        std::cerr << "langc: internal error: " << compilation.internal_error << '\n';
        return 3;
    }
    langc::frontend::Diagnostic entry;
    if (!has_eligible_main(compilation, entry, options.command)) {
        diagnostics.push_back(std::move(entry));
        print_diagnostics(compilation, diagnostics, options.json);
        return 1;
    }
    if (!diagnostics.empty()) {
        print_diagnostics(compilation, diagnostics, options.json);
    }
    const fs::path directory = make_temp_directory();
    if (directory.empty()) {
        std::cerr << "langc: could not create a temporary build directory\n";
        return 3;
    }
    const fs::path executable = directory / "program";
    const int build_status = build_executable(compilation, options.backend, executable.string(),
                                              directory, options.no_sched);
    if (build_status != 0) {
        std::error_code error;
        fs::remove_all(directory, error);
        return build_status;
    }
    const int status = run_child(executable, options.timeout_seconds, options.json);
    std::error_code error;
    fs::remove_all(directory, error);
    return status;
}

bool parse_positive_seconds(const std::string_view text, long& value) {
    if (text.empty()) {
        return false;
    }
    long result = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        const int digit = character - '0';
        if (result > (std::numeric_limits<long>::max() - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    if (result <= 0) {
        return false;
    }
    value = result;
    return true;
}

int parse_options(const int argc, char* argv[], Options& options) {
    options.command = argv[1];
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (argument == "--help" || argument == "-h") {
            print_help();
            return 0;
        }
        if (argument == "-o") {
            if (options.command != "build") {
                std::cerr << "langc: `-o` is only valid for build\n";
                return 2;
            }
            if (index + 1 >= argc) {
                std::cerr << "langc: `-o` requires a path\n";
                return 2;
            }
            options.output = argv[++index];
            options.has_output = true;
            continue;
        }
        constexpr std::string_view module_root_prefix = "--module-root=";
        if (argument.substr(0, module_root_prefix.size()) == module_root_prefix) {
            if (options.command != "check" && options.command != "build" &&
                options.command != "run") {
                std::cerr << "langc: `--module-root` is only valid for check/build/run\n";
                return 2;
            }
            options.module_root = std::string(argument.substr(module_root_prefix.size()));
            if (options.module_root.empty()) {
                std::cerr << "langc: `--module-root` requires a directory\n";
                return 2;
            }
            continue;
        }
        if (argument == "--no-sched") {
            if (options.command != "build" && options.command != "run") {
                std::cerr << "langc: `--no-sched` is only valid for build/run\n";
                return 2;
            }
            options.no_sched = true;
            continue;
        }
        constexpr std::string_view diagnostic_prefix = "--diagnostic-format=";
        if (argument.substr(0, diagnostic_prefix.size()) == diagnostic_prefix) {
            const std::string_view format = argument.substr(diagnostic_prefix.size());
            if (format == "human") {
                options.json = false;
            } else if (format == "json") {
                options.json = true;
            } else {
                std::cerr << "langc: unsupported diagnostic format `" << format << "`\n";
                return 2;
            }
            continue;
        }
        constexpr std::string_view emit_prefix = "--emit=";
        if (argument.substr(0, emit_prefix.size()) == emit_prefix) {
            const std::string_view emit = argument.substr(emit_prefix.size());
            if (options.command != "build") {
                std::cerr << "langc: `--emit` is only valid for build\n";
                return 2;
            }
            if (emit != "exe" && emit != "llvm-ir" && emit != "asm" && emit != "machine-ir") {
                std::cerr << "langc: unsupported emit kind `" << emit << "`\n";
                return 2;
            }
            options.emit = std::string(emit);
            continue;
        }
        constexpr std::string_view backend_prefix = "--backend=";
        if (argument.substr(0, backend_prefix.size()) == backend_prefix) {
            const std::string_view backend = argument.substr(backend_prefix.size());
            if (options.command == "check" || (backend != "llvm" && backend != "native")) {
                std::cerr << "langc: unsupported backend `" << backend << "`\n";
                return 2;
            }
            options.backend = std::string(backend);
            continue;
        }
        constexpr std::string_view opt_prefix = "--opt=";
        if (argument.substr(0, opt_prefix.size()) == opt_prefix) {
            const std::string_view level = argument.substr(opt_prefix.size());
            if (level == "O0") {
                options.opt_level = langc::ssa::opt::Level::O0;
            } else if (level == "O1") {
                options.opt_level = langc::ssa::opt::Level::O1;
            } else if (level == "O2") {
                options.opt_level = langc::ssa::opt::Level::O2;
            } else {
                std::cerr << "langc: `--opt` must be O0, O1 or O2\n";
                return 2;
            }
            continue;
        }
        if (argument == "--dump-passes") {
            options.dump_passes = true;
            continue;
        }
        constexpr std::string_view timeout_prefix = "--timeout=";
        if (argument.substr(0, timeout_prefix.size()) == timeout_prefix) {
            if (options.command != "run") {
                std::cerr << "langc: `--timeout` is only valid for run\n";
                return 2;
            }
            if (!parse_positive_seconds(argument.substr(timeout_prefix.size()),
                                        options.timeout_seconds)) {
                std::cerr << "langc: timeout must be a positive integer number of seconds\n";
                return 2;
            }
            continue;
        }
        if (!argument.empty() && argument.front() == '-') {
            std::cerr << "langc: unknown option `" << argument << "`\n";
            return 2;
        }
        if (!options.path.empty()) {
            std::cerr << "langc: " << options.command << " accepts exactly one input file\n";
            return 2;
        }
        options.path = std::string(argument);
    }
    if (options.path.empty()) {
        std::cerr << "langc: " << options.command << " requires an input file\n";
        return 2;
    }
    return -1;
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
    if (argc < 2) {
        print_help();
        std::cerr << "langc: unknown or incomplete command\n";
        return 2;
    }
    const std::string_view command{argv[1]};
    if (command != "check" && command != "build" && command != "run") {
        print_help();
        std::cerr << "langc: unknown or incomplete command\n";
        return 2;
    }
    Options options;
    const int parse_status = parse_options(argc, argv, options);
    if (parse_status >= 0) {
        return parse_status;
    }
    if (options.backend == "llvm" && (options.emit == "asm" || options.emit == "machine-ir")) {
        std::cerr << "langc: `--emit=" << options.emit << "` requires `--backend=native`\n";
        return 2;
    }
    if (options.no_sched && options.backend != "native") {
        std::cerr << "langc: `--no-sched` requires `--backend=native`\n";
        return 2;
    }
    if (options.backend == "native" && options.emit == "llvm-ir") {
        std::cerr << "langc: `--emit=llvm-ir` requires `--backend=llvm`\n";
        return 2;
    }
    if (options.command == "check") {
        return check_command(options);
    }
    if (options.command == "build") {
        return build_command(options);
    }
    return run_command(options);
}
