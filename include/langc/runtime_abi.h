#pragma once

#include <cstddef>
#include <cstdint>

extern "C" {

void* lang_alloc(std::size_t size, std::size_t align);
void* lang_realloc(void* ptr, std::size_t old_size, std::size_t new_size, std::size_t align);
void lang_dealloc(void* ptr, std::size_t size, std::size_t align);
std::int64_t lang_write_stdout(const std::uint8_t* data, std::size_t len);
std::int64_t lang_write_stderr(const std::uint8_t* data, std::size_t len);
std::intptr_t lang_file_open(const std::uint8_t* nul_terminated_path, std::uint32_t flags);
std::int64_t lang_file_read(std::intptr_t handle, std::uint8_t* dst, std::size_t len);
std::int64_t lang_file_write(std::intptr_t handle, const std::uint8_t* src, std::size_t len);
std::int32_t lang_file_close(std::intptr_t handle);
[[noreturn]] void lang_panic(const std::uint8_t* message, std::size_t message_len,
                             std::uint32_t source_id, std::uint32_t line, std::uint32_t column);

} // extern "C"
