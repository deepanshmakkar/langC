#include "langc/sema/generics.h"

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

using langc::sema::GenericChecker;
using langc::sema::GenericDiagnostic;
using langc::sema::InherentImpl;
using langc::sema::MethodSignature;
using langc::sema::NominalType;
using langc::sema::Primitive;
using langc::sema::Program;
using langc::sema::ReceiverKind;
using langc::sema::TraitDecl;
using langc::sema::TraitImpl;
using langc::sema::Type;

Type i32() {
    return Type::scalar(Primitive::I32);
}
Type boolean() {
    return Type::scalar(Primitive::Bool);
}
Type parameter(const std::string& name) {
    return Type::parameter(name);
}
Type vec(Type element) {
    return Type::nominal("Vec", {std::move(element)});
}

void addVec(Program& program, bool element_copy = true) {
    NominalType type;
    type.name = "Vec";
    type.type_parameters = {"T"};
    type.fields.push_back({"data", parameter("T")});
    (void)element_copy;
    program.types.push_back(std::move(type));
}

TraitDecl displayTrait(bool local = true) {
    TraitDecl trait;
    trait.name = "Display";
    trait.package_local = local;
    MethodSignature method;
    method.name = "show";
    method.receiver = ReceiverKind::Shared;
    method.result = i32();
    trait.methods.push_back(method);
    return trait;
}

MethodSignature displayMethod(bool mutable_receiver = false) {
    MethodSignature method;
    method.name = "show";
    method.receiver = mutable_receiver ? ReceiverKind::Mutable : ReceiverKind::Shared;
    method.result = i32();
    return method;
}

TraitImpl displayImpl(Type self, std::vector<std::string> parameters = {}) {
    TraitImpl impl;
    impl.trait_name = "Display";
    impl.self_type = std::move(self);
    impl.type_parameters = std::move(parameters);
    impl.methods.push_back(displayMethod());
    return impl;
}

