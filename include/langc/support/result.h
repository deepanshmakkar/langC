#pragma once

#include "langc/support/error.h"

#include <type_traits>
#include <utility>
#include <variant>

namespace langc::support {

template <typename T> class Result final {
    static_assert(!std::is_void_v<T> && !std::is_reference_v<T>,
                  "Result<T> requires a non-void, non-reference value type");

  public:
    [[nodiscard]] static Result ok(T value) {
        return Result(std::in_place_index<0>, std::move(value));
    }

    [[nodiscard]] static Result err(Error error) {
        return Result(std::in_place_index<1>, std::move(error));
    }

    [[nodiscard]] bool has_value() const noexcept {
        return storage_.index() == 0;
    }

    explicit operator bool() const noexcept {
        return has_value();
    }

    [[nodiscard]] T& value() & {
        return std::get<0>(storage_);
    }

    [[nodiscard]] const T& value() const& {
        return std::get<0>(storage_);
    }

    [[nodiscard]] T&& value() && {
        return std::get<0>(std::move(storage_));
    }

    [[nodiscard]] Error& error() & {
        return std::get<1>(storage_);
    }

    [[nodiscard]] const Error& error() const& {
        return std::get<1>(storage_);
    }

  private:
    template <typename... Args>
    explicit Result(std::in_place_index_t<0> index, Args&&... args)
        : storage_(index, std::forward<Args>(args)...) {}

    template <typename... Args>
    explicit Result(std::in_place_index_t<1> index, Args&&... args)
        : storage_(index, std::forward<Args>(args)...) {}

    std::variant<T, Error> storage_;
};

template <> class Result<void> final {
  public:
    [[nodiscard]] static Result ok() {
        return Result(std::in_place_index<0>);
    }

    [[nodiscard]] static Result err(Error error) {
        return Result(std::in_place_index<1>, std::move(error));
    }

    [[nodiscard]] bool has_value() const noexcept {
        return storage_.index() == 0;
    }

    explicit operator bool() const noexcept {
        return has_value();
    }

    [[nodiscard]] Error& error() & {
        return std::get<1>(storage_);
    }

    [[nodiscard]] const Error& error() const& {
        return std::get<1>(storage_);
    }

  private:
    explicit Result(std::in_place_index_t<0> index) : storage_(index) {}

    explicit Result(std::in_place_index_t<1> index, Error error)
        : storage_(index, std::move(error)) {}

    std::variant<std::monostate, Error> storage_;
};

} // namespace langc::support
