#include "langc/analysis/closure.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

using langc::analysis::Capability;
using langc::analysis::CaptureMode;
using langc::analysis::CaptureUse;
using langc::analysis::ClosureCapture;
using langc::analysis::ClosureChecker;
using langc::analysis::ClosureEnvironment;
using langc::frontend::Span;
using langc::sema::Primitive;
using langc::sema::Type;

ClosureCapture capture(std::string name, bool copy = false, bool needs_drop = false,
                       bool mutable_capture = true, CaptureMode mode = CaptureMode::Move) {
    ClosureCapture field;
    field.name = std::move(name);
    field.type =
        copy ? Type::scalar(Primitive::I32) : Type::nominal("Tracked", std::vector<Type>{});
    field.copy = copy;
    field.needs_drop = needs_drop;
    field.mutable_capture = mutable_capture;
    field.mode = mode;
    field.span = Span{1, 2};
    return field;
}

ClosureEnvironment environment(std::vector<ClosureCapture> captures) {
    ClosureEnvironment env;
    env.name = "closure";
    env.region = 10;
    env.captures = std::move(captures);
    return env;
}

bool hasCode(const ClosureChecker& checker, const std::string& code) {
    for (const auto& diagnostic : checker.report().diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

void testNonCapturingIsFn() {
    ClosureChecker checker(environment({}));
    checker.call();
    checker.call();
    checker.dropEnvironment();
    assert(checker.report().diagnostics.empty());
    assert(checker.report().capability == Capability::Fn);
    assert(checker.report().calls == 2);
    assert(checker.report().drops.empty());
}

void testImplicitCaptureRejected() {
    ClosureChecker checker(environment({capture("x", false, false, true, CaptureMode::Implicit)}));
    assert(hasCode(checker, "E0408"));
    checker.use("x", CaptureUse::Read, Span{3, 4});
    assert(hasCode(checker, "E0408"));
    assert(checker.report().states[0].initialized);
}

void testMutableReferenceCaptureRejected() {
    ClosureCapture field = capture("r", false, false, true);
    field.mutable_reference = true;
    ClosureChecker checker(environment({field}));
    assert(hasCode(checker, "E0408"));
}

void testSharedReferenceLifetime() {
    ClosureCapture field = capture("r", false, false, false);
    field.shared_reference = true;
    field.referent_region = 5;
    ClosureChecker missing(environment({field}));
    assert(hasCode(missing, "E0408"));

    ClosureEnvironment env = environment({field});
    env.outlives.push_back({5, 10});
    ClosureChecker present(env);
    assert(present.report().diagnostics.empty());
}

void testFnMutationUpgradesToFnMut() {
    ClosureChecker checker(environment({capture("x", true, false, true)}));
    checker.use("x", CaptureUse::Read);
    assert(checker.report().capability == Capability::Fn);
    checker.use("x", CaptureUse::Mutate);
    assert(checker.report().capability == Capability::FnMut);
    checker.call();
    assert(checker.report().diagnostics.empty());
}

void testFnMutRequiresMutableBinding() {
    ClosureEnvironment env = environment({capture("x", true, false, true)});
    env.mutable_binding = false;
    ClosureChecker checker(env);
    checker.use("x", CaptureUse::Mutate);
    checker.call();
    assert(hasCode(checker, "E0408"));
}

void testFnOnceMultipleMovesAndReverseCleanup() {
    ClosureChecker checker(environment(
        {capture("a", false, true), capture("b", false, true), capture("c", false, true)}));
    checker.use("b", CaptureUse::MoveOut);
    checker.use("a", CaptureUse::MoveOut);
    assert(checker.report().capability == Capability::FnOnce);
    assert(checker.report().states[0].moved);
    assert(checker.report().states[1].moved);
    assert(!checker.report().states[2].moved);
    checker.call(Span{3, 4});
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 1);
    assert(checker.report().drops[0].capture == "c");
    assert(checker.report().drops[0].span.byte_start == 3);
}

void testFnOnceMovesTwoCapturesAndDropsResidualInReverse() {
    ClosureChecker checker(environment({capture("a", false, true), capture("b", false, true),
                                        capture("c", false, true), capture("d", false, true)}));
    checker.use("b", CaptureUse::MoveOut);
    checker.use("d", CaptureUse::MoveOut);
    assert(checker.report().capability == Capability::FnOnce);
    assert(checker.report().states[1].moved);
    assert(checker.report().states[3].moved);
    checker.call(Span{7, 8});
    assert(checker.report().drops.size() == 2);
    assert(checker.report().drops[0].capture == "c");
    assert(checker.report().drops[1].capture == "a");
}

void testMovedCaptureNotDroppedTwice() {
    ClosureChecker checker(environment({capture("a", false, true), capture("b", false, true)}));
    checker.use("b", CaptureUse::MoveOut);
    checker.dropEnvironment();
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 1);
    assert(checker.report().drops[0].capture == "a");
}

