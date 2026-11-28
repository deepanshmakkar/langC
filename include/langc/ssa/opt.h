#pragma once

#include "langc/ssa/ssa.h"

#include <cstddef>
#include <ostream>
#include <string>
#include <vector>

namespace langc::ssa::opt {

enum class Level : std::uint8_t { O0, O1, O2 };

// Conservative alias answer for two memory accesses of one verified function.
enum class Alias : std::uint8_t { NoAlias, MustAlias, MayAlias };

// Distinct slots never alias; accesses to one slot alias when their ranges overlap.
[[nodiscard]] Alias aliasOf(const SsaInst& left, const SsaInst& right);

// Declared contract of one pipeline stage (spec 03 §8).
struct PassContract {
    std::string name;
    std::string version;
    std::string preconditions;
    std::string postconditions;
    std::string preserved;
    std::string invalidates;
    std::string changes;
    std::string argument;
    std::string tests;
};

// Deterministic order documented in reports/m9/M9_IMPLEMENTATION.md.
[[nodiscard]] const std::vector<PassContract>& contracts();

struct PassStats {
    std::string name;
    std::string version;
    double milliseconds = 0.0;
    std::size_t instructions_before = 0;
    std::size_t instructions_after = 0;
    bool changed = false;
};

struct Options {
    Level level = Level::O0;
    bool verify_each_pass = true;
    bool dump_passes = false;
    std::ostream* dump = nullptr;
};

struct Report {
    std::vector<PassStats> passes;
    std::size_t instructions_before = 0;
    std::size_t instructions_after = 0;
    double milliseconds = 0.0;
};

// Runs the level's pipeline. Verifies after every stage when requested; a verifier
// failure is an internal compiler error (thrown as std::runtime_error).
Report optimize(SsaProgram& program, const Options& options = {});

// Deterministic textual IR used for before/after dumps and golden tests.
[[nodiscard]] std::string print(const SsaProgram& program);
[[nodiscard]] std::string print(const SsaFunction& function);

} // namespace langc::ssa::opt
