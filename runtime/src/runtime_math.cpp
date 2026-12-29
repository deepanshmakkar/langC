#include <cstdint>
#include <limits>

namespace {

[[noreturn]] void trap() {
    __builtin_trap();
}

} // namespace

extern "C" {

[[noreturn]] void langc_rt_trap() {
    __builtin_trap();
}

std::int32_t langc_rt_add_i32(const std::int32_t lhs, const std::int32_t rhs) {
    std::int32_t result = 0;
    if (__builtin_add_overflow(lhs, rhs, &result)) {
        trap();
    }
    return result;
}

std::int32_t langc_rt_sub_i32(const std::int32_t lhs, const std::int32_t rhs) {
    std::int32_t result = 0;
    if (__builtin_sub_overflow(lhs, rhs, &result)) {
        trap();
    }
    return result;
}

std::int32_t langc_rt_mul_i32(const std::int32_t lhs, const std::int32_t rhs) {
    std::int32_t result = 0;
    if (__builtin_mul_overflow(lhs, rhs, &result)) {
        trap();
    }
    return result;
}

std::int32_t langc_rt_div_i32(const std::int32_t lhs, const std::int32_t rhs) {
    if (rhs == 0 || (lhs == std::numeric_limits<std::int32_t>::min() && rhs == -1)) {
        trap();
    }
    return lhs / rhs;
}

std::int32_t langc_rt_rem_i32(const std::int32_t lhs, const std::int32_t rhs) {
    if (rhs == 0 || (lhs == std::numeric_limits<std::int32_t>::min() && rhs == -1)) {
        trap();
    }
    return lhs % rhs;
}

std::int32_t langc_rt_neg_i32(const std::int32_t value) {
    if (value == std::numeric_limits<std::int32_t>::min()) {
        trap();
    }
    return -value;
}

} // extern "C"