bool hasCode(const std::vector<GenericDiagnostic>& diagnostics, const std::string& code) {
    for (const GenericDiagnostic& diagnostic : diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

void testPositiveGenericMonomorphization() {
    Program program;
    addVec(program);
    langc::sema::GenericFunction identity;
    identity.name = "identity";
    identity.type_parameters = {"T"};
    identity.parameters = {parameter("T")};
    identity.result = parameter("T");
    program.functions.push_back(identity);

    GenericChecker checker(program);
    const auto result = checker.monomorphize("identity", {vec(i32())});
    assert(result.diagnostics.empty());
    assert(result.instances.size() == 1);
    assert(result.instances[0].parameters[0] == vec(i32()));
    assert(result.instances[0].result == vec(i32()));
}

void testWrongTypeArgumentCount() {
    Program program;
    addVec(program);
    langc::sema::GenericFunction identity;
    identity.name = "identity";
    identity.type_parameters = {"T"};
    identity.parameters = {parameter("T")};
    identity.result = parameter("T");
    program.functions.push_back(identity);
    GenericChecker checker(program);
    assert(hasCode(checker.monomorphize("identity", {}).diagnostics, "E0302"));
    assert(hasCode(checker.monomorphize("missing", {}).diagnostics, "E0302"));
}

void testBoundsAndImplementations() {
    Program program;
    program.traits.push_back(displayTrait());
    program.trait_impls.push_back(displayImpl(i32()));
    langc::sema::GenericFunction render;
    render.name = "render";
    render.type_parameters = {"T"};
    render.parameter_bounds = {{"Display"}};
    render.parameters = {parameter("T")};
    render.result = i32();
    program.functions.push_back(render);
    GenericChecker checker(program);
    assert(checker.monomorphize("render", {i32()}).diagnostics.empty());
    assert(hasCode(checker.monomorphize("render", {boolean()}).diagnostics, "E0304"));
}

void testOverlappingAndDisjointImplementations() {
    Program program;
    program.traits.push_back(displayTrait());
    program.trait_impls.push_back(displayImpl(i32()));
    GenericChecker checker(program);
    assert(checker.check().empty());

    Program overlap;
    overlap.types.push_back(NominalType{"Vec", {"T"}, {}, {}, false, true, false});
    overlap.traits.push_back(displayTrait());
    overlap.trait_impls.push_back(displayImpl(i32()));
    overlap.trait_impls.push_back(displayImpl(parameter("T"), {"T"}));
    assert(hasCode(GenericChecker(overlap).check(), "E0304"));
}

void testOrphanRule() {
    Program program;
    program.traits.push_back(displayTrait(false));
    program.types.push_back(NominalType{"Foreign", {}, {}, {}, false, false, false});
    program.trait_impls.push_back(displayImpl(Type::nominal("Foreign")));
    assert(hasCode(GenericChecker(program).check(), "E0304"));

    Program local_type;
    local_type.traits.push_back(displayTrait(false));
    local_type.types.push_back(NominalType{"Local", {}, {}, {}, false, true, false});
    local_type.trait_impls.push_back(displayImpl(Type::nominal("Local")));
    assert(GenericChecker(local_type).check().empty());

    Program local_reference = local_type;
    local_reference.trait_impls = {displayImpl(Type::reference(Type::nominal("Local"), false))};
    assert(GenericChecker(local_reference).check().empty());

    Program foreign_reference = program;
    foreign_reference.types.push_back(NominalType{"Foreign", {}, {}, {}, false, false, false});
    foreign_reference.trait_impls = {displayImpl(Type::reference(Type::nominal("Foreign"), false))};
    assert(hasCode(GenericChecker(foreign_reference).check(), "E0304"));
}

void testTraitMethodCompletenessAndSignature() {
    Program program;
    program.traits.push_back(displayTrait());
    TraitImpl missing;
    missing.trait_name = "Display";
    missing.self_type = i32();
    program.trait_impls.push_back(missing);
    assert(hasCode(GenericChecker(program).check(), "E0304"));

    TraitImpl mismatch;
    mismatch.trait_name = "Display";
    mismatch.self_type = i32();
    mismatch.methods.push_back(displayMethod(true));
    Program mismatch_program = program;
    mismatch_program.trait_impls = {mismatch};
    assert(hasCode(GenericChecker(mismatch_program).check(), "E0304"));

    TraitImpl extra = displayImpl(i32());
    MethodSignature extra_method;
    extra_method.name = "extra";
    extra_method.result = i32();
    extra.methods.push_back(extra_method);
    Program extra_program = program;
    extra_program.trait_impls = {extra};
    assert(hasCode(GenericChecker(extra_program).check(), "E0304"));
}

void testInherentPriorityAndAmbiguity() {
    Program program;
    program.traits.push_back(displayTrait());
    program.traits.push_back(displayTrait());
    program.traits[1].name = "Other";
    program.types.push_back(NominalType{"Thing", {}, {}, {}, false, true, false});
    TraitImpl first = displayImpl(Type::nominal("Thing"));
    TraitImpl second = displayImpl(Type::nominal("Thing"));
    second.trait_name = "Other";
    program.trait_impls = {first, second};
    GenericChecker checker(program);
    assert(checker.resolveMethod(Type::nominal("Thing"), "show").ambiguous);

    langc::sema::InherentImpl inherent;
    inherent.self_type = Type::nominal("Thing");
    inherent.methods.push_back(displayMethod());
    program.inherent_impls.push_back(inherent);
    const auto resolved = GenericChecker(program).resolveMethod(Type::nominal("Thing"), "show");
    assert(resolved.found && !resolved.ambiguous && resolved.inherent);

    MethodSignature associated;
    associated.name = "new";
    associated.receiver = ReceiverKind::None;
    associated.result = Type::nominal("Thing");
    program.inherent_impls[0].methods.push_back(associated);
    const auto resolved_associated =
        GenericChecker(program).resolveAssociated(Type::nominal("Thing"), "new");
    assert(resolved_associated.found && !resolved_associated.ambiguous);
    assert(GenericChecker(program).resolveMethod(Type::nominal("Thing"), "new").found == false);
}

void testReservedCopyAndDropImpls() {
    Program program;
    TraitDecl copy;
    copy.name = "Copy";
    copy.builtin = true;
    TraitDecl drop;
    drop.name = "Drop";
    drop.builtin = true;
    program.traits = {copy, drop};
    program.trait_impls.push_back(displayImpl(i32()));
    program.trait_impls[0].trait_name = "Copy";
    assert(hasCode(GenericChecker(program).check(), "E0304"));
}

void testDropImplBoundAndVecCopies() {
    Program program;
    TraitDecl drop;
    drop.name = "Drop";
    drop.builtin = true;
    program.traits.push_back(drop);
    NominalType local;
    local.name = "Local";
    local.package_local = true;
    local.user_drop = true;
    program.types.push_back(local);
    TraitImpl impl;
    impl.trait_name = "Drop";
    impl.self_type = Type::nominal("Local");
    MethodSignature method;
    method.name = "drop";
    method.receiver = ReceiverKind::Mutable;
    method.result = Type::scalar(Primitive::Unit);
    impl.methods.push_back(method);
    program.trait_impls.push_back(impl);
    GenericChecker checker(program);
    assert(checker.check().empty());
    assert(checker.implementsTrait(Type::nominal("Local"), "Drop"));

    Program malformed = program;
    malformed.trait_impls[0].methods[0].receiver = ReceiverKind::Shared;
    assert(hasCode(GenericChecker(malformed).check(), "E0304"));
    assert(!GenericChecker(malformed).implementsTrait(Type::nominal("Local"), "Drop"));

    Program missing = program;
    missing.trait_impls.clear();
    assert(hasCode(GenericChecker(missing).check(), "E0304"));

    Program foreign = program;
    foreign.types[0].package_local = false;
    assert(hasCode(GenericChecker(foreign).check(), "E0304"));

    Program extra_drop = program;
    extra_drop.trait_impls[0].methods.push_back(displayMethod());
    assert(hasCode(GenericChecker(extra_drop).check(), "E0304"));

    Program duplicate_drop = program;
    duplicate_drop.trait_impls.push_back(impl);
    assert(hasCode(GenericChecker(duplicate_drop).check(), "E0304"));

    Program no_bound_impl;
    NominalType needs;
    needs.name = "Needs";
    needs.package_local = true;
    needs.user_drop = true;
    no_bound_impl.types.push_back(needs);
    no_bound_impl.traits.push_back(TraitDecl{"Drop", {}, {}, {}, true, true});
    assert(!GenericChecker(no_bound_impl).implementsTrait(Type::nominal("Needs"), "Drop"));

    Program copy_impl = program;
    copy_impl.traits.push_back(TraitDecl{"Copy", {}, {}, {}, true, true});
    copy_impl.trait_impls.push_back(
        TraitImpl{"Copy", {}, Type::nominal("Local"), {}, {}, {}, true});
    assert(hasCode(GenericChecker(copy_impl).check(), "E0304"));

    Program vec_program;
    addVec(vec_program);
    GenericChecker vecs(vec_program);
    assert(!vecs.isCopy(vec(i32())));
    assert(vecs.needsDrop(vec(i32())));
    assert(!vecs.isCopy(Type::nominal("String")));
}

void testPerParameterBounds() {
    Program program;
    program.traits.push_back(displayTrait());
    TraitDecl other;
    other.name = "Other";
    program.traits.push_back(other);
    program.trait_impls.push_back(displayImpl(i32()));
    TraitImpl other_impl;
    other_impl.trait_name = "Other";
    other_impl.self_type = boolean();
    program.trait_impls.push_back(other_impl);
    langc::sema::GenericFunction pair;
    pair.name = "pair";
    pair.type_parameters = {"T", "U"};
    pair.parameter_bounds = {{"Display"}, {"Other"}};
    pair.parameters = {parameter("T"), parameter("U")};
    pair.result = i32();
    program.functions.push_back(pair);
    assert(GenericChecker(program).monomorphize("pair", {i32(), boolean()}).diagnostics.empty());
    assert(hasCode(GenericChecker(program).monomorphize("pair", {boolean(), i32()}).diagnostics,
                   "E0304"));
}

void testMethodArgumentsReceiverAndScope() {
    Program program;
    program.traits.push_back(displayTrait());
    program.types.push_back(NominalType{"Thing", {}, {}, {}, false, true, false});
    MethodSignature method = displayMethod();
    method.parameters = {i32()};
    program.trait_impls.push_back(
        TraitImpl{"Display", {}, Type::nominal("Thing"), {}, {}, {method}, true});
    GenericChecker checker(program);
    assert(
        checker.resolveMethod(Type::nominal("Thing"), "show", {i32()}, false, {"Display"}).found);
    assert(!checker.resolveMethod(Type::nominal("Thing"), "show", {boolean()}, false, {"Display"})
                .found);
    assert(!checker.resolveMethod(Type::nominal("Thing"), "show", {i32()}, false, {"Other"}).found);

    MethodSignature mutable_method = displayMethod(true);
    mutable_method.parameters = {i32()};
    program.trait_impls[0].methods[0] = mutable_method;
    assert(checker.resolveMethod(Type::nominal("Thing"), "show", {i32()}, true, {"Display"}).found);
    assert(
        !checker.resolveMethod(Type::nominal("Thing"), "show", {i32()}, false, {"Display"}).found);
}

void testDefaultAndCumulativeBudgets() {
    Program short_chain;
    for (int i = 0; i < 40; ++i) {
        langc::sema::GenericFunction function;
        function.name = "s" + std::to_string(i);
        function.type_parameters = {"T"};
        function.parameters = {parameter("T")};
        function.result = parameter("T");
        if (i != 39) {
            function.calls.push_back({"s" + std::to_string(i + 1), {parameter("T")}});
        }
        short_chain.functions.push_back(std::move(function));
    }
    assert(GenericChecker(short_chain).monomorphize("s0", {i32()}).diagnostics.empty());

    Program exact_chain;
    for (int i = 0; i < 65; ++i) {
        langc::sema::GenericFunction function;
        function.name = "e" + std::to_string(i);
        function.type_parameters = {"T"};
        function.parameters = {parameter("T")};
        function.result = parameter("T");
        if (i != 64) {
            function.calls.push_back({"e" + std::to_string(i + 1), {parameter("T")}});
        }
        exact_chain.functions.push_back(std::move(function));
    }
    Program depth_64;
    for (int i = 0; i < 64; ++i) {
        langc::sema::GenericFunction function;
        function.name = "e" + std::to_string(i);
        function.type_parameters = {"T"};
        function.parameters = {parameter("T")};
        function.result = parameter("T");
        if (i != 63) {
            function.calls.push_back({"e" + std::to_string(i + 1), {parameter("T")}});
        }
        depth_64.functions.push_back(std::move(function));
    }
    assert(GenericChecker(depth_64).monomorphize("e0", {i32()}).diagnostics.empty());
    assert(hasCode(GenericChecker(exact_chain).monomorphize("e0", {i32()}).diagnostics, "E0703"));

    Program chain;
    for (int i = 0; i < 70; ++i) {
        langc::sema::GenericFunction function;
        function.name = "f" + std::to_string(i);
        function.type_parameters = {"T"};
        function.parameters = {parameter("T")};
        function.result = parameter("T");
        if (i != 69) {
            function.calls.push_back({"f" + std::to_string(i + 1), {parameter("T")}});
        }
        chain.functions.push_back(std::move(function));
    }
    assert(hasCode(GenericChecker(chain).monomorphize("f0", {i32()}).diagnostics, "E0703"));

    Program distinct;
    for (int i = 0; i < 300; ++i) {
        langc::sema::GenericFunction function;
        function.name = "d" + std::to_string(i);
        function.type_parameters = {"T"};
        function.result = i32();
        distinct.functions.push_back(std::move(function));
    }
    GenericChecker checker(distinct);
    for (int i = 0; i < 300; ++i) {
        assert(checker.monomorphize("d" + std::to_string(i), {i32()}).diagnostics.empty());
    }
    langc::sema::MonomorphizationLimits small;
    small.max_instances = 2;
    GenericChecker limited(distinct);
    assert(limited.monomorphize("d0", {i32()}, small).diagnostics.empty());
    assert(limited.monomorphize("d1", {i32()}, small).diagnostics.empty());
    assert(hasCode(limited.monomorphize("d2", {i32()}, small).diagnostics, "E0703"));
    assert(langc::sema::MonomorphizationLimits{}.max_instances == 10000);
    assert(langc::sema::MonomorphizationLimits{}.max_depth == 64);
    assert(langc::sema::MonomorphizationLimits{}.max_code_size == 8192);

    Program exact_code;
    langc::sema::GenericFunction code_8192;
    code_8192.name = "code8192";
    code_8192.cost = 8192;
    code_8192.result = i32();
    exact_code.functions.push_back(code_8192);
    assert(GenericChecker(exact_code).monomorphize("code8192", {}).diagnostics.empty());
    exact_code.functions[0].cost = 8193;
    assert(hasCode(GenericChecker(exact_code).monomorphize("code8192", {}).diagnostics, "E0703"));

    Program many;
    langc::sema::GenericFunction many_fn;
    many_fn.name = "many";
    many_fn.type_parameters = {"T"};
    many_fn.result = i32();
    many.functions.push_back(many_fn);
    GenericChecker many_checker(many);
    langc::sema::MonomorphizationLimits many_limits;
    many_limits.max_code_size = 20000;
    for (int i = 0; i < 10000; ++i) {
        assert(
            many_checker.monomorphize("many", {Type::nominal("T" + std::to_string(i))}, many_limits)
                .diagnostics.empty());
    }
    assert(hasCode(
        many_checker.monomorphize("many", {Type::nominal("T10000")}, many_limits).diagnostics,
        "E0703"));
}

void testClosureCapabilityBounds() {
    GenericChecker checker(Program{});
    assert(checker.implementsTrait(Type::closure(langc::sema::CallableCapability::Fn), "Fn"));
    assert(checker.implementsTrait(Type::closure(langc::sema::CallableCapability::Fn), "FnMut"));
    assert(!checker.implementsTrait(Type::closure(langc::sema::CallableCapability::FnMut), "Fn"));
    assert(checker.implementsTrait(Type::closure(langc::sema::CallableCapability::FnMut), "FnMut"));
    assert(
        !checker.implementsTrait(Type::closure(langc::sema::CallableCapability::FnOnce), "FnMut"));

    Program program;
    langc::sema::GenericFunction call;
    call.name = "call";
    call.type_parameters = {"F"};
    call.parameter_bounds = {{"FnMut"}};
    call.result = i32();
    program.functions.push_back(call);
    GenericChecker generic(program);
    assert(generic.monomorphize("call", {Type::closure(langc::sema::CallableCapability::Fn)})
               .diagnostics.empty());
    assert(generic.monomorphize("call", {Type::closure(langc::sema::CallableCapability::FnOnce)})
               .diagnostics.size() == 1);
}

void testMonomorphizationCycleAndBudgets() {
    Program program;
    addVec(program);
    langc::sema::GenericFunction loop;
    loop.name = "loop";
    loop.type_parameters = {"T"};
    loop.parameters = {parameter("T")};
    loop.result = i32();
    loop.calls.push_back({"loop", {parameter("T")}});
    program.functions.push_back(loop);
    GenericChecker checker(program);
    const auto cycle = checker.monomorphize("loop", {i32()});
    assert(hasCode(cycle.diagnostics, "E0703"));

    langc::sema::GenericFunction grow;
    grow.name = "grow";
    grow.type_parameters = {"T"};
    grow.parameters = {parameter("T")};
    grow.result = i32();
    grow.calls.push_back({"grow", {vec(parameter("T"))}});
    program.functions.push_back(grow);
    langc::sema::MonomorphizationLimits limits;
    limits.max_depth = 3;
    const auto depth = GenericChecker(program).monomorphize("grow", {i32()}, limits);
    assert(hasCode(depth.diagnostics, "E0703"));

    langc::sema::GenericFunction leaf;
    leaf.name = "leaf";
    leaf.cost = 10;
    leaf.result = i32();
    program.functions.push_back(leaf);
    limits.max_code_size = 1;
    assert(hasCode(GenericChecker(program).monomorphize("leaf", {}, limits).diagnostics, "E0703"));
}

void testCopyAndDropDerivation() {
    Program program;
    program.types.push_back(
        NominalType{"Pair", {"T"}, {{"value", parameter("T")}}, {}, false, true, false});
    program.types.push_back(
        NominalType{"NeedsDrop", {}, {{"value", i32()}}, {}, false, true, true});
    GenericChecker checker(program);
    assert(checker.isCopy(i32()));
    assert(checker.isCopy(Type::reference(i32(), false)));
    assert(!checker.isCopy(Type::reference(i32(), true)));
    assert(checker.isCopy(Type::nominal("Pair", {i32()})));
    assert(!checker.isCopy(Type::nominal("Pair", {Type::reference(i32(), true)})));
    assert(checker.needsDrop(Type::nominal("NeedsDrop")));
    assert(!checker.isCopy(Type::nominal("NeedsDrop")));
}

void testDuplicateDeclarations() {
    Program program;
    program.traits = {displayTrait(), displayTrait()};
    addVec(program);
    addVec(program);
    langc::sema::GenericFunction f;
    f.name = "f";
    f.result = i32();
    program.functions = {f, f};
    const auto diagnostics = GenericChecker(program).check();
    assert(hasCode(diagnostics, "E0202"));
}

void testGenericImplSubstitutionSelfAndTraitArguments() {
    Program program;
    program.types.push_back(
        NominalType{"S", {"T"}, {{"value", parameter("T")}}, {}, false, true, false});
    InherentImpl inherent;
    inherent.self_type = Type::nominal("S", {parameter("T")});
    inherent.type_parameters = {"T"};
    MethodSignature method;
    method.name = "f";
    method.receiver = ReceiverKind::Shared;
    method.parameters = {parameter("T")};
    method.result = parameter("Self");
    inherent.methods.push_back(method);
    program.inherent_impls.push_back(inherent);

    TraitDecl trait;
    trait.name = "Tr";
    trait.type_parameters = {"T"};
    trait.methods.push_back(method);
    program.traits.push_back(trait);
    TraitImpl impl;
    impl.trait_name = "Tr";
    impl.trait_arguments = {parameter("T")};
    impl.self_type = Type::nominal("S", {parameter("T")});
    impl.type_parameters = {"T"};
    impl.methods.push_back(method);
    program.trait_impls.push_back(impl);

    GenericChecker checker(program);
    assert(!hasCode(checker.check(), "E0304"));
    assert(checker.resolveMethod(Type::nominal("S", {i32()}), "f", {i32()}).found);
    assert(!checker.resolveMethod(Type::nominal("S", {i32()}), "f", {boolean()}).found);
    assert(checker.implementsTrait(Type::nominal("S", {i32()}), "Tr", {i32()}));
    assert(!checker.implementsTrait(Type::nominal("S", {i32()}), "Tr", {boolean()}));
    assert(!checker.implementsTrait(Type::nominal("S", {i32()}), "Tr"));
    const auto resolved = checker.resolveMethod(Type::nominal("S", {i32()}), "f", {i32()});
    assert(resolved.found && resolved.signature.parameters[0] == i32());
    assert(resolved.signature.result == Type::nominal("S", {i32()}));

    Program drop_program;
    TraitDecl drop;
    drop.name = "Drop";
    drop.builtin = true;
    drop_program.traits.push_back(drop);
    drop_program.types.push_back(NominalType{"Foo", {"T"}, {}, {}, false, true, true});
    TraitImpl drop_impl;
    drop_impl.trait_name = "Drop";
    drop_impl.self_type = Type::nominal("Foo", {parameter("T")});
    drop_impl.type_parameters = {"T"};
    MethodSignature drop_method;
    drop_method.name = "drop";
    drop_method.receiver = ReceiverKind::Mutable;
    drop_method.result = Type::scalar(Primitive::Unit);
    drop_impl.methods.push_back(drop_method);
    drop_program.trait_impls.push_back(drop_impl);
    GenericChecker drops(drop_program);
    assert(drops.check().empty());
    assert(drops.implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));
}

void testLookupBoundsAndDropCoherence() {
    Program program;
    program.types.push_back(
        NominalType{"S", {"T"}, {{"value", parameter("T")}}, {}, false, true, false});
    program.traits.push_back(displayTrait());
    program.trait_impls.push_back(displayImpl(i32()));

    TraitDecl tr;
    tr.name = "Tr";
    MethodSignature f;
    f.name = "f";
    f.receiver = ReceiverKind::Shared;
    f.result = i32();
    tr.methods.push_back(f);
    program.traits.push_back(tr);

    TraitImpl bounded_impl;
    bounded_impl.trait_name = "Tr";
    bounded_impl.self_type = Type::nominal("S", {parameter("T")});
    bounded_impl.type_parameters = {"T"};
    bounded_impl.parameter_bounds = {{"Display"}};
    bounded_impl.methods.push_back(f);
    program.trait_impls.push_back(bounded_impl);

    InherentImpl inherent;
    inherent.self_type = Type::nominal("S", {parameter("T")});
    inherent.type_parameters = {"T"};
    inherent.parameter_bounds = {{"Display"}};
    inherent.methods.push_back(f);
    MethodSignature h;
    h.name = "h";
    h.receiver = ReceiverKind::Shared;
    h.type_parameters = {"M"};
    h.parameter_bounds = {{"Display"}};
    h.parameters = {parameter("M")};
    h.result = i32();
    inherent.methods.push_back(h);
    program.inherent_impls.push_back(inherent);

    GenericChecker checker(program);
    assert(!hasCode(checker.check(), "E0304"));
    assert(checker.resolveMethod(Type::nominal("S", {i32()}), "f", {}).found);
    assert(!checker.resolveMethod(Type::nominal("S", {boolean()}), "f", {}).found);
    assert(checker.implementsTrait(Type::nominal("S", {i32()}), "Tr"));
    assert(!checker.implementsTrait(Type::nominal("S", {boolean()}), "Tr"));
    assert(checker.resolveMethod(Type::nominal("S", {i32()}), "h", {i32()}).found);
    assert(!checker.resolveMethod(Type::nominal("S", {i32()}), "h", {boolean()}).found);

    TraitDecl drop;
    drop.name = "Drop";
    drop.builtin = true;
    Program drops;
    drops.traits.push_back(drop);
    drops.types.push_back(NominalType{"Foo", {"T"}, {}, {}, false, true, true});
    TraitImpl drop_impl;
    drop_impl.trait_name = "Drop";
    drop_impl.self_type = Type::nominal("Foo", {parameter("T")});
    drop_impl.type_parameters = {"T"};
    MethodSignature drop_method;
    drop_method.name = "drop";
    drop_method.receiver = ReceiverKind::Mutable;
    drop_method.result = Type::scalar(Primitive::Unit);
    drop_impl.methods.push_back(drop_method);
    drops.trait_impls.push_back(drop_impl);
    assert(GenericChecker(drops).check().empty());
    assert(GenericChecker(drops).implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));

    Program unsafe_drop = drops;
    unsafe_drop.trait_impls[0].methods[0].unsafe_fn = true;
    assert(hasCode(GenericChecker(unsafe_drop).check(), "E0304"));
    assert(!GenericChecker(unsafe_drop).implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));

    Program unknown = drops;
    unknown.trait_impls[0].self_type = Type::nominal("Foo", {Type::nominal("X")});
    assert(hasCode(GenericChecker(unknown).check(), "E0304"));
    assert(!GenericChecker(unknown).implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));

    Program spurious = drops;
    spurious.trait_impls[0].trait_arguments = {i32()};
    assert(hasCode(GenericChecker(spurious).check(), "E0304"));
    assert(!GenericChecker(spurious).implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));

    Program overlapping = drops;
    TraitImpl concrete_drop = drop_impl;
    concrete_drop.self_type = Type::nominal("Foo", {i32()});
    concrete_drop.type_parameters.clear();
    overlapping.trait_impls.push_back(concrete_drop);
    assert(hasCode(GenericChecker(overlapping).check(), "E0304"));
    assert(!GenericChecker(overlapping).implementsTrait(Type::nominal("Foo", {i32()}), "Drop"));
}