void testFnOnceCalledOnlyOnce() {
    ClosureChecker checker(environment({capture("a", false, true)}));
    checker.use("a", CaptureUse::MoveOut);
    checker.call();
    checker.call();
    assert(hasCode(checker, "E0402"));
}

void testUseAfterMove() {
    ClosureChecker checker(environment({capture("a", false, true)}));
    checker.use("a", CaptureUse::MoveOut);
    checker.use("a", CaptureUse::Read);
    assert(hasCode(checker, "E0402"));
}

void testCopyMoveDoesNotConsumeOrDowngrade() {
    ClosureChecker checker(environment({capture("a", true, false)}));
    checker.use("a", CaptureUse::MoveOut);
    assert(checker.report().capability == Capability::Fn);
    assert(!checker.report().states[0].moved);
    checker.call();
    checker.dropEnvironment();
    assert(checker.report().drops.empty());
}

void testDropRequiresNeedsDrop() {
    ClosureChecker checker(environment({capture("a", true, false), capture("b", false, false)}));
    checker.dropEnvironment();
    assert(checker.report().drops.empty());
}

void testDropReverseOrder() {
    ClosureChecker checker(environment(
        {capture("a", false, true), capture("b", false, true), capture("c", false, true)}));
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 3);
    assert(checker.report().drops[0].capture == "c");
    assert(checker.report().drops[1].capture == "b");
    assert(checker.report().drops[2].capture == "a");
}

void testMutateImmutableCaptureRejected() {
    ClosureChecker checker(environment({capture("a", true, false, false)}));
    checker.use("a", CaptureUse::Mutate);
    assert(hasCode(checker, "E0408"));
}

void testDerivedCopyAndDropFlags() {
    langc::sema::Program program;
    langc::sema::NominalType tracked;
    tracked.name = "Tracked";
    tracked.package_local = true;
    tracked.user_drop = true;
    program.types.push_back(tracked);
    langc::sema::GenericChecker types(program);
    ClosureCapture field = capture("a", true, false);
    field.type = Type::nominal("Tracked");
    ClosureChecker checker(environment({field}), &types);
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 1);
}

void testClosureTypeSatisfiesCapabilityBound() {
    langc::sema::Program program;
    langc::sema::GenericFunction call;
    call.name = "call";
    call.type_parameters = {"F"};
    call.parameter_bounds = {{"Fn"}};
    call.result = Type::scalar(Primitive::I32);
    program.functions.push_back(call);
    langc::sema::GenericChecker types(program);
    ClosureChecker checker(environment({}));
    assert(types.implementsTrait(checker.type(), "Fn"));
    assert(types.monomorphize("call", {checker.type()}).diagnostics.empty());
}

void testUseAfterDropRejected() {
    ClosureChecker checker(environment({capture("a", false, true)}));
    checker.dropEnvironment();
    checker.use("a", CaptureUse::Read);
    checker.use("a", CaptureUse::Mutate);
    checker.use("a", CaptureUse::MoveOut);
    assert(hasCode(checker, "E0402"));
    assert(checker.report().drops.size() == 1);
}

