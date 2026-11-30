#include "langc/runtime_abi.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "runtime ABI check failed at line %d: %s\n", __LINE__,          \
                         #condition);                                                              \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

template <typename Function> bool aborts(Function function) {
    const pid_t child = ::fork();
    if (child < 0) {
        return false;
    }
    if (child == 0) {
        function();
        _exit(0);
    }
    int status = 0;
    return ::waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
           WTERMSIG(status) == SIGABRT;
}

int allocationTests() {
    CHECK(lang_alloc(0, 1) == nullptr);
    CHECK(aborts([] { (void)lang_alloc(8, 3); }));
    auto* bytes = static_cast<std::uint8_t*>(lang_alloc(36, 1));
    CHECK(bytes != nullptr);
    std::memset(bytes, 0x5a, 36);
    auto* grown = static_cast<std::uint8_t*>(lang_realloc(bytes, 36, 64, 1));
    CHECK(grown != nullptr);
    for (std::size_t index = 0; index < 36; ++index) {
        CHECK(grown[index] == 0x5a);
    }
    auto* aligned = static_cast<std::uint8_t*>(lang_alloc(8, 8));
    CHECK(aligned != nullptr && reinterpret_cast<std::uintptr_t>(aligned) % 8 == 0);
    CHECK(lang_realloc(grown, 64, 0, 1) == nullptr);
    lang_dealloc(aligned, 8, 8);
    lang_dealloc(nullptr, 0, 8);
#ifndef NDEBUG
    auto* tracked = static_cast<std::uint8_t*>(lang_alloc(16, 4));
    CHECK(tracked != nullptr);
    CHECK(aborts([tracked] { lang_dealloc(tracked, 15, 4); }));
    lang_dealloc(tracked, 16, 4);
#endif
    return 0;
}

int outputTests() {
    int descriptors[2]{};
    CHECK(::pipe(descriptors) == 0);
    const int saved = ::dup(STDOUT_FILENO);
    CHECK(saved >= 0 && ::dup2(descriptors[1], STDOUT_FILENO) >= 0);
    ::close(descriptors[1]);
    constexpr std::uint8_t message[] = {'r', 'u', 'n', 't', 'i', 'm', 'e'};
    const std::int64_t written = lang_write_stdout(message, sizeof(message));
    constexpr std::uint8_t error_message[] = {'e', 'r', 'r', 'o', 'r'};
    CHECK(lang_write_stderr(error_message, sizeof(error_message)) ==
          static_cast<std::int64_t>(sizeof(error_message)));
    ::dup2(saved, STDOUT_FILENO);
    ::close(saved);
    CHECK(written == static_cast<std::int64_t>(sizeof(message)));
    char received[sizeof(message)]{};
    CHECK(::read(descriptors[0], received, sizeof(received)) ==
          static_cast<ssize_t>(sizeof(received)));
    ::close(descriptors[0]);
    CHECK(std::memcmp(received, message, sizeof(message)) == 0);
    constexpr std::uint8_t panic_message[] = {'p', 'a', 'n', 'i', 'c'};
    int panic_descriptors[2]{};
    CHECK(::pipe(panic_descriptors) == 0);
    const int saved_error = ::dup(STDERR_FILENO);
    CHECK(saved_error >= 0 && ::dup2(panic_descriptors[1], STDERR_FILENO) >= 0);
    ::close(panic_descriptors[1]);
    CHECK(aborts([panic_message] {
        lang_panic(panic_message, sizeof(panic_message), 7, 11, 13);
    }));
    ::dup2(saved_error, STDERR_FILENO);
    ::close(saved_error);
    char panic_output[128]{};
    const auto length = ::read(panic_descriptors[0], panic_output, sizeof(panic_output) - 1U);
    CHECK(length > 0);
    ::close(panic_descriptors[0]);
    CHECK(std::string(panic_output).find("langc panic at 7:11:13: panic\n") != std::string::npos);
    return 0;
}

int fileTests() {
    std::filesystem::create_directories(".tmp");
    CHECK(std::filesystem::is_directory(".tmp"));
    const std::string path = ".tmp/runtime-abi-" + std::to_string(::getpid()) + ".txt";
    const auto* path_bytes = reinterpret_cast<const std::uint8_t*>(path.c_str());
    constexpr std::uint8_t content[] = {'a', 'b', 'c'};
    const auto writer = lang_file_open(path_bytes, 1U << 2U | 1U << 3U | 1U << 1U);
    CHECK(writer >= 0);
    CHECK(lang_file_write(writer, content, sizeof(content)) ==
          static_cast<std::int64_t>(sizeof(content)));
    CHECK(lang_file_close(writer) == 0);
    const auto reader = lang_file_open(path_bytes, 1U);
    CHECK(reader >= 0);
    std::uint8_t buffer[4]{};
    CHECK(lang_file_read(reader, buffer, sizeof(buffer)) ==
          static_cast<std::int64_t>(sizeof(content)));
    CHECK(std::memcmp(buffer, content, sizeof(content)) == 0);
    CHECK(lang_file_read(reader, buffer, sizeof(buffer)) == 0);
    CHECK(lang_file_close(reader) == 0);
    CHECK(::remove(path.c_str()) == 0);
    CHECK(lang_file_open(path_bytes, 0) == -EINVAL);
    CHECK(lang_file_open(path_bytes, 1U << 2U) == -EINVAL);
    const auto read_write = lang_file_open(path_bytes, 3U | 1U << 2U);
    CHECK(read_write >= 0);
    CHECK(lang_file_write(read_write, content, sizeof(content)) ==
          static_cast<std::int64_t>(sizeof(content)));
    std::uint8_t read_back[sizeof(content)]{};
    CHECK(lang_file_read(read_write, read_back, sizeof(read_back)) == 0);
    CHECK(lang_file_close(read_write) == 0);
    const auto verify = lang_file_open(path_bytes, 1U);
    CHECK(verify >= 0);
    CHECK(lang_file_read(verify, read_back, sizeof(read_back)) ==
          static_cast<std::int64_t>(sizeof(content)));
    CHECK(std::memcmp(read_back, content, sizeof(content)) == 0);
    CHECK(lang_file_close(verify) == 0);
    CHECK(::remove(path.c_str()) == 0);
    CHECK(lang_file_open(path_bytes, 1U) == -ENOENT);
    return 0;
}

} // namespace

int main() {
    if (allocationTests() != 0 || outputTests() != 0 || fileTests() != 0) {
        return 1;
    }
    std::puts("runtime ABI tests passed");
    return 0;
}