void testMethodGenericsAssociatedAndTraitBounds() {
    Program program;
    program.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    program.types.push_back(NominalType{"Q", {}, {}, {}, false, true, false});
    program.traits.push_back(displayTrait());
    program.trait_impls.push_back(displayImpl(i32()));

    TraitDecl tr;
    tr.name = "Tr";
    tr.type_parameters = {"U"};
    tr.parameter_bounds = {{"Display"}};
    MethodSignature f;
    f.name = "f";
    f.receiver = ReceiverKind::Shared;
    f.type_parameters = {"M"};
    f.parameter_bounds = {{"Display"}};
    f.parameters = {parameter("M")};
    f.result = parameter("M");
    tr.methods.push_back(f);
    program.traits.push_back(tr);

    InherentImpl inherent;
    inherent.self_type = Type::nominal("S");
    MethodSignature g;
    g.name = "g";
    g.receiver = ReceiverKind::Shared;
    g.type_parameters = {"M"};
    g.parameter_bounds = {{"Display"}};
    g.parameters = {parameter("M")};
    g.result = parameter("M");
    inherent.methods.push_back(g);
    MethodSignature associated;
    associated.name = "new";
    associated.receiver = ReceiverKind::None;
    associated.type_parameters = {"M"};
    associated.parameter_bounds = {{"Display"}};
    associated.parameters = {parameter("M")};
    associated.result = Type::nominal("S");
    inherent.methods.push_back(associated);
    program.inherent_impls.push_back(inherent);

    GenericChecker checker(program);
    assert(!hasCode(checker.check(), "E0304"));
    const auto method_generic = checker.resolveMethod(Type::nominal("S"), "g", {i32()});
    assert(method_generic.found);
    assert(method_generic.signature.parameters[0] == i32());
    assert(method_generic.signature.result == i32());
    assert(!checker.resolveMethod(Type::nominal("S"), "g", {boolean()}).found);

    const auto associated_ok = checker.resolveAssociated(Type::nominal("S"), "new", {i32()});
    assert(associated_ok.found);
    assert(associated_ok.signature.parameters[0] == i32());
    assert(associated_ok.signature.result == Type::nominal("S"));
    assert(!checker.resolveAssociated(Type::nominal("S"), "new", {boolean()}).found);

    Program trait_bounds;
    trait_bounds.types = program.types;
    trait_bounds.traits = program.traits;
    trait_bounds.trait_impls = program.trait_impls;
    TraitImpl invalid;
    invalid.trait_name = "Tr";
    invalid.self_type = Type::nominal("S");
    invalid.trait_arguments = {boolean()};
    invalid.methods.push_back(f);
    trait_bounds.trait_impls.push_back(invalid);
    TraitImpl valid;
    valid.trait_name = "Tr";
    valid.self_type = Type::nominal("S");
    valid.trait_arguments = {i32()};
    valid.methods.push_back(f);
    trait_bounds.trait_impls.push_back(valid);
    GenericChecker invalid_checker(trait_bounds);
    assert(hasCode(invalid_checker.check(), "E0304"));
    assert(!invalid_checker.implementsTrait(Type::nominal("S"), "Tr", {boolean()}));
    assert(invalid_checker.implementsTrait(Type::nominal("S"), "Tr", {i32()}));

    Program inferred;
    inferred.types.push_back(NominalType{"R", {}, {}, {}, false, true, false});
    inferred.traits.push_back(displayTrait());
    TraitDecl inferred_trait;
    inferred_trait.name = "Tr2";
    inferred_trait.type_parameters = {"U"};
    inferred_trait.parameter_bounds = {{"Display"}};
    MethodSignature inferred_trait_method;
    inferred_trait_method.name = "f";
    inferred_trait_method.receiver = ReceiverKind::Shared;
    inferred_trait_method.parameters = {parameter("U")};
    inferred_trait_method.result = parameter("U");
    inferred_trait.methods.push_back(inferred_trait_method);
    inferred.traits.push_back(inferred_trait);
    inferred.trait_impls.push_back(displayImpl(i32()));
    TraitImpl inferred_impl;
    inferred_impl.trait_name = "Tr2";
    inferred_impl.self_type = Type::nominal("R");
    inferred_impl.type_parameters = {"T"};
    inferred_impl.parameter_bounds = {{"Display"}};
    inferred_impl.trait_arguments = {parameter("T")};
    MethodSignature inferred_method;
    inferred_method.name = "f";
    inferred_method.receiver = ReceiverKind::Shared;
    inferred_method.parameters = {parameter("T")};
    inferred_method.result = parameter("T");
    inferred_impl.methods.push_back(inferred_method);
    inferred.trait_impls.push_back(inferred_impl);
    GenericChecker inferred_checker(inferred);
    assert(!hasCode(inferred_checker.check(), "E0304"));
    assert(inferred_checker.implementsTrait(Type::nominal("R"), "Tr2", {i32()}));
    assert(!inferred_checker.implementsTrait(Type::nominal("R"), "Tr2", {boolean()}));
    const auto inferred_method_result =
        inferred_checker.resolveMethod(Type::nominal("R"), "f", {i32()});
    assert(inferred_method_result.found);
    assert(inferred_method_result.signature.parameters[0] == i32());
    assert(inferred_method_result.signature.result == i32());
    assert(!inferred_checker.resolveMethod(Type::nominal("R"), "f", {boolean()}).found);

    Program same_name;
    same_name.types = program.types;
    same_name.traits.push_back(displayTrait());
    same_name.trait_impls.push_back(displayImpl(i32()));
    MethodSignature same_name_method;
    same_name_method.name = "f";
    same_name_method.receiver = ReceiverKind::Shared;
    same_name_method.parameters = {parameter("T")};
    same_name_method.result = parameter("T");
    TraitDecl same_name_trait;
    same_name_trait.name = "Tr";
    same_name_trait.type_parameters = {"T"};
    same_name_trait.parameter_bounds = {{"Display"}};
    same_name_trait.methods.push_back(same_name_method);
    same_name.traits.push_back(same_name_trait);
    TraitImpl same_name_impl;
    same_name_impl.trait_name = "Tr";
    same_name_impl.self_type = Type::nominal("S");
    same_name_impl.type_parameters = {"T"};
    same_name_impl.parameter_bounds = {{"Display"}};
    same_name_impl.trait_arguments = {parameter("T")};
    same_name_impl.methods.push_back(same_name_method);
    same_name.trait_impls.push_back(same_name_impl);
    GenericChecker same_name_checker(same_name);
    assert(!hasCode(same_name_checker.check(), "E0304"));
    assert(same_name_checker.implementsTrait(Type::nominal("S"), "Tr", {i32()}));
    assert(!same_name_checker.implementsTrait(Type::nominal("S"), "Tr", {boolean()}));
    const auto same_name_result = same_name_checker.resolveMethod(Type::nominal("S"), "f", {i32()});
    assert(same_name_result.found);
    assert(same_name_result.signature.parameters[0] == i32());
    assert(same_name_result.signature.result == i32());
    assert(!same_name_checker.resolveMethod(Type::nominal("S"), "f", {boolean()}).found);

    Program same_name_concrete;
    same_name_concrete.types.push_back(NominalType{"S", {"U"}, {}, {}, false, true, false});
    same_name_concrete.traits.push_back(displayTrait());
    same_name_concrete.trait_impls.push_back(displayImpl(i32()));
    TraitDecl concrete_trait;
    concrete_trait.name = "Concrete";
    concrete_trait.type_parameters = {"T"};
    MethodSignature concrete_method;
    concrete_method.name = "f";
    concrete_method.receiver = ReceiverKind::Shared;
    concrete_method.parameters = {i32()};
    concrete_method.result = i32();
    concrete_trait.methods.push_back(concrete_method);
    same_name_concrete.traits.push_back(concrete_trait);
    TraitImpl concrete_impl;
    concrete_impl.trait_name = "Concrete";
    concrete_impl.self_type = Type::nominal("S", {parameter("U")});
    concrete_impl.trait_arguments = {i32()};
    concrete_impl.type_parameters = {"U"};
    concrete_impl.parameter_bounds = {{"Display"}};
    concrete_impl.methods.push_back(concrete_method);
    same_name_concrete.trait_impls.push_back(concrete_impl);
    GenericChecker concrete_checker(same_name_concrete);
    assert(!hasCode(concrete_checker.check(), "E0304"));
    assert(!concrete_checker.implementsTrait(Type::nominal("S", {boolean()}), "Concrete", {i32()}));
    assert(concrete_checker.implementsTrait(Type::nominal("S", {i32()}), "Concrete", {i32()}));

    Program same_name_inverse = same_name_concrete;
    same_name_inverse.traits.back().name = "ConcreteBool";
    same_name_inverse.traits.back().methods[0].parameters = {boolean()};
    same_name_inverse.traits.back().methods[0].result = boolean();
    same_name_inverse.trait_impls.back().trait_name = "ConcreteBool";
    same_name_inverse.trait_impls.back().trait_arguments = {boolean()};
    same_name_inverse.trait_impls.back().methods[0].parameters = {boolean()};
    same_name_inverse.trait_impls.back().methods[0].result = boolean();
    GenericChecker inverse_checker(same_name_inverse);
    assert(!hasCode(inverse_checker.check(), "E0304"));
    assert(
        inverse_checker.implementsTrait(Type::nominal("S", {i32()}), "ConcreteBool", {boolean()}));
    assert(!inverse_checker.implementsTrait(Type::nominal("S", {boolean()}), "ConcreteBool",
                                            {boolean()}));

    Program shadow;
    shadow.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    TraitDecl shadow_trait;
    shadow_trait.name = "Shadow";
    shadow_trait.type_parameters = {"T"};
    MethodSignature shadow_method;
    shadow_method.name = "f";
    shadow_method.receiver = ReceiverKind::Shared;
    shadow_method.type_parameters = {"T"};
    shadow_method.parameters = {parameter("T")};
    shadow_method.result = parameter("T");
    shadow_trait.methods.push_back(shadow_method);
    shadow.traits.push_back(shadow_trait);
    TraitImpl shadow_same;
    shadow_same.trait_name = "Shadow";
    shadow_same.self_type = Type::nominal("S");
    shadow_same.type_parameters = {"U"};
    shadow_same.trait_arguments = {parameter("U")};
    MethodSignature shadow_same_method = shadow_method;
    shadow_same_method.type_parameters = {"U"};
    shadow_same_method.parameters = {parameter("U")};
    shadow_same_method.result = parameter("U");
    shadow_same.methods.push_back(shadow_same_method);
    shadow.trait_impls.push_back(shadow_same);
    assert(!hasCode(GenericChecker(shadow).check(), "E0304"));

    Program shadow_alpha = shadow;
    shadow_alpha.trait_impls.back().type_parameters = {"M"};
    shadow_alpha.trait_impls.back().trait_arguments = {parameter("M")};
    shadow_alpha.trait_impls.back().methods[0].type_parameters = {"N"};
    shadow_alpha.trait_impls.back().methods[0].parameters = {parameter("N")};
    shadow_alpha.trait_impls.back().methods[0].result = parameter("N");
    assert(!hasCode(GenericChecker(shadow_alpha).check(), "E0304"));

    const auto collide = [&](const std::string& method_parameter, const Type& result) {
        Program p;
        p.types.push_back(NominalType{"S", {"T"}, {}, {}, false, true, false});
        TraitDecl trait;
        trait.name = "Collide";
        trait.type_parameters = {"U"};
        MethodSignature expected;
        expected.name = "f";
        expected.receiver = ReceiverKind::Shared;
        expected.type_parameters = {"T"};
        expected.parameters = {parameter("T")};
        expected.result = parameter("U");
        trait.methods.push_back(expected);
        p.traits.push_back(trait);
        TraitImpl impl;
        impl.trait_name = "Collide";
        impl.self_type = Type::nominal("S", {parameter("T")});
        impl.type_parameters = {"T"};
        impl.trait_arguments = {parameter("T")};
        MethodSignature provided = expected;
        provided.type_parameters = {method_parameter};
        provided.parameters = {parameter(method_parameter)};
        provided.result = result;
        impl.methods.push_back(provided);
        p.trait_impls.push_back(impl);
        return p;
    };
    assert(hasCode(GenericChecker(collide("T", parameter("T"))).check(), "E0304"));
    assert(!hasCode(GenericChecker(collide("N", parameter("T"))).check(), "E0304"));
    assert(hasCode(GenericChecker(collide("N", parameter("N"))).check(), "E0304"));

    const auto resolve_collide = [&](const std::string& method_parameter) {
        Program p;
        p.types.push_back(NominalType{"S", {"T"}, {}, {}, false, true, false});
        TraitDecl trait;
        trait.name = "Resolve";
        trait.type_parameters = {"U"};
        MethodSignature expected;
        expected.name = "g";
        expected.receiver = ReceiverKind::Shared;
        expected.type_parameters = {"X"};
        expected.parameters = {parameter("X")};
        expected.result = parameter("X");
        trait.methods.push_back(expected);
        p.traits.push_back(trait);
        TraitImpl impl;
        impl.trait_name = "Resolve";
        impl.self_type = Type::nominal("S", {parameter("T")});
        impl.type_parameters = {"T"};
        impl.trait_arguments = {parameter("T")};
        MethodSignature provided = expected;
        provided.type_parameters = {method_parameter};
        provided.parameters = {parameter(method_parameter)};
        provided.result = parameter(method_parameter);
        impl.methods.push_back(provided);
        p.trait_impls.push_back(impl);
        return p;
    };
    for (const char* name : {"T", "N"}) {
        Program resolve_program = resolve_collide(name);
        GenericChecker resolve_checker(resolve_program);
        assert(!hasCode(resolve_checker.check(), "E0304"));
        const auto resolution =
            resolve_checker.resolveMethod(Type::nominal("S", {i32()}), "g", {boolean()});
        assert(resolution.found);
        assert(resolution.signature.result == boolean());
    }

    const auto resolve_associated_collide = [&](const std::string& method_parameter) {
        Program p;
        p.types.push_back(NominalType{"S", {"T"}, {}, {}, false, true, false});
        InherentImpl impl;
        impl.self_type = Type::nominal("S", {parameter("T")});
        impl.type_parameters = {"T"};
        MethodSignature method;
        method.name = "new";
        method.receiver = ReceiverKind::None;
        method.type_parameters = {method_parameter};
        method.parameters = {parameter(method_parameter)};
        method.result = Type::nominal("S", {parameter(method_parameter)});
        impl.methods.push_back(method);
        p.inherent_impls.push_back(impl);
        return p;
    };
    for (const char* name : {"T", "N"}) {
        Program associated_program = resolve_associated_collide(name);
        GenericChecker associated_checker(associated_program);
        assert(!hasCode(associated_checker.check(), "E0304"));
        const auto resolution =
            associated_checker.resolveAssociated(Type::nominal("S", {i32()}), "new", {boolean()});
        assert(resolution.found);
        assert(resolution.signature.result == Type::nominal("S", {boolean()}));
    }

    Program duplicate_method_parameter;
    duplicate_method_parameter.traits.push_back(displayTrait());
    TraitDecl duplicate_trait;
    duplicate_trait.name = "Duplicate";
    MethodSignature duplicate_method;
    duplicate_method.name = "f";
    duplicate_method.receiver = ReceiverKind::Shared;
    duplicate_method.type_parameters = {"T", "T"};
    duplicate_method.parameters = {parameter("T")};
    duplicate_method.result = parameter("T");
    duplicate_trait.methods.push_back(duplicate_method);
    duplicate_method_parameter.traits.push_back(duplicate_trait);
    assert(hasCode(GenericChecker(duplicate_method_parameter).check(), "E0202"));

    Program duplicate_inherent;
    duplicate_inherent.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    InherentImpl duplicate_inherent_impl;
    duplicate_inherent_impl.self_type = Type::nominal("S");
    MethodSignature duplicate_inherent_method;
    duplicate_inherent_method.name = "f";
    duplicate_inherent_method.receiver = ReceiverKind::Shared;
    duplicate_inherent_method.type_parameters = {"T", "T"};
    duplicate_inherent_method.parameters = {parameter("T")};
    duplicate_inherent_method.result = parameter("T");
    duplicate_inherent_impl.methods.push_back(duplicate_inherent_method);
    duplicate_inherent.inherent_impls.push_back(duplicate_inherent_impl);
    assert(hasCode(GenericChecker(duplicate_inherent).check(), "E0202"));

    Program duplicate_impl;
    duplicate_impl.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    TraitDecl single_trait;
    single_trait.name = "Single";
    MethodSignature single_method;
    single_method.name = "f";
    single_method.receiver = ReceiverKind::Shared;
    single_method.type_parameters = {"T"};
    single_method.parameters = {parameter("T")};
    single_method.result = parameter("T");
    single_trait.methods.push_back(single_method);
    duplicate_impl.traits.push_back(single_trait);
    TraitImpl duplicate_impl_impl;
    duplicate_impl_impl.trait_name = "Single";
    duplicate_impl_impl.self_type = Type::nominal("S");
    MethodSignature duplicate_impl_method = single_method;
    duplicate_impl_method.type_parameters = {"T", "T"};
    duplicate_impl_impl.methods.push_back(duplicate_impl_method);
    duplicate_impl.trait_impls.push_back(duplicate_impl_impl);
    assert(hasCode(GenericChecker(duplicate_impl).check(), "E0202"));

    Program single_method_program = duplicate_impl;
    single_method_program.trait_impls.back().methods[0] = single_method;
    assert(!hasCode(GenericChecker(single_method_program).check(), "E0202"));
    assert(!hasCode(GenericChecker(single_method_program).check(), "E0304"));

    Program reordered_bounds;
    reordered_bounds.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    reordered_bounds.traits.push_back(displayTrait());
    TraitDecl marker_trait;
    marker_trait.name = "Marker";
    reordered_bounds.traits.push_back(marker_trait);
    TraitDecl bounds_trait;
    bounds_trait.name = "Ordered";
    MethodSignature bounds_method;
    bounds_method.name = "f";
    bounds_method.receiver = ReceiverKind::Shared;
    bounds_method.type_parameters = {"X"};
    bounds_method.parameter_bounds = {{"Display", "Marker"}};
    bounds_method.parameters = {parameter("X")};
    bounds_method.result = parameter("X");
    bounds_trait.methods.push_back(bounds_method);
    reordered_bounds.traits.push_back(bounds_trait);
    TraitImpl bounds_impl;
    bounds_impl.trait_name = "Ordered";
    bounds_impl.self_type = Type::nominal("S");
    MethodSignature reordered_method = bounds_method;
    reordered_method.parameter_bounds = {{"Marker", "Display"}};
    bounds_impl.methods.push_back(reordered_method);
    reordered_bounds.trait_impls.push_back(bounds_impl);
    assert(!hasCode(GenericChecker(reordered_bounds).check(), "E0304"));

    Program missing_bound = reordered_bounds;
    missing_bound.trait_impls.back().methods[0].parameter_bounds = {{"Display"}};
    assert(hasCode(GenericChecker(missing_bound).check(), "E0304"));

    Program generic_copy_bound;
    generic_copy_bound.types.push_back(
        NominalType{"S", {"T"}, {{"x", parameter("T")}}, {}, false, true, false});
    TraitDecl copy_builtin;
    copy_builtin.name = "Copy";
    copy_builtin.builtin = true;
    copy_builtin.package_local = false;
    generic_copy_bound.traits.push_back(copy_builtin);
    TraitDecl copy_trait;
    copy_trait.name = "CopyBound";
    copy_trait.type_parameters = {"U"};
    copy_trait.parameter_bounds = {{"Copy"}};
    generic_copy_bound.traits.push_back(copy_trait);
    TraitImpl copy_impl;
    copy_impl.trait_name = "CopyBound";
    copy_impl.self_type = Type::nominal("S", {parameter("T")});
    copy_impl.type_parameters = {"T"};
    copy_impl.parameter_bounds = {{"Copy"}};
    copy_impl.trait_arguments = {Type::nominal("S", {parameter("T")})};
    generic_copy_bound.trait_impls.push_back(copy_impl);
    assert(!hasCode(GenericChecker(generic_copy_bound).check(), "E0304"));

    Program undeclared_copy_bound = generic_copy_bound;
    undeclared_copy_bound.trait_impls.back().parameter_bounds.clear();
    assert(hasCode(GenericChecker(undeclared_copy_bound).check(), "E0304"));

    Program drop_copy_bound = generic_copy_bound;
    drop_copy_bound.types.back().user_drop = true;
    TraitDecl drop_trait;
    drop_trait.name = "Drop";
    drop_trait.builtin = true;
    drop_trait.package_local = false;
    drop_copy_bound.traits.push_back(drop_trait);
    TraitImpl drop_impl;
    drop_impl.trait_name = "Drop";
    drop_impl.self_type = Type::nominal("S", {parameter("T")});
    drop_impl.type_parameters = {"T"};
    MethodSignature drop_method;
    drop_method.name = "drop";
    drop_method.receiver = ReceiverKind::Mutable;
    drop_method.result = Type::scalar(Primitive::Unit);
    drop_impl.methods.push_back(drop_method);
    drop_copy_bound.trait_impls.push_back(drop_impl);
    const auto drop_copy_diagnostics = GenericChecker(drop_copy_bound).check();
    int drop_copy_errors = 0;
    for (const auto& diagnostic : drop_copy_diagnostics) {
        if (diagnostic.code == "E0304") {
            ++drop_copy_errors;
        }
    }
    assert(drop_copy_errors == 1);

    Program same_name_mismatch;
    same_name_mismatch.types.push_back(NominalType{"S", {"U"}, {}, {}, false, true, false});
    same_name_mismatch.traits.push_back(displayTrait());
    same_name_mismatch.trait_impls.push_back(displayImpl(i32()));
    TraitDecl mismatch_trait;
    mismatch_trait.name = "Fixed";
    MethodSignature mismatch_expected;
    mismatch_expected.name = "f";
    mismatch_expected.receiver = ReceiverKind::Shared;
    mismatch_expected.parameters = {i32()};
    mismatch_expected.result = i32();
    mismatch_trait.methods.push_back(mismatch_expected);
    same_name_mismatch.traits.push_back(mismatch_trait);
    TraitImpl mismatch_impl;
    mismatch_impl.trait_name = "Fixed";
    mismatch_impl.self_type = Type::nominal("S", {parameter("U")});
    mismatch_impl.type_parameters = {"U"};
    MethodSignature mismatch_provided = mismatch_expected;
    mismatch_provided.parameters = {parameter("U")};
    mismatch_provided.result = parameter("U");
    mismatch_impl.methods.push_back(mismatch_provided);
    same_name_mismatch.trait_impls.push_back(mismatch_impl);
    assert(hasCode(GenericChecker(same_name_mismatch).check(), "E0304"));

    Program alpha;
    alpha.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    alpha.traits.push_back(displayTrait());
    alpha.trait_impls.push_back(displayImpl(i32()));
    TraitDecl alpha_trait;
    alpha_trait.name = "Alpha";
    MethodSignature alpha_m;
    alpha_m.name = "f";
    alpha_m.receiver = ReceiverKind::Shared;
    alpha_m.type_parameters = {"M"};
    alpha_m.parameter_bounds = {{"Display"}};
    alpha_m.parameters = {parameter("M")};
    alpha_m.result = parameter("M");
    alpha_trait.methods.push_back(alpha_m);
    alpha.traits.push_back(alpha_trait);
    TraitImpl alpha_impl;
    alpha_impl.trait_name = "Alpha";
    alpha_impl.self_type = Type::nominal("S");
    MethodSignature alpha_n = alpha_m;
    alpha_n.type_parameters = {"N"};
    alpha_n.parameters = {parameter("N")};
    alpha_n.result = parameter("N");
    alpha_impl.methods.push_back(alpha_n);
    alpha.trait_impls.push_back(alpha_impl);
    assert(!hasCode(GenericChecker(alpha).check(), "E0304"));

    Program alpha_arity = alpha;
    alpha_arity.trait_impls.back().methods[0].type_parameters = {"N", "P"};
    alpha_arity.trait_impls.back().methods[0].parameters = {parameter("N"), parameter("P")};
    assert(hasCode(GenericChecker(alpha_arity).check(), "E0304"));

    Program alpha_bound = alpha;
    alpha_bound.trait_impls.back().methods[0].parameter_bounds = {};
    assert(hasCode(GenericChecker(alpha_bound).check(), "E0304"));

    Program alpha_result = alpha;
    alpha_result.trait_impls.back().methods[0].result = Type::scalar(Primitive::Bool);
    assert(hasCode(GenericChecker(alpha_result).check(), "E0304"));

    Program nested;
    nested.types.push_back(NominalType{"S", {}, {}, {}, false, true, false});
    nested.types.push_back(NominalType{"Wrapper", {"T"}, {}, {}, false, true, false});
    nested.traits.push_back(displayTrait());
    nested.trait_impls.push_back(displayImpl(i32()));
    TraitImpl wrapper_display;
    wrapper_display.trait_name = "Display";
    wrapper_display.self_type = Type::nominal("Wrapper", {parameter("T")});
    wrapper_display.type_parameters = {"T"};
    wrapper_display.parameter_bounds = {{"Display"}};
    wrapper_display.methods.push_back(displayTrait().methods.front());
    nested.trait_impls.push_back(wrapper_display);
    TraitDecl nested_trait;
    nested_trait.name = "Nested";
    nested_trait.type_parameters = {"U"};
    nested_trait.parameter_bounds = {{"Display"}};
    nested_trait.methods.push_back(f);
    nested.traits.push_back(nested_trait);
    TraitImpl nested_impl;
    nested_impl.trait_name = "Nested";
    nested_impl.self_type = Type::nominal("S");
    nested_impl.type_parameters = {"T"};
    nested_impl.parameter_bounds = {{"Display"}};
    nested_impl.trait_arguments = {Type::nominal("Wrapper", {parameter("T")})};
    nested_impl.methods.push_back(f);
    nested.trait_impls.push_back(nested_impl);
    assert(!hasCode(GenericChecker(nested).check(), "E0304"));

    Program nested_invalid = nested;
    nested_invalid.trait_impls.erase(nested_invalid.trait_impls.begin() + 1);
    assert(hasCode(GenericChecker(nested_invalid).check(), "E0304"));

    Program closure_impls;
    closure_impls.types.push_back(NominalType{"A", {"F"}, {}, {}, false, true, false});
    closure_impls.traits.push_back(displayTrait());
    TraitImpl closure_impl;
    closure_impl.trait_name = "Display";
    closure_impl.self_type =
        Type::nominal("A", {Type::closure(langc::sema::CallableCapability::Fn, true, true)});
    closure_impl.methods.push_back(displayTrait().methods.front());
    closure_impls.trait_impls.push_back(closure_impl);
    GenericChecker closure_checker(closure_impls);
    assert(closure_checker.implementsTrait(
        Type::nominal("A", {Type::closure(langc::sema::CallableCapability::Fn, true, true)}),
        "Display"));
    assert(!closure_checker.implementsTrait(
        Type::nominal("A", {Type::closure(langc::sema::CallableCapability::Fn, true, false)}),
        "Display"));
}

