#pragma once

#include "langc/frontend/source.h"
#include "langc/sema/generics.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace langc::analysis {

enum class CaptureMode : std::uint8_t { Move, Implicit };
enum class CaptureUse : std::uint8_t { Read, Mutate, MoveOut };
enum class Capability : std::uint8_t { Fn, FnMut, FnOnce };

struct ClosureCapture {
    std::string name;
    sema::Type type;
    CaptureMode mode = CaptureMode::Move;
    bool copy = false;
    bool needs_drop = false;
    bool mutable_capture = false;
    bool shared_reference = false;
    bool mutable_reference = false;
    std::uint32_t referent_region = sema::kNoTypeId;
    frontend::Span span;
};

struct CaptureOutlives {
    std::uint32_t shorter = sema::kNoTypeId;
    std::uint32_t longer = sema::kNoTypeId;
};

struct ClosureEnvironment {
    std::string name;
    std::uint32_t region = 0;
    bool mutable_binding = true;
    std::vector<ClosureCapture> captures;
    std::vector<CaptureOutlives> outlives;
};

struct CaptureState {
    bool initialized = true;
    bool moved = false;
    bool needs_drop = false;
};

struct ClosureDiagnostic {
    std::string code;
    frontend::Span span;
    std::string message;
};

struct CaptureDrop {
    std::string capture;
    frontend::Span span;
};

struct ClosureReport {
    std::vector<ClosureDiagnostic> diagnostics;
    std::vector<CaptureState> states;
    std::vector<CaptureDrop> drops;
    Capability capability = Capability::Fn;
    bool consumed = false;
    std::size_t calls = 0;
};

// M7 explicit move-closure environment analysis. The environment owns one
// initialized/moved state and one logical drop flag per capture field.
class ClosureChecker {
  public:
    explicit ClosureChecker(ClosureEnvironment environment,
                            const sema::GenericChecker* types = nullptr);

    void use(const std::string& capture, CaptureUse use, frontend::Span span = {});
    void call(frontend::Span span = {});
    void dropEnvironment(frontend::Span span = {});

    [[nodiscard]] const ClosureReport& report() const noexcept {
        return report_;
    }
    [[nodiscard]] sema::Type type() const {
        const bool captures = !environment_.captures.empty();
        const bool needs_drop =
            std::any_of(environment_.captures.begin(), environment_.captures.end(),
                        [](const ClosureCapture& capture) { return capture.needs_drop; });
        switch (report_.capability) {
        case Capability::Fn:
            return sema::Type::closure(sema::CallableCapability::Fn, captures, needs_drop);
        case Capability::FnMut:
            return sema::Type::closure(sema::CallableCapability::FnMut, captures, needs_drop);
        case Capability::FnOnce:
            return sema::Type::closure(sema::CallableCapability::FnOnce, captures, needs_drop);
        }
        return sema::Type::closure(sema::CallableCapability::None, captures, needs_drop);
    }

  private:
    ClosureEnvironment environment_;
    ClosureReport report_;
    bool dropped_ = false;

    [[nodiscard]] std::size_t indexOf(const std::string& name) const;
    [[nodiscard]] bool outlives(std::uint32_t shorter, std::uint32_t longer) const;
    void dropResidual(frontend::Span span);
    void diagnose(std::string code, frontend::Span span, std::string message);
};

} // namespace langc::analysis
