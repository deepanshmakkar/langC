#pragma once

#include <cstddef>
#include <cstdint>

namespace langc::frontend {

inline constexpr std::uint32_t kMaxSourceBytes = 16U * 1024U * 1024U;
inline constexpr std::uint32_t kMaxTokens = 1'000'000U;
inline constexpr std::size_t kMaxDiagnostics = 100U;
inline constexpr int kMaxParserNesting = 512;

} // namespace langc::frontend
