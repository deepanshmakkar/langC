#pragma once

#include <compare>
#include <cstdint>
#include <limits>
#include <optional>

namespace langc::support {

template <typename Tag> class Id final {
  public:
    using value_type = std::uint32_t;
    static constexpr value_type invalid_value = std::numeric_limits<value_type>::max();

    constexpr Id() noexcept = default;

    [[nodiscard]] static constexpr Id from_raw(const value_type value) noexcept {
        return Id(value);
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
        return value_ != invalid_value;
    }

    [[nodiscard]] constexpr value_type value() const noexcept {
        return value_;
    }

    friend constexpr bool operator==(Id, Id) noexcept = default;
    friend constexpr auto operator<=>(Id, Id) noexcept = default;

  private:
    explicit constexpr Id(const value_type value) noexcept : value_(value) {}
    value_type value_ = invalid_value;
};

// Assign IDs in deterministic traversal order within one compiler context.
// The reserved invalid value is never issued; exhaustion is reported explicitly.
template <typename IdType> class IdGenerator final {
  public:
    IdGenerator() = default;
    IdGenerator(const IdGenerator&) = delete;
    IdGenerator& operator=(const IdGenerator&) = delete;
    IdGenerator(IdGenerator&&) = delete;
    IdGenerator& operator=(IdGenerator&&) = delete;

    [[nodiscard]] std::optional<IdType> next() noexcept {
        if (next_value_ == IdType::invalid_value) {
            return std::nullopt;
        }
        return IdType::from_raw(next_value_++);
    }

  private:
    typename IdType::value_type next_value_ = 0;
};

} // namespace langc::support
