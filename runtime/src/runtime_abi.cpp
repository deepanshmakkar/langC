#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <new>
#include <unistd.h>
#include <unordered_map>

namespace {

constexpr std::uint32_t kRead = 1U;
constexpr std::uint32_t kWrite = 2U;
constexpr std::uint32_t kCreate = 4U;
constexpr std::uint32_t kTruncate = 8U;
constexpr std::uint32_t kKnownFlags = kRead | kWrite | kCreate | kTruncate;

bool validAlignment(const std::size_t alignment) noexcept {
    return alignment != 0 && alignment <= 8 && (alignment & (alignment - 1U)) == 0;
}

[[noreturn]] void contractFailure() noexcept {
    std::abort();
}

void* allocate(const std::size_t size, const std::size_t alignment) noexcept {
    if (alignment <= alignof(std::max_align_t)) {
        return ::operator new(size, std::nothrow);
    }
    return ::operator new(size, std::align_val_t{alignment}, std::nothrow);
}

void release(void* pointer, const std::size_t alignment) noexcept {
    if (alignment <= alignof(std::max_align_t)) {
        ::operator delete(pointer);
        return;
    }
    ::operator delete(pointer, std::align_val_t{alignment});
}

struct Allocation {
    std::size_t size;
    std::size_t alignment;
};

#ifndef NDEBUG
std::mutex allocation_mutex;
std::unordered_map<void*, Allocation> allocations;

void remember(void* pointer, const std::size_t size, const std::size_t alignment) {
    std::lock_guard lock(allocation_mutex);
    allocations.emplace(pointer, Allocation{size, alignment});
}

void checkAllocation(void* pointer, const std::size_t size, const std::size_t alignment) {
    if (pointer == nullptr) {
        return;
    }
    std::lock_guard lock(allocation_mutex);
    const auto found = allocations.find(pointer);
    if (found == allocations.end() || found->second.size != size ||
        found->second.alignment != alignment) {
        contractFailure();
    }
}

void forget(void* pointer) noexcept {
    std::lock_guard lock(allocation_mutex);
    allocations.erase(pointer);
}
#else
void remember(void*, std::size_t, std::size_t) noexcept {}
void checkAllocation(void*, std::size_t, std::size_t) noexcept {}
void forget(void*) noexcept {}
#endif

std::int64_t negativeErrno() noexcept {
    return -static_cast<std::int64_t>(errno);
}

} // namespace

extern "C" {

void* lang_alloc(std::size_t size, std::size_t align) {
    if (!validAlignment(align) ||
        size > std::numeric_limits<std::size_t>::max() - (align - 1U)) {
        contractFailure();
    }
    if (size == 0) {
        return nullptr;
    }
    void* pointer = allocate(size, align);
    if (pointer != nullptr) {
        remember(pointer, size, align);
    }
    return pointer;
}

void* lang_realloc(void* ptr, std::size_t old_size, std::size_t new_size, std::size_t align) {
    if (!validAlignment(align) ||
        new_size > std::numeric_limits<std::size_t>::max() - (align - 1U) ||
        (ptr == nullptr && old_size != 0)) {
        contractFailure();
    }
    checkAllocation(ptr, old_size, align);
    if (new_size == 0) {
        if (ptr != nullptr) {
            forget(ptr);
            release(ptr, align);
        }
        return nullptr;
    }
    if (ptr == nullptr) {
        return lang_alloc(new_size, align);
    }
    void* replacement = allocate(new_size, align);
    if (replacement == nullptr) {
        return nullptr;
    }
    std::memcpy(replacement, ptr, std::min(old_size, new_size));
    forget(ptr);
    release(ptr, align);
    remember(replacement, new_size, align);
    return replacement;
}

void lang_dealloc(void* ptr, std::size_t size, std::size_t align) {
    if (!validAlignment(align)) {
        contractFailure();
    }
    if (ptr == nullptr) {
        return;
    }
    checkAllocation(ptr, size, align);
    forget(ptr);
    release(ptr, align);
}

std::int64_t lang_write_stdout(const std::uint8_t* data, std::size_t len) {
    std::size_t written = 0;
    while (written < len) {
        const auto count = ::write(STDOUT_FILENO, data + written, len - written);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return negativeErrno();
        }
        if (count == 0) {
            return -static_cast<std::int64_t>(EIO);
        }
        written += static_cast<std::size_t>(count);
    }
    return static_cast<std::int64_t>(written);
}

