#include "langc/analysis/closure.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <set>
#include <utility>

namespace langc::analysis {
namespace {

constexpr std::size_t kNoIndex = std::numeric_limits<std::size_t>::max();

} // namespace

ClosureChecker::ClosureChecker(ClosureEnvironment environment, const sema::GenericChecker* types)
    : environment_(std::move(environment)) {
    std::set<std::string> names;
    std::vector<ClosureCapture> unique;
    unique.reserve(environment_.captures.size());
    for (ClosureCapture capture : environment_.captures) {
        if (!names.insert(capture.name).second) {
            diagnose("E0408", capture.span, "duplicate capture `" + capture.name + "`");
            continue;
        }
        unique.push_back(std::move(capture));
    }
    environment_.captures = std::move(unique);
    report_.states.reserve(environment_.captures.size());
    for (ClosureCapture& capture : environment_.captures) {
        capture.copy = types != nullptr ? types->isCopy(capture.type) : capture.copy;
        capture.needs_drop = types != nullptr ? types->needsDrop(capture.type) : capture.needs_drop;
        report_.states.push_back({true, false, capture.needs_drop});
        if (capture.mode == CaptureMode::Implicit) {
            diagnose("E0408", capture.span,
                     "implicit capture of `" + capture.name + "` requires an explicit `move`");
        }
        if (capture.mutable_reference) {
            diagnose("E0408", capture.span,
                     "capturing a mutable reference `" + capture.name + "` is not permitted");
        }
        if (capture.shared_reference && !outlives(capture.referent_region, environment_.region)) {
            diagnose("E0408", capture.span,
                     "captured reference `" + capture.name +
                         "` does not outlive the closure environment");
        }
    }
}

std::size_t ClosureChecker::indexOf(const std::string& name) const {
    for (std::size_t i = 0; i < environment_.captures.size(); ++i) {
        if (environment_.captures[i].name == name) {
            return i;
        }
    }
    return kNoIndex;
}

bool ClosureChecker::outlives(std::uint32_t shorter, std::uint32_t longer) const {
    if (shorter == longer) {
        return true;
    }
    std::set<std::uint32_t> visited{shorter};
    std::vector<std::uint32_t> worklist{shorter};
    while (!worklist.empty()) {
        const std::uint32_t current = worklist.back();
        worklist.pop_back();
        for (const CaptureOutlives& edge : environment_.outlives) {
            if (edge.shorter != current) {
                continue;
            }
            if (edge.longer == longer) {
                return true;
            }
            if (visited.insert(edge.longer).second) {
                worklist.push_back(edge.longer);
            }
        }
    }
    return false;
}

void ClosureChecker::diagnose(std::string code, frontend::Span span, std::string message) {
    const auto duplicate = std::find_if(report_.diagnostics.begin(), report_.diagnostics.end(),
                                        [&](const ClosureDiagnostic& diagnostic) {
                                            return diagnostic.code == code &&
                                                   diagnostic.span.byte_start == span.byte_start &&
                                                   diagnostic.span.byte_end == span.byte_end &&
                                                   diagnostic.message == message;
                                        });
    if (duplicate == report_.diagnostics.end()) {
        report_.diagnostics.push_back({std::move(code), span, std::move(message)});
    }
}

void ClosureChecker::use(const std::string& capture, CaptureUse use_kind, frontend::Span span) {
    const std::size_t index = indexOf(capture);
    if (index == kNoIndex) {
        diagnose("E0408", span, "unknown closure capture `" + capture + "`");
        return;
    }
    const ClosureCapture& field = environment_.captures[index];
    CaptureState& state = report_.states[index];
    if (dropped_) {
        diagnose("E0402", span,
                 "capture `" + capture + "` was used after the environment was dropped");
        return;
    }
    if (report_.consumed) {
        diagnose("E0402", span,
                 "capture `" + capture + "` was used after the environment was consumed");
        return;
    }
    if (state.moved) {
        diagnose("E0402", span, "capture `" + capture + "` was already moved out");
        return;
    }
    if (!state.initialized) {
        diagnose("E0402", span, "capture `" + capture + "` was used after drop");
        return;
    }
    if (field.mode == CaptureMode::Implicit) {
        diagnose("E0408", span,
                 "implicit capture of `" + capture + "` requires an explicit `move`");
        return;
    }
    if (field.mutable_reference) {
        diagnose("E0408", span, "capturing a mutable reference is not permitted");
        return;
    }
    if (field.shared_reference && !outlives(field.referent_region, environment_.region)) {
        diagnose("E0408", span,
                 "captured reference `" + capture + "` does not outlive the closure environment");
        return;
    }

    switch (use_kind) {
    case CaptureUse::Read:
        break;
    case CaptureUse::Mutate:
        if (!field.mutable_capture) {
            diagnose("E0408", span, "capture `" + capture + "` is not a mutable variable");
            return;
        }
        if (report_.capability == Capability::Fn) {
            report_.capability = Capability::FnMut;
        }
        break;
    case CaptureUse::MoveOut:
        if (field.copy) {
            break;
        }
        state.initialized = false;
        state.moved = true;
        report_.capability = Capability::FnOnce;
        break;
    }
}

void ClosureChecker::call(frontend::Span span) {
    if (dropped_) {
        diagnose("E0402", span, "closure environment has already been dropped");
        return;
    }
    if (report_.consumed) {
        diagnose("E0402", span, "closure environment was already consumed");
        return;
    }
    if (report_.capability == Capability::FnOnce && report_.calls > 0) {
        diagnose("E0402", span, "an `FnOnce` closure can be called only once");
        return;
    }
    if (report_.capability == Capability::FnMut && !environment_.mutable_binding) {
        diagnose("E0408", span, "calling an `FnMut` closure requires a mutable binding");
        return;
    }
    if (report_.capability == Capability::FnOnce) {
        dropResidual(span);
        report_.consumed = true;
    }
    ++report_.calls;
}

void ClosureChecker::dropResidual(frontend::Span span) {
    for (std::size_t i = environment_.captures.size(); i > 0; --i) {
        const std::size_t index = i - 1;
        CaptureState& state = report_.states[index];
        if (!state.initialized || state.moved || !state.needs_drop) {
            continue;
        }
        report_.drops.push_back(
            {environment_.captures[index].name, span.byte_start == 0 && span.byte_end == 0
                                                    ? environment_.captures[index].span
                                                    : span});
        state.initialized = false;
    }
}

void ClosureChecker::dropEnvironment(frontend::Span span) {
    dropped_ = true;
    if (report_.consumed) {
        return;
    }
    for (std::size_t i = environment_.captures.size(); i > 0; --i) {
        const std::size_t index = i - 1;
        CaptureState& state = report_.states[index];
        if (!state.initialized || state.moved || !state.needs_drop) {
            continue;
        }
        report_.drops.push_back(
            {environment_.captures[index].name, span.byte_start == 0 && span.byte_end == 0
                                                    ? environment_.captures[index].span
                                                    : span});
        state.initialized = false;
    }
}

} // namespace langc::analysis