void testClosureInstanceKeysAndMalformedImpl() {
    Program program;
    langc::sema::GenericFunction run;
    run.name = "run";
    run.type_parameters = {"F"};
    run.result = i32();
    program.functions.push_back(run);
    GenericChecker checker(program);
    const Type fn_capture = Type::closure(langc::sema::CallableCapability::Fn, true, false);
    const Type fn_drop = Type::closure(langc::sema::CallableCapability::Fn, true, true);
    assert(checker.monomorphize("run", {fn_capture}).instances.size() == 1);
    assert(checker.monomorphize("run", {fn_drop}).instances.size() == 1);

    Program malformed;
    malformed.traits.push_back(displayTrait());
    TraitImpl impl;
    impl.trait_name = "Display";
    Type broken;
    broken.kind = Type::Kind::Reference;
    impl.self_type = broken;
    malformed.trait_impls.push_back(impl);
    assert(hasCode(GenericChecker(malformed).check(), "E0302"));
    const GenericChecker malformed_checker(malformed);
    assert(!malformed_checker.implementsTrait(Type::nominal("S", {i32()}), "Display"));
    assert(!malformed_checker.resolveMethod(Type::nominal("S", {i32()}), "show", {}).found);
}

void testMalformedTypeIsDiagnosedNotCrash() {
    Type broken;
    broken.kind = Type::Kind::Reference;
    assert(langc::sema::typeName(broken) == "<invalid reference>");
    GenericChecker checker(Program{});
    assert(!checker.isCopy(broken));
    assert(!checker.needsDrop(broken));

    Program program;
    langc::sema::GenericFunction function;
    function.name = "broken";
    function.parameters = {broken};
    function.result = i32();
    program.functions.push_back(function);
    assert(hasCode(GenericChecker(program).check(), "E0302"));
}

} // namespace

int main() {
    testPositiveGenericMonomorphization();
    testWrongTypeArgumentCount();
    testBoundsAndImplementations();
    testOverlappingAndDisjointImplementations();
    testOrphanRule();
    testTraitMethodCompletenessAndSignature();
    testInherentPriorityAndAmbiguity();
    testReservedCopyAndDropImpls();
    testDropImplBoundAndVecCopies();
    testPerParameterBounds();
    testMethodArgumentsReceiverAndScope();
    testGenericImplSubstitutionSelfAndTraitArguments();
    testLookupBoundsAndDropCoherence();
    testMethodGenericsAssociatedAndTraitBounds();
    testClosureInstanceKeysAndMalformedImpl();
    testMalformedTypeIsDiagnosedNotCrash();
    testDefaultAndCumulativeBudgets();
    testClosureCapabilityBounds();
    testMonomorphizationCycleAndBudgets();
    testCopyAndDropDerivation();
    testDuplicateDeclarations();
    std::printf("langc_generics_tests: 21 tests passed\n");
    return 0;
}