std::int64_t lang_write_stderr(const std::uint8_t* data, std::size_t len) {
    std::size_t written = 0;
    while (written < len) {
        const auto count = ::write(STDERR_FILENO, data + written, len - written);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return negativeErrno();
        }
        if (count == 0) {
            return -static_cast<std::int64_t>(EIO);
        }
        written += static_cast<std::size_t>(count);
    }
    return static_cast<std::int64_t>(written);
}

std::intptr_t lang_file_open(const std::uint8_t* nul_terminated_path, std::uint32_t flags) {
    if (nul_terminated_path == nullptr || (flags & ~kKnownFlags) != 0 ||
        (flags & (kRead | kWrite)) == 0 ||
        ((flags & (kCreate | kTruncate)) != 0 && (flags & kWrite) == 0)) {
        return -static_cast<std::intptr_t>(EINVAL);
    }
    int open_flags = O_CLOEXEC;
    const bool read = (flags & kRead) != 0;
    const bool write = (flags & kWrite) != 0;
    open_flags |= write ? (read ? O_RDWR : O_WRONLY) : O_RDONLY;
    if ((flags & kCreate) != 0) {
        open_flags |= O_CREAT;
    }
    if ((flags & kTruncate) != 0) {
        open_flags |= O_TRUNC;
    }
    const int descriptor = ::open(reinterpret_cast<const char*>(nul_terminated_path), open_flags,
                                  0666);
    return descriptor < 0 ? -static_cast<std::intptr_t>(errno)
                          : static_cast<std::intptr_t>(descriptor);
}

std::int64_t lang_file_read(std::intptr_t handle, std::uint8_t* dst, std::size_t len) {
    if (handle < 0 || handle > std::numeric_limits<int>::max() ||
        (len != 0 && dst == nullptr)) {
        return -static_cast<std::int64_t>(EINVAL);
    }
    const auto count = ::read(static_cast<int>(handle), dst, len);
    return count < 0 ? negativeErrno() : static_cast<std::int64_t>(count);
}

std::int64_t lang_file_write(std::intptr_t handle, const std::uint8_t* src, std::size_t len) {
    if (handle < 0 || handle > std::numeric_limits<int>::max() ||
        (len != 0 && src == nullptr)) {
        return -static_cast<std::int64_t>(EINVAL);
    }
    const auto count = ::write(static_cast<int>(handle), src, len);
    return count < 0 ? negativeErrno() : static_cast<std::int64_t>(count);
}

std::int32_t lang_file_close(std::intptr_t handle) {
    if (handle < 0 || handle > std::numeric_limits<int>::max()) {
        return -EINVAL;
    }
    return ::close(static_cast<int>(handle)) < 0 ? -errno : 0;
}

[[noreturn]] void lang_panic(const std::uint8_t* message, std::size_t message_len,
                             std::uint32_t source_id, std::uint32_t line,
                             std::uint32_t column) {
    char location[96]{};
    const int length = std::snprintf(location, sizeof(location),
                                     "langc panic at %u:%u:%u: ", source_id, line, column);
    if (length > 0) {
        (void)lang_write_stderr(reinterpret_cast<const std::uint8_t*>(location),
                                std::min(static_cast<std::size_t>(length), sizeof(location) - 1U));
    }
    if (message_len != 0) {
        if (message == nullptr) {
            contractFailure();
        }
        (void)lang_write_stderr(message, message_len);
    }
    constexpr std::uint8_t newline[] = {'\n'};
    (void)lang_write_stderr(newline, sizeof(newline));
    std::abort();
}

} // extern "C"