void testCopyCaptureUseAfterDropRejected() {
    ClosureChecker checker(environment({capture("a", true, false)}));
    checker.dropEnvironment();
    checker.use("a", CaptureUse::Read);
    assert(hasCode(checker, "E0402"));
    assert(checker.report().drops.empty());
}

void testCallAfterDropRejected() {
    ClosureChecker checker(environment({capture("a", false, true)}));
    checker.dropEnvironment();
    checker.call();
    assert(hasCode(checker, "E0402"));
    assert(checker.report().calls == 0);
    assert(checker.report().drops.size() == 1);

    ClosureChecker once(environment({capture("a", false, true), capture("b", false, true)}));
    once.use("a", CaptureUse::MoveOut);
    once.dropEnvironment();
    once.call();
    assert(hasCode(once, "E0402"));
    assert(!once.report().consumed);
    assert(once.report().calls == 0);
    assert(once.report().drops.size() == 1);
}

void testConsumedEnvironmentUseRejected() {
    ClosureChecker checker(environment({capture("a", false, true), capture("b", false, true)}));
    checker.use("a", CaptureUse::MoveOut);
    checker.call();
    checker.use("b", CaptureUse::Read);
    assert(hasCode(checker, "E0402"));
}

void testDuplicateCaptureRejected() {
    ClosureCapture first = capture("a", false, true);
    ClosureCapture second = capture("a", false, true);
    second.span = Span{3, 4};
    ClosureChecker checker(environment({first, second}));
    assert(hasCode(checker, "E0408"));
    assert(checker.report().states.size() == 1);
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 1);
}

void testCapturingClosureIsNotCopy() {
    langc::sema::GenericChecker types(langc::sema::Program{});
    ClosureChecker capturing_checker(environment({capture("a", false, true)}));
    const Type capturing = capturing_checker.type();
    assert(!types.isCopy(capturing));
    assert(types.needsDrop(capturing));

    ClosureChecker empty_checker(environment({}));
    const Type empty = empty_checker.type();
    assert(types.isCopy(empty));
    assert(!types.needsDrop(empty));
}

void testCallerDoesNotDropAfterFnOnceConsumption() {
    ClosureChecker checker(environment({capture("a", false, true), capture("b", false, true)}));
    checker.use("b", CaptureUse::MoveOut);
    checker.call();
    assert(checker.report().consumed);
    checker.dropEnvironment();
    assert(checker.report().drops.size() == 1);
    assert(checker.report().drops[0].capture == "a");
}

} // namespace

int main() {
    testNonCapturingIsFn();
    testImplicitCaptureRejected();
    testMutableReferenceCaptureRejected();
    testSharedReferenceLifetime();
    testFnMutationUpgradesToFnMut();
    testFnMutRequiresMutableBinding();
    testFnOnceMultipleMovesAndReverseCleanup();
    testFnOnceMovesTwoCapturesAndDropsResidualInReverse();
    testMovedCaptureNotDroppedTwice();
    testFnOnceCalledOnlyOnce();
    testUseAfterMove();
    testCopyMoveDoesNotConsumeOrDowngrade();
    testDropRequiresNeedsDrop();
    testDropReverseOrder();
    testMutateImmutableCaptureRejected();
    testDerivedCopyAndDropFlags();
    testClosureTypeSatisfiesCapabilityBound();
    testUseAfterDropRejected();
    testCopyCaptureUseAfterDropRejected();
    testCallAfterDropRejected();
    testConsumedEnvironmentUseRejected();
    testDuplicateCaptureRejected();
    testCapturingClosureIsNotCopy();
    testCallerDoesNotDropAfterFnOnceConsumption();
    std::printf("langc_closure_tests: 24 tests passed\n");
    return 0;
}
