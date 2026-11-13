#include "langc/support/error.h"
#include "langc/support/id.h"
#include "langc/support/result.h"

#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

int failures = 0;

void check(const bool condition, const std::string_view name) {
    if (condition) {
        std::cout << "PASS " << name << '\n';
    } else {
        std::cerr << "FAIL " << name << '\n';
        ++failures;
    }
}

struct SymbolTag;
struct TypeTag;
using SymbolId = langc::support::Id<SymbolTag>;
using TypeId = langc::support::Id<TypeTag>;
static_assert(!std::is_convertible_v<SymbolId, TypeId>);
static_assert(!std::is_convertible_v<TypeId, SymbolId>);
static_assert(!std::is_copy_constructible_v<langc::support::IdGenerator<SymbolId>>);
static_assert(!std::is_copy_assignable_v<langc::support::IdGenerator<SymbolId>>);
static_assert(!std::is_move_constructible_v<langc::support::IdGenerator<SymbolId>>);
static_assert(!std::is_move_assignable_v<langc::support::IdGenerator<SymbolId>>);

} // namespace

int main() {
    using langc::support::Error;
    using langc::support::ErrorKind;
    using langc::support::IdGenerator;
    using langc::support::Result;

    const SymbolId invalid_id;
    check(!invalid_id.valid(), "default ID is invalid");

    IdGenerator<SymbolId> symbol_ids;
    const auto symbol_0 = symbol_ids.next();
    const auto symbol_1 = symbol_ids.next();
    check(symbol_0.has_value() && symbol_0->value() == 0, "first generated ID is zero");
    check(symbol_1.has_value() && symbol_1->value() == 1, "IDs increase monotonically");
    check(symbol_0.has_value() && *symbol_0 != invalid_id, "generated ID differs from invalid ID");

    IdGenerator<TypeId> type_ids;
    const auto type_0 = type_ids.next();
    check(type_0.has_value() && type_0->value() == 0,
          "distinct ID domains have independent generators");

    auto success = Result<int>::ok(42);
    check(success.has_value() && success.value() == 42, "Result<T> success value");

    auto failure = Result<int>::err(Error{ErrorKind::internal, "invariant failed"});
    check(!failure.has_value(), "Result<T> error state");
    check(failure.error().kind == ErrorKind::internal, "typed error category retained");
    check(failure.error().message == "invariant failed", "error message retained");
    check(langc::support::to_string(ErrorKind::source) == "source", "error category name");
    check(langc::support::to_string(ErrorKind::internal) == "internal",
          "internal error category name");

    const Error source_error{ErrorKind::source, "unexpected token"};
    const Error internal_error{ErrorKind::internal, "SSA verifier invariant failed"};
    check(source_error.kind != internal_error.kind,
          "source errors are distinguished from internal compiler errors");

    auto unit_success = Result<void>::ok();
    check(unit_success.has_value(), "Result<void> success");

    auto unit_failure = Result<void>::err(Error{ErrorKind::toolchain, "linker failed"});
    check(!unit_failure.has_value(), "Result<void> error state");
    check(unit_failure.error().kind == ErrorKind::toolchain, "Result<void> typed error");

    std::cout << (failures == 0 ? "All support tests passed\n" : "Support tests failed\n");
    return failures == 0 ? 0 : 1;
}
