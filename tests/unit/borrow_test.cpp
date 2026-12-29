// Borrow-only synthetic harness: fixtures exercise borrow analysis directly and
// are not all intended to pass M5 initialization/verifier checks.
#include "langc/analysis/borrow.h"
#include "langc/analysis/ownership.h"
#include "langc/mir/mir.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using langc::analysis::BorrowReport;
using langc::mir::kNoValue;
using langc::mir::MirBlock;
using langc::mir::MirFunction;
using langc::mir::MirInst;
using langc::mir::MirLocal;
using langc::mir::MirPlace;
using langc::mir::MirProgram;
using langc::mir::MirProjection;
using langc::mir::MirTerminator;

constexpr langc::frontend::Span span(std::uint32_t begin, std::uint32_t end) {
    return langc::frontend::Span{begin, end};
}

MirFunction& addFunction(MirProgram& program, const std::string& name = "f") {
    program.functions.emplace_back();
    MirFunction& function = program.functions.back();
    function.name = name;
    function.file = "m6-test.lang";
    return function;
}

std::uint32_t addLocal(MirFunction& function, const std::string& name, const bool reference = false,
                       const bool mutable_reference = false, const bool fat = false,
                       const bool array = false, const std::uint64_t array_length = 0) {
    const std::uint32_t id = static_cast<std::uint32_t>(function.locals.size());
    MirLocal local;
    local.id = id;
    local.name = name;
    local.reference = reference;
    local.mutable_reference = mutable_reference;
    local.fat_reference = fat;
    local.array = array;
    local.array_length = array_length;
    local.mutable_binding = true;
    function.locals.push_back(local);
    return id;
}

std::uint32_t addParameter(MirFunction& function, const std::string& name,
                           const bool reference = false, const bool mutable_reference = false) {
    const std::uint32_t id = addLocal(function, name, reference, mutable_reference);
    function.locals[id].parameter = true;
    function.parameters.push_back(id);
    return id;
}

std::uint32_t addBlock(MirFunction& function) {
    const std::uint32_t id = static_cast<std::uint32_t>(function.blocks.size());
    function.blocks.emplace_back();
    function.blocks.back().id = id;
    return id;
}

MirPlace localPlace(const std::uint32_t local) {
    MirPlace place;
    place.root = MirPlace::Root::Local;
    place.local = local;
    return place;
}

MirPlace staticPlace(const std::uint32_t item) {
    MirPlace place;
    place.root = MirPlace::Root::Static;
    place.static_item = item;
    return place;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
MirPlace fieldPlace(const std::uint32_t local, const std::uint32_t field) {
    MirPlace place = localPlace(local);
    MirProjection projection;
    projection.kind = MirProjection::Kind::Field;
    projection.field_index = field;
    place.projections.push_back(projection);
    return place;
}

MirPlace indexPlace(const std::uint32_t local, const bool dynamic, const std::uint64_t index) {
    MirPlace place = localPlace(local);
    MirProjection projection;
    projection.kind =
        dynamic ? MirProjection::Kind::DynamicIndex : MirProjection::Kind::ConstantIndex;
    projection.constant_index = index;
    projection.dynamic_index = 0;
    place.projections.push_back(projection);
    return place;
}

MirPlace derefPlace(const std::uint32_t local, const bool mutable_reference) {
    MirPlace place = localPlace(local);
    MirProjection projection;
    projection.kind = mutable_reference ? MirProjection::Kind::DerefMutableRef
                                        : MirProjection::Kind::DerefSharedRef;
    place.projections.push_back(projection);
    return place;
}

MirPlace derefFieldPlace(const std::uint32_t local, const bool mutable_reference,
                         const std::uint32_t field) {
    MirPlace place = derefPlace(local, mutable_reference);
    MirProjection projection;
    projection.kind = MirProjection::Kind::Field;
    projection.field_index = field;
    place.projections.push_back(projection);
    return place;
}

MirInst& emit(MirFunction& function, const std::uint32_t block, MirInst instruction) {
    function.blocks[block].instructions.push_back(std::move(instruction));
    return function.blocks[block].instructions.back();
}

MirInst borrowInst(const std::uint32_t dest, MirPlace source, const bool mutable_borrow,
                   const std::uint32_t begin = 10) {
    MirInst inst;
    inst.kind = mutable_borrow ? MirInst::Kind::BorrowMutable : MirInst::Kind::BorrowShared;
    inst.dest = dest;
    inst.source_place = std::move(source);
    inst.span = span(begin, begin + 1);
    return inst;
}

MirInst initialize(const std::uint32_t local) {
    MirInst inst;
    inst.kind = MirInst::Kind::ConstInt;
    inst.dest = local;
    inst.type = langc::sema::TypeKind::I32;
    inst.integer = 0;
    inst.span = span(5, 6);
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
MirInst copyInst(const std::uint32_t dest, const std::uint32_t source,
                 const std::uint32_t begin = 20) {
    MirInst inst;
    inst.kind = MirInst::Kind::Copy;
    inst.dest = dest;
    inst.lhs = source;
    inst.source_place = localPlace(source);
    inst.span = span(begin, begin + 1);
    return inst;
}

MirInst moveInst(const std::uint32_t dest, const std::uint32_t source,
                 const std::uint32_t begin = 21) {
    MirInst inst;
    inst.kind = MirInst::Kind::Move;
    inst.source_place = localPlace(source);
    inst.dest_place = localPlace(dest);
    inst.span = span(begin, begin + 1);
    return inst;
}

MirInst dropInst(const std::uint32_t local, const std::uint32_t begin = 22) {
    MirInst inst;
    inst.kind = MirInst::Kind::Drop;
    inst.source_place = localPlace(local);
    inst.span = span(begin, begin + 1);
    return inst;
}

MirInst storageLiveInst(const std::uint32_t local, const std::uint32_t begin = 21) {
    MirInst inst;
    inst.kind = MirInst::Kind::StorageLive;
    inst.dest_place = localPlace(local);
    inst.source_place = localPlace(local);
    inst.span = span(begin, begin + 1);
    return inst;
}

MirInst storageDeadInst(const std::uint32_t local, const std::uint32_t begin = 23) {
    MirInst inst;
    inst.kind = MirInst::Kind::StorageDead;
    inst.dest_place = localPlace(local);
    inst.source_place = localPlace(local);
    inst.span = span(begin, begin + 1);
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void terminateReturn(MirFunction& function, const std::uint32_t block,
                     const std::uint32_t value = kNoValue) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Return;
    terminator.has_value = value != kNoValue;
    terminator.value = value;
    terminator.span = span(90, 91);
    function.blocks[block].terminator = terminator;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void terminateJump(MirFunction& function, const std::uint32_t block, const std::uint32_t target) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Jump;
    terminator.target = target;
    terminator.span = span(92, 93);
    function.blocks[block].terminator = terminator;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void terminateBranch(MirFunction& function, const std::uint32_t block,
                     const std::uint32_t condition, const std::uint32_t true_target,
                     const std::uint32_t false_target) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Branch;
    terminator.condition = condition;
    terminator.true_target = true_target;
    terminator.false_target = false_target;
    terminator.span = span(94, 95);
    function.blocks[block].terminator = terminator;
}

std::size_t countCode(const BorrowReport& report, const std::string& code) {
    std::size_t count = 0;
    for (const auto& diagnostic : report.diagnostics) {
        if (diagnostic.code == code) {
            ++count;
        }
    }
    return count;
}

BorrowReport analyze(MirProgram& program) {
    return langc::analysis::analyzeBorrowing(program);
}

void testSharedSharedAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t b = addLocal(function, "b", true);
    const std::uint32_t use_a = addLocal(function, "use_a", true);
    const std::uint32_t use_b = addLocal(function, "use_b", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), false));
    emit(function, block, borrowInst(b, localPlace(x), false));
    emit(function, block, copyInst(use_a, a));
    emit(function, block, copyInst(use_b, b));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 0);
}

void testSharedMutableConflict() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t b = addLocal(function, "b", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), false));
    emit(function, block, borrowInst(b, localPlace(x), true));
    emit(function, block, copyInst(tmp, a));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testMutableMutableConflict() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true, true);
    const std::uint32_t b = addLocal(function, "b", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), true));
    emit(function, block, borrowInst(b, localPlace(x), true));
    emit(function, block, moveInst(tmp, a));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testReadWhileMutableLoanLive() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t q = addLocal(function, "q", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), true));
    emit(function, block, copyInst(y, x));
    emit(function, block, copyInst(q, r));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 1);
}

void testLastUseNllAllowsWrite() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t z = addLocal(function, "z");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t q = addLocal(function, "q", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, copyInst(q, r));
    emit(function, block, copyInst(x, z));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testDisjointFieldsAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true, true);
    const std::uint32_t b = addLocal(function, "b", true);
    const std::uint32_t block = addBlock(function);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    emit(function, block, borrowInst(a, fieldPlace(x, 0), true));
    emit(function, block, borrowInst(b, fieldPlace(x, 1), false));
    emit(function, block, moveInst(tmp, a));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testSameFieldConflicts() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true, true);
    const std::uint32_t b = addLocal(function, "b", true);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, fieldPlace(x, 0), true));
    emit(function, block, borrowInst(b, fieldPlace(x, 0), false));
    emit(function, block, moveInst(tmp, a));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testDynamicIndexOverlapsConstant() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t a = addLocal(function, "a");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t s = addLocal(function, "s", true);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, indexPlace(a, true, 0), true));
    emit(function, block, borrowInst(s, indexPlace(a, false, 1), false));
    emit(function, block, moveInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testConstantIndicesDisjoint() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t a = addLocal(function, "a", false, false, false, true, 4);
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t s = addLocal(function, "s", true);
    const std::uint32_t block = addBlock(function);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    emit(function, block, borrowInst(r, indexPlace(a, false, 0), true));
    emit(function, block, borrowInst(s, indexPlace(a, false, 1), false));
    emit(function, block, moveInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testMutableReborrowAndSuspension() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    const std::uint32_t child_tmp = addLocal(function, "child_tmp", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    emit(function, block, moveInst(tmp, parent));
    emit(function, block, copyInst(child_tmp, child));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 1);
}

void testReborrowParentResumesAfterLastUse() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    emit(function, block, copyInst(tmp, child));
    emit(function, block, copyInst(tmp, parent));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 0);
}

void testSharedParentCannotReborrowMutable() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), false));
    MirInst reborrow = borrowInst(child, derefPlace(parent, false), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 1);
}

void testReferenceCannotOutliveStorage() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, storageDeadInst(x));
    emit(function, block, copyInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testLocalReferenceReturnRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    terminateReturn(function, block, r);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testParameterReferenceReturnAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Parameter;
    const std::uint32_t p = addParameter(function, "p", true);
    function.return_lifetime_parameter = p;
    const std::uint32_t block = addBlock(function);
    terminateReturn(function, block, p);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testStaticReferenceReturnAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Static;
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, staticPlace(0), false));
    terminateReturn(function, block, r);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testSliceCoercionCarrier() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t copy = addLocal(function, "copy", true, false, true);
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, localPlace(array), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 4;
    emit(function, block, std::move(borrow));
    emit(function, block, copyInst(copy, slice));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 0);
    assert(report.carriers == 2);
}

void testSliceCoercionLengthMismatch() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, localPlace(array), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 3;
    emit(function, block, std::move(borrow));
    terminateReturn(function, block);
    bool threw = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testDropWhileBorrowedRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", false);
    function.locals[x].needs_drop = true;
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, dropInst(x));
    emit(function, block, copyInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testMoveWhileBorrowedRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, moveInst(y, x));
    emit(function, block, copyInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testCallHoldsReference() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, copyInst(x, y));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "consume";
    call.arguments = {r};
    call.span = span(30, 31);
    emit(function, block, std::move(call));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testBranchLastUseNll() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition");
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t copy = addLocal(function, "copy", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t then_block = addBlock(function);
    const std::uint32_t else_block = addBlock(function);
    const std::uint32_t join = addBlock(function);
    emit(function, entry, borrowInst(r, localPlace(x), false));
    terminateBranch(function, entry, condition, then_block, else_block);
    emit(function, then_block, copyInst(copy, r));
    terminateJump(function, then_block, join);
    terminateJump(function, else_block, join);
    emit(function, join, copyInst(x, y));
    terminateReturn(function, join);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testLoopBackedgeKeepsLoanLive() {
    MirProgram program;
    MirFunction& function = addFunction(program, "loopdebug");
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t z = addLocal(function, "z");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t header = addBlock(function);
    const std::uint32_t body = addBlock(function);
    const std::uint32_t exit = addBlock(function);
    terminateJump(function, entry, header);
    // The loan is created only in the body; the header conflict exists only
    // when loop-carried liveness propagates r around the backedge.
    emit(function, header, copyInst(x, z));
    emit(function, header, copyInst(y, r));
    terminateBranch(function, header, y, body, exit);
    emit(function, body, borrowInst(r, localPlace(x), false));
    terminateJump(function, body, header);
    terminateReturn(function, exit);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testCarrierCount() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    (void)addLocal(function, "scalar");
    (void)addLocal(function, "ref", true);
    (void)addLocal(function, "fat", true, false, true);
    const std::uint32_t block = addBlock(function);
    terminateReturn(function, block);
    assert(analyze(program).carriers == 2);
}

void testParameterReborrowReturnAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.result_mutable_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Parameter;
    const std::uint32_t p = addParameter(function, "p", true, true);
    function.return_lifetime_parameter = p;
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t block = addBlock(function);
    MirInst reborrow = borrowInst(child, derefPlace(p, true), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    terminateReturn(function, block, child);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testReborrowNonReferenceRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t child = addLocal(function, "child", true);
    const std::uint32_t block = addBlock(function);
    MirInst reborrow = borrowInst(child, localPlace(x), false);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 1);
}

void testMovedReferenceReborrowRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t moved = addLocal(function, "moved", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    emit(function, block, moveInst(moved, parent));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), true);
    reborrow.reborrow = true;
    reborrow.span = span(30, 31);
    emit(function, block, std::move(reborrow));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0402") == 1);
}
void testBoundsCheckAccepted() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    function.locals[array].parameter = true;
    function.parameters.push_back(array);
    const std::uint32_t index = addParameter(function, "index");
    const std::uint32_t length = addParameter(function, "length");
    const std::uint32_t block = addBlock(function);
    MirInst check;
    check.kind = MirInst::Kind::BoundsCheck;
    check.source_place = localPlace(array);
    check.bounds_index = index;
    check.bounds_length = length;
    check.bounds_proof = 1;
    check.span = span(30, 31);
    emit(function, block, std::move(check));
    terminateReturn(function, block);
    langc::mir::verifyInitialization(program);
    assert(langc::analysis::analyzeInitialization(program, false).diagnostics.empty());
    assert(countCode(analyze(program), "E0404") == 0);
}

void testBoundsCheckReadsBase() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t index = addLocal(function, "index");
    const std::uint32_t length = addLocal(function, "length");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(array), true));
    MirInst check;
    check.kind = MirInst::Kind::BoundsCheck;
    check.source_place = localPlace(array);
    check.bounds_index = index;
    check.bounds_length = length;
    check.bounds_proof = 1;
    check.span = span(30, 31);
    emit(function, block, std::move(check));
    emit(function, block, copyInst(tmp, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") >= 1);
}

void testBoundsCheckVerifier() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t index = addLocal(function, "index");
    const std::uint32_t length = addLocal(function, "length");
    const std::uint32_t block = addBlock(function);
    MirInst index_value;
    index_value.kind = MirInst::Kind::ConstInt;
    index_value.dest = index;
    index_value.integer = 0;
    index_value.span = span(1, 2);
    emit(function, block, std::move(index_value));
    MirInst length_value;
    length_value.kind = MirInst::Kind::ConstInt;
    length_value.dest = length;
    length_value.integer = 4;
    length_value.span = span(3, 4);
    emit(function, block, std::move(length_value));
    MirInst check;
    check.kind = MirInst::Kind::BoundsCheck;
    check.source_place = localPlace(array);
    check.bounds_index = index;
    check.bounds_length = length;
    check.bounds_proof = 1;
    check.span = span(5, 6);
    emit(function, block, std::move(check));
    terminateReturn(function, block);
    langc::mir::verifyInitialization(program);

    program.functions[0].blocks[0].instructions.back().bounds_proof = kNoValue;
    bool threw = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testMutableReferenceCannotBeCopied() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t q = addLocal(function, "q", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), true));
    emit(function, block, copyInst(q, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0406") == 1);
}

void testSecondLiveReborrowRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t second = addLocal(function, "second", true, true);
    const std::uint32_t use_child = addLocal(function, "use_child", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst first = borrowInst(child, derefPlace(parent, true), true);
    first.reborrow = true;
    emit(function, block, std::move(first));
    MirInst again = borrowInst(second, derefPlace(parent, true), true);
    again.reborrow = true;
    emit(function, block, std::move(again));
    emit(function, block, moveInst(use_child, child));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0407") == 1);
    assert(countCode(report, "E0404") == 0);
}

void testSharedReborrowsCoexist() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true);
    const std::uint32_t first = addLocal(function, "first", true);
    const std::uint32_t second = addLocal(function, "second", true);
    const std::uint32_t use_first = addLocal(function, "use_first", true);
    const std::uint32_t use_second = addLocal(function, "use_second", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), false));
    MirInst child = borrowInst(first, derefPlace(parent, false), false);
    child.reborrow = true;
    emit(function, block, std::move(child));
    MirInst sibling = borrowInst(second, derefPlace(parent, false), false);
    sibling.reborrow = true;
    emit(function, block, std::move(sibling));
    emit(function, block, copyInst(use_first, first));
    emit(function, block, copyInst(use_second, second));
    emit(function, block, copyInst(use_first, parent));
    terminateReturn(function, block);
    assert(analyze(program).diagnostics.empty());
}

void testWriteThroughSharedReferenceConflicts() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    MirInst store;
    store.kind = MirInst::Kind::Move;
    store.source_place = localPlace(y);
    store.dest_place = derefPlace(r, false);
    store.span = span(30, 31);
    emit(function, block, std::move(store));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testReborrowWithoutDerefRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst bad = borrowInst(child, localPlace(parent), true);
    bad.reborrow = true;
    emit(function, block, std::move(bad));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 1);
}

void testCallResultCannotEscapeLocally() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.dest = r;
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    terminateReturn(function, block, r);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testMutableReborrowChildAccessAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t value = addLocal(function, "value");
    const std::uint32_t read = addLocal(function, "read");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    MirInst load;
    load.kind = MirInst::Kind::Copy;
    load.dest = read;
    load.lhs = kNoValue;
    load.source_place = derefPlace(child, true);
    load.span = span(30, 31);
    emit(function, block, std::move(load));
    MirInst store;
    store.kind = MirInst::Kind::Move;
    store.source_place = localPlace(value);
    store.dest_place = derefPlace(child, true);
    store.span = span(31, 32);
    emit(function, block, std::move(store));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testCallResultInheritsArgumentLoan() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t read = addLocal(function, "read");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.dest = result;
    call.arguments = {r};
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    emit(function, block, storageDeadInst(x));
    MirInst load;
    load.kind = MirInst::Kind::Copy;
    load.dest = read;
    load.lhs = kNoValue;
    load.source_place = derefPlace(result, false);
    load.span = span(42, 43);
    emit(function, block, std::move(load));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testMutableCallArgumentConsumed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t argument = addLocal(function, "argument", true, true);
    const std::uint32_t moved = addLocal(function, "moved", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(argument, localPlace(x), true));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.dest = kNoValue;
    call.arguments = {argument};
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    emit(function, block, moveInst(moved, argument));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0402") == 1);
}
void testBoundsCheckOperandRangeRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t index = addLocal(function, "index");
    const std::uint32_t length = addLocal(function, "length");
    const std::uint32_t proof = addLocal(function, "proof");
    const std::uint32_t block = addBlock(function);
    MirInst bounds;
    bounds.kind = MirInst::Kind::BoundsCheck;
    bounds.source_place = localPlace(999);
    bounds.bounds_index = index;
    bounds.bounds_length = length;
    bounds.bounds_proof = proof;
    bounds.span = span(50, 51);
    emit(function, block, std::move(bounds));
    terminateReturn(function, block);
    bool rejected = false;
    try {
        (void)analyze(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

} // namespace

void testParameterForwardAndMove() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t p = addParameter(function, "p", true, true);
    const std::uint32_t q = addLocal(function, "q", true, true);
    const std::uint32_t block = addBlock(function);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "consume";
    call.dest = q;
    call.arguments = {p};
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);

    MirProgram moved;
    MirFunction& mf = addFunction(moved);
    const std::uint32_t mp = addParameter(mf, "p", true, true);
    const std::uint32_t mq = addLocal(mf, "q", true, true);
    const std::uint32_t mz = addLocal(mf, "z", true, true);
    const std::uint32_t b = addBlock(mf);
    emit(mf, b, moveInst(mq, mp));
    emit(mf, b, moveInst(mz, mp));
    terminateReturn(mf, b);
    assert(countCode(analyze(moved), "E0402") == 1);
}

void testMutableCallResultAlias() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t p = addLocal(function, "p", true, true);
    const std::uint32_t result = addLocal(function, "result", true, true);
    const std::uint32_t read = addLocal(function, "read");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(p, localPlace(x), true));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "g";
    call.dest = result;
    call.arguments = {p};
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    emit(function, block, copyInst(read, x));
    const std::uint32_t used = addLocal(function, "used", true, true);
    emit(function, block, copyInst(used, result));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 1);
    assert(!report.outlives.empty());
}

void testDisjointChildReborrows() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t first = addLocal(function, "first", true, true);
    const std::uint32_t second = addLocal(function, "second", true, true);
    const std::uint32_t tmp = addLocal(function, "tmp", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirPlace field0 = derefPlace(parent, true);
    field0.projections.push_back(MirProjection{MirProjection::Kind::Field, 0, 0, 0});
    MirPlace field1 = derefPlace(parent, true);
    field1.projections.push_back(MirProjection{MirProjection::Kind::Field, 1, 0, 0});
    MirInst c1 = borrowInst(first, field0, true);
    c1.reborrow = true;
    emit(function, block, std::move(c1));
    MirInst c2 = borrowInst(second, field1, true);
    c2.reborrow = true;
    emit(function, block, std::move(c2));
    emit(function, block, moveInst(tmp, first));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 0);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testSharedChildParentRead() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true);
    const std::uint32_t tmp = addLocal(function, "tmp");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), false);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    MirInst read = copyInst(tmp, tmp);
    read.source_place = derefPlace(parent, true);
    emit(function, block, std::move(read));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 0);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testStaticBorrowVerified() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Static;
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, staticPlace(0), false));
    terminateReturn(function, block, r);
    langc::mir::verifyInitialization(program);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testBoundsInitialization() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    function.locals[array].parameter = true;
    function.parameters.push_back(array);
    const std::uint32_t index = addParameter(function, "index");
    const std::uint32_t length = addParameter(function, "length");
    const std::uint32_t block = addBlock(function);
    MirInst check;
    check.kind = MirInst::Kind::BoundsCheck;
    check.source_place = localPlace(array);
    check.bounds_index = index;
    check.bounds_length = length;
    check.bounds_proof = 9999;
    check.span = span(30, 31);
    emit(function, block, std::move(check));
    terminateReturn(function, block);
    assert(langc::analysis::analyzeInitialization(program, false).diagnostics.empty());

    MirProgram uninitialized;
    MirFunction& uf = addFunction(uninitialized);
    const std::uint32_t ua = addLocal(uf, "array", false, false, false, true, 4);
    const std::uint32_t ui = addLocal(uf, "index");
    const std::uint32_t ul = addLocal(uf, "length");
    const std::uint32_t ub = addBlock(uf);
    MirInst bad;
    bad.kind = MirInst::Kind::BoundsCheck;
    bad.source_place = localPlace(ua);
    bad.bounds_index = ui;
    bad.bounds_length = ul;
    bad.bounds_proof = 9999;
    bad.span = span(50, 51);
    emit(uf, ub, std::move(bad));
    terminateReturn(uf, ub);
    const auto init_report = langc::analysis::analyzeInitialization(uninitialized, false);
    std::size_t e0401 = 0;
    for (const auto& diagnostic : init_report.diagnostics) {
        if (diagnostic.code == "E0401") {
            ++e0401;
        }
    }
    assert(e0401 >= 3);
}

void testFatCarrierAcrossControlFlow() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t fat = addLocal(function, "fat", true, false, true);
    const std::uint32_t copy = addLocal(function, "copy", true, false, true);
    const std::uint32_t condition = addLocal(function, "condition");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t left = addBlock(function);
    const std::uint32_t right = addBlock(function);
    const std::uint32_t exit = addBlock(function);
    MirInst slice = borrowInst(fat, localPlace(array), false);
    slice.slice_coercion = true;
    slice.slice_length = 4;
    emit(function, entry, std::move(slice));
    emit(function, entry, copyInst(copy, fat));
    terminateBranch(function, entry, condition, left, right);
    MirInst l = copyInst(fat, copy);
    emit(function, left, std::move(l));
    terminateJump(function, left, exit);
    MirInst r = copyInst(fat, copy);
    emit(function, right, std::move(r));
    terminateJump(function, right, exit);
    terminateReturn(function, exit);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0405") == 0);
    assert(report.carriers == 2);
    bool region_spans_branches = false;
    for (const langc::analysis::Loan& loan : report.loans) {
        if (loan.carrier == fat) {
            const auto& points = report.regions[loan.region].points;
            region_spans_branches =
                points.count(entry) != 0 && points.count(left) != 0 && points.count(right) != 0;
        }
    }
    assert(region_spans_branches);
}

void testBoundsReferenceIndexRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    function.locals[array].parameter = true;
    function.parameters.push_back(array);
    const std::uint32_t index = addLocal(function, "index", true);
    function.locals[index].parameter = true;
    function.parameters.push_back(index);
    const std::uint32_t length = addParameter(function, "length");
    const std::uint32_t block = addBlock(function);
    MirInst bounds;
    bounds.kind = MirInst::Kind::BoundsCheck;
    bounds.source_place = localPlace(array);
    bounds.bounds_index = index;
    bounds.bounds_length = length;
    bounds.bounds_proof = 9999;
    bounds.span = span(60, 61);
    emit(function, block, std::move(bounds));
    terminateReturn(function, block);
    bool rejected = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

void testReturnKindMismatchRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.result_mutable_reference = true;
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    terminateReturn(function, block, r);
    assert(countCode(analyze(program), "E0405") == 1);
    bool rejected = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

void testFatCarrierReturnAndStorageDead() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.result_fat_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Static;
    const std::uint32_t fat = addLocal(function, "fat", true, false, true);
    const std::uint32_t copy = addLocal(function, "copy", true, false, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(fat, staticPlace(0), false));
    emit(function, block, copyInst(copy, fat));
    emit(function, block, storageDeadInst(fat));
    terminateReturn(function, block, copy);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0405") == 0);
    assert(report.carriers == 2);
}

void testPipelineVerifierClean() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    function.locals[array].parameter = true;
    function.parameters.push_back(array);
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(array), false));
    terminateReturn(function, block);
    langc::mir::verifyInitialization(program);
    assert(langc::analysis::analyzeInitialization(program, false).diagnostics.empty());
    assert(countCode(analyze(program), "E0404") == 0);
}

void testCopyWriteThroughSharedReferenceConflicts() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    MirInst store;
    store.kind = MirInst::Kind::Copy;
    store.lhs = y;
    store.dest = kNoValue;
    store.source_place = localPlace(y);
    store.dest_place = derefPlace(r, false);
    store.span = span(40, 41);
    emit(function, block, std::move(store));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testSliceOutlivesArray() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, storageLiveInst(array));
    emit(function, block, borrowInst(slice, localPlace(array), false));
    emit(function, block, storageDeadInst(array));
    emit(function, block, copyInst(array, slice));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") >= 1);
}

void testFatThroughCallAndRegion() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t arg = addLocal(function, "arg", true, false, true);
    const std::uint32_t result = addLocal(function, "result", true, false, true);
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(arg, localPlace(array), false));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {arg};
    call.dest = result;
    call.span = span(50, 51);
    emit(function, block, std::move(call));
    emit(function, block, copyInst(y, result));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 0);
    assert(report.regions.size() == report.loans.size());
    assert(!report.outlives.empty());
    bool found = false;
    for (const langc::analysis::Loan& loan : report.loans) {
        if (loan.carrier == result) {
            found = true;
            assert(report.regions[loan.region].points.count(block) != 0);
        }
    }
    assert(found);
}

void testCrossBlockCallRegion() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t borrowed = addLocal(function, "borrowed", true);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t first = addBlock(function);
    const std::uint32_t second = addBlock(function);
    emit(function, first, borrowInst(borrowed, localPlace(array), false));
    terminateJump(function, first, second);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {borrowed};
    call.dest = result;
    call.span = span(50, 51);
    emit(function, second, std::move(call));
    emit(function, second, copyInst(y, result));
    terminateReturn(function, second);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0405") == 0);
    assert(!report.outlives.empty());
}

void testDisjointBaseReferenceAccess() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t m = addLocal(function, "m", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, borrowInst(m, localPlace(y), true));
    emit(function, block, copyInst(out, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testDisjointParentFieldAccess() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t moved = addLocal(function, "moved", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    emit(function, block, borrowInst(child, derefFieldPlace(parent, true, 0), true));
    MirInst store;
    store.kind = MirInst::Kind::Move;
    store.source_place = localPlace(y);
    store.dest_place = derefFieldPlace(parent, true, 1);
    store.span = span(30, 31);
    emit(function, block, std::move(store));
    emit(function, block, moveInst(moved, child));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 0);
}

void testReadDisjointParentField() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t moved = addLocal(function, "moved", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    emit(function, block, borrowInst(child, derefFieldPlace(parent, true, 0), true));
    MirInst load = copyInst(out, out);
    load.source_place = derefFieldPlace(parent, true, 1);
    emit(function, block, std::move(load));
    emit(function, block, moveInst(moved, child));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0407") == 0);
}

void testCopyWriteThroughMutableReferenceAccepted() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), true));
    MirInst store = copyInst(y, y);
    store.source_place = derefPlace(r, true);
    store.dest_place = derefPlace(r, true);
    emit(function, block, std::move(store));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testSliceProjectionCoercion() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, localPlace(array), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 4;
    emit(function, block, std::move(borrow));
    emit(function, block, copyInst(out, slice));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(report.diagnostics.empty());
    bool found = false;
    for (const langc::analysis::Loan& loan : report.loans) {
        if (loan.carrier == slice) {
            found = true;
            assert(loan.place.projections.empty());
            assert(loan.place.local == array);
            assert(!report.regions[loan.region].points.empty());
            assert(report.regions[loan.region].points.count(block) != 0);
        }
    }
    assert(found);
}

void testRegionOutlivesClosure() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t r1 = addLocal(function, "r1", true);
    const std::uint32_t r2 = addLocal(function, "r2", true);
    const std::uint32_t r3 = addLocal(function, "r3", true);
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(array), false));
    MirInst first;
    first.kind = MirInst::Kind::Call;
    first.callee = "identity";
    first.arguments = {a};
    first.dest = r1;
    first.span = span(50, 51);
    emit(function, block, std::move(first));
    MirInst second;
    second.kind = MirInst::Kind::Call;
    second.callee = "identity";
    second.arguments = {r1};
    second.dest = r2;
    second.span = span(52, 53);
    emit(function, block, std::move(second));
    MirInst third;
    third.kind = MirInst::Kind::Call;
    third.callee = "identity";
    third.arguments = {r2};
    third.dest = r3;
    third.span = span(54, 55);
    emit(function, block, std::move(third));
    emit(function, block, copyInst(y, r3));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    const std::uint32_t base = report.loans[0].region;
    const std::uint32_t outer = report.loans[2].region;
    bool transitive = false;
    for (const auto& [shorter, longer] : report.outlives) {
        if (shorter == outer && longer == base) {
            transitive = true;
        }
    }
    assert(transitive);
    assert(countCode(report, "E0405") == 0);
    assert(report.outlives.size() >= 5);
    std::set<std::pair<std::uint32_t, std::uint32_t>> unique(report.outlives.begin(),
                                                             report.outlives.end());
    assert(unique.size() == report.outlives.size());
    const BorrowReport again = analyze(program);
    assert(again.constraints.size() == report.constraints.size());
    assert(again.outlives.size() == report.outlives.size());
}

void testSliceWholeArrayConflict() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t keep = addLocal(function, "keep", true, false, true);
    const std::uint32_t m = addLocal(function, "m", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, localPlace(array), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 4;
    emit(function, block, std::move(borrow));
    emit(function, block, copyInst(keep, slice));
    emit(function, block, borrowInst(m, indexPlace(array, false, 1), true));
    emit(function, block, copyInst(out, keep));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testSliceElementCoercionRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t array = addLocal(function, "array", false, false, false, true, 4);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, indexPlace(array, false, 0), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 4;
    emit(function, block, std::move(borrow));
    terminateReturn(function, block);
    bool threw = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testMovedReferenceStorageDeadAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t q = addLocal(function, "q", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, moveInst(q, r));
    emit(function, block, storageDeadInst(r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0402") == 0);
    assert(countCode(analyze(program), "E0407") == 0);
}

void testReborrowParentStorageDeadAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t parent = addLocal(function, "parent", true, true);
    const std::uint32_t child = addLocal(function, "child", true, true);
    const std::uint32_t out = addLocal(function, "out", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(parent, localPlace(x), true));
    MirInst reborrow = borrowInst(child, derefPlace(parent, true), true);
    reborrow.reborrow = true;
    emit(function, block, std::move(reborrow));
    emit(function, block, storageDeadInst(parent));
    emit(function, block, moveInst(out, child));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 0);
    assert(countCode(analyze(program), "E0407") == 0);
}

void testStorageDeadReturnRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, storageDeadInst(r));
    terminateReturn(function, block, r);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testRegionsArePerFunction() {
    MirProgram program;
    MirFunction& first = addFunction(program, "first");
    const std::uint32_t array = addLocal(first, "array", false, false, false, true, 4);
    const std::uint32_t r = addLocal(first, "r", true);
    const std::uint32_t result = addLocal(first, "result", true);
    const std::uint32_t out = addLocal(first, "out");
    const std::uint32_t b0 = addBlock(first);
    emit(first, b0, borrowInst(r, localPlace(array), false));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {r};
    call.dest = result;
    call.span = span(40, 41);
    emit(first, b0, std::move(call));
    emit(first, b0, copyInst(out, result));
    terminateReturn(first, b0);
    MirFunction& second = addFunction(program, "second");
    const std::uint32_t block = addBlock(second);
    terminateReturn(second, block);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testProjectedMoveMarksSourceMoved() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t s = addLocal(function, "s", true, true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), true));
    emit(function, block, borrowInst(s, localPlace(y), true));
    MirInst store;
    store.kind = MirInst::Kind::Move;
    store.source_place = localPlace(s);
    store.dest_place = derefPlace(r, true);
    store.span = span(30, 31);
    emit(function, block, std::move(store));
    emit(function, block, moveInst(x, s));
    terminateReturn(function, block);
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0402") == 1);
    assert(!report.diagnostics.front().labels.empty());
}

void testCallResultJoinKeepsAllReferents() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition");
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t out2 = addLocal(function, "out2", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t left = addBlock(function);
    const std::uint32_t right = addBlock(function);
    const std::uint32_t join = addBlock(function);
    terminateBranch(function, entry, condition, left, right);
    emit(function, left, borrowInst(r, localPlace(x), false));
    terminateJump(function, left, join);
    emit(function, right, borrowInst(r, localPlace(y), false));
    terminateJump(function, right, join);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {r};
    call.dest = result;
    call.span = span(40, 41);
    emit(function, join, std::move(call));
    emit(function, join, copyInst(out, result));
    emit(function, join, copyInst(y, x));
    emit(function, join, copyInst(out2, out));
    terminateReturn(function, join);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testCallResultJoinReferentDeath() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition");
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t out2 = addLocal(function, "out2", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t left = addBlock(function);
    const std::uint32_t right = addBlock(function);
    const std::uint32_t join = addBlock(function);
    terminateBranch(function, entry, condition, left, right);
    emit(function, left, borrowInst(r, localPlace(x), false));
    terminateJump(function, left, join);
    emit(function, right, borrowInst(r, localPlace(y), false));
    terminateJump(function, right, join);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {r};
    call.dest = result;
    call.span = span(40, 41);
    emit(function, join, std::move(call));
    emit(function, join, copyInst(out, result));
    emit(function, join, storageDeadInst(y));
    emit(function, join, copyInst(out2, out));
    terminateReturn(function, join);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testParameterCallResultReturnAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Parameter;
    function.return_lifetime_parameter = 0;
    const std::uint32_t param = addLocal(function, "param", true);
    function.locals[param].parameter = true;
    function.parameters.push_back(param);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t block = addBlock(function);
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {param};
    call.dest = result;
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    terminateReturn(function, block, result);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testStaticCallResultReturnAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    function.result_is_reference = true;
    function.return_lifetime = langc::mir::ReturnLifetime::Static;
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t result = addLocal(function, "result", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, staticPlace(0), false));
    MirInst call;
    call.kind = MirInst::Kind::Call;
    call.callee = "identity";
    call.arguments = {r};
    call.dest = result;
    call.span = span(40, 41);
    emit(function, block, std::move(call));
    terminateReturn(function, block, result);
    assert(countCode(analyze(program), "E0405") == 0);
}

void testProjectedCopyKeepsSourceCarrier() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t b = addLocal(function, "b", true, true);
    const std::uint32_t c = addLocal(function, "c", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), false));
    emit(function, block, borrowInst(b, localPlace(y), true));
    MirInst store = copyInst(a, a);
    store.dest_place = derefPlace(b, true);
    emit(function, block, std::move(store));
    emit(function, block, storageDeadInst(x));
    MirInst load = copyInst(c, b);
    load.source_place = derefPlace(b, false);
    emit(function, block, std::move(load));
    emit(function, block, copyInst(out, c));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testMoveFromDerefDoesNotMoveCarrier() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(r, localPlace(x), true));
    MirInst move;
    move.kind = MirInst::Kind::Move;
    move.source_place = derefPlace(r, true);
    move.dest_place = localPlace(out);
    move.span = span(30, 31);
    emit(function, block, std::move(move));
    emit(function, block, copyInst(x, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0402") == 0);
}

void testNestedReferenceReloadProvenance() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t b = addLocal(function, "b", true);
    const std::uint32_t c = addLocal(function, "c", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), false));
    emit(function, block, copyInst(y, a));
    emit(function, block, borrowInst(b, localPlace(y), false));
    MirInst load = copyInst(c, b);
    load.source_place = derefPlace(b, false);
    emit(function, block, std::move(load));
    emit(function, block, storageDeadInst(x));
    emit(function, block, copyInst(out, c));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testProjectedMoveStorePropagatesReferenceLoans() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t a = addLocal(function, "a", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t b = addLocal(function, "b", true, true);
    const std::uint32_t c = addLocal(function, "c", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(a, localPlace(x), false));
    emit(function, block, borrowInst(b, localPlace(y), true));
    MirInst store;
    store.kind = MirInst::Kind::Move;
    store.source_place = localPlace(a);
    store.dest_place = derefPlace(b, true);
    store.span = span(50, 51);
    emit(function, block, std::move(store));
    emit(function, block, storageDeadInst(x));
    MirInst load = copyInst(c, b);
    load.source_place = derefPlace(b, false);
    emit(function, block, std::move(load));
    emit(function, block, copyInst(out, c));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0405") == 1);
}

void testBranchConditionReadConflicts() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t b = addLocal(function, "b");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t then_block = addBlock(function);
    const std::uint32_t exit = addBlock(function);
    emit(function, entry, borrowInst(r, localPlace(b), true));
    terminateBranch(function, entry, b, then_block, exit);
    emit(function, then_block, moveInst(out, r));
    terminateJump(function, then_block, exit);
    terminateReturn(function, exit);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testBranchConditionAfterLoanLastUse() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true, true);
    const std::uint32_t value = addLocal(function, "value");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t then_block = addBlock(function);
    const std::uint32_t exit = addBlock(function);
    emit(function, entry, borrowInst(r, localPlace(x), true));
    MirInst store = copyInst(value, r);
    store.dest_place = derefPlace(r, true);
    emit(function, entry, std::move(store));
    terminateBranch(function, entry, x, then_block, exit);
    terminateJump(function, then_block, exit);
    terminateReturn(function, exit);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testCarrierWriteConflict(MirInst::Kind kind) {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t w = addLocal(function, "w");
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t q = addLocal(function, "q", true, true);
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(q, localPlace(y), true));
    if (kind == MirInst::Kind::Copy) {
        emit(function, block, copyInst(y, r));
    } else if (kind == MirInst::Kind::Move) {
        MirInst move;
        move.kind = MirInst::Kind::Move;
        move.source_place = localPlace(r);
        move.dest_place = localPlace(y);
        move.span = span(30, 31);
        emit(function, block, std::move(move));
    } else if (kind == MirInst::Kind::BorrowShared) {
        emit(function, block, borrowInst(y, localPlace(w), false));
    } else {
        MirInst call;
        call.kind = MirInst::Kind::Call;
        call.callee = "make";
        call.dest = y;
        call.span = span(30, 31);
        emit(function, block, std::move(call));
    }
    MirInst load = copyInst(out, q);
    load.source_place = derefPlace(q, true);
    load.span = span(40, 41);
    emit(function, block, std::move(load));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testSharedLoanCarrierWriteConflict() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t q = addLocal(function, "q", true);
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(q, localPlace(y), false));
    emit(function, block, copyInst(y, r));
    MirInst load = copyInst(out, q);
    load.source_place = derefPlace(q, false);
    load.span = span(40, 41);
    emit(function, block, std::move(load));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 1);
}

void testCarrierWriteAfterLastUseAllowed() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t q = addLocal(function, "q", true, true);
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, borrowInst(q, localPlace(y), true));
    MirInst load = copyInst(out, q);
    load.source_place = derefPlace(q, true);
    load.span = span(40, 41);
    emit(function, block, std::move(load));
    emit(function, block, copyInst(y, r));
    terminateReturn(function, block);
    assert(countCode(analyze(program), "E0404") == 0);
}

void testCopyIntoBorrowedCarrierConflicts() {
    testCarrierWriteConflict(MirInst::Kind::Copy);
}
void testMoveIntoBorrowedCarrierConflicts() {
    testCarrierWriteConflict(MirInst::Kind::Move);
}
void testBorrowIntoBorrowedCarrierConflicts() {
    testCarrierWriteConflict(MirInst::Kind::BorrowShared);
}
void testCallIntoBorrowedCarrierConflicts() {
    testCarrierWriteConflict(MirInst::Kind::Call);
}

void testPipelineBorrowConflict() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t r = addLocal(function, "r", true);
    const std::uint32_t m = addLocal(function, "m", true, true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    emit(function, block, initialize(x));
    emit(function, block, borrowInst(r, localPlace(x), false));
    emit(function, block, borrowInst(m, localPlace(x), true));
    emit(function, block, copyInst(out, r));
    terminateReturn(function, block);
    langc::mir::verifyInitialization(program);
    const auto init = langc::analysis::analyzeInitialization(program, false);
    assert(init.diagnostics.empty());
    const BorrowReport report = analyze(program);
    assert(countCode(report, "E0404") == 1);
}

void testStaticSliceCoercionRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t slice = addLocal(function, "slice", true, false, true);
    const std::uint32_t block = addBlock(function);
    MirInst borrow = borrowInst(slice, staticPlace(3), false);
    borrow.slice_coercion = true;
    borrow.slice_length = 4;
    emit(function, block, std::move(borrow));
    terminateReturn(function, block);
    bool threw = false;
    try {
        langc::mir::verifyInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

int main() {
    testSharedSharedAllowed();
    testSharedMutableConflict();
    testMutableMutableConflict();
    testReadWhileMutableLoanLive();
    testLastUseNllAllowsWrite();
    testDisjointFieldsAllowed();
    testSameFieldConflicts();
    testDynamicIndexOverlapsConstant();
    testConstantIndicesDisjoint();
    testMutableReborrowAndSuspension();
    testReborrowParentResumesAfterLastUse();
    testSharedParentCannotReborrowMutable();
    testReferenceCannotOutliveStorage();
    testLocalReferenceReturnRejected();
    testParameterReferenceReturnAllowed();
    testStaticReferenceReturnAllowed();
    testSliceCoercionCarrier();
    testSliceCoercionLengthMismatch();
    testDropWhileBorrowedRejected();
    testMoveWhileBorrowedRejected();
    testCallHoldsReference();
    testBranchLastUseNll();
    testLoopBackedgeKeepsLoanLive();
    testCarrierCount();
    testParameterReborrowReturnAllowed();
    testReborrowNonReferenceRejected();
    testBoundsCheckAccepted();
    testBoundsCheckReadsBase();
    testBoundsCheckVerifier();
    testMutableReferenceCannotBeCopied();
    testSecondLiveReborrowRejected();
    testSharedReborrowsCoexist();
    testWriteThroughSharedReferenceConflicts();
    testReborrowWithoutDerefRejected();
    testCallResultCannotEscapeLocally();
    testBoundsCheckOperandRangeRejected();
    testMutableReborrowChildAccessAllowed();
    testCallResultInheritsArgumentLoan();
    testMutableCallArgumentConsumed();
    testMovedReferenceReborrowRejected();
    testParameterForwardAndMove();
    testMutableCallResultAlias();
    testDisjointChildReborrows();
    testSharedChildParentRead();
    testStaticBorrowVerified();
    testBoundsInitialization();
    testFatCarrierAcrossControlFlow();
    testBoundsReferenceIndexRejected();
    testReturnKindMismatchRejected();
    testFatCarrierReturnAndStorageDead();
    testPipelineVerifierClean();
    testCopyWriteThroughSharedReferenceConflicts();
    testSliceOutlivesArray();
    testFatThroughCallAndRegion();
    testCrossBlockCallRegion();
    testRegionOutlivesClosure();
    testDisjointBaseReferenceAccess();
    testDisjointParentFieldAccess();
    testReadDisjointParentField();
    testCopyWriteThroughMutableReferenceAccepted();
    testSliceProjectionCoercion();
    testSliceWholeArrayConflict();
    testSliceElementCoercionRejected();
    testMovedReferenceStorageDeadAllowed();
    testReborrowParentStorageDeadAllowed();
    testStorageDeadReturnRejected();
    testCallResultJoinKeepsAllReferents();
    testCallResultJoinReferentDeath();
    testParameterCallResultReturnAllowed();
    testStaticCallResultReturnAllowed();
    testProjectedCopyKeepsSourceCarrier();
    testMoveFromDerefDoesNotMoveCarrier();
    testNestedReferenceReloadProvenance();
    testProjectedMoveStorePropagatesReferenceLoans();
    testBranchConditionReadConflicts();
    testBranchConditionAfterLoanLastUse();
    testRegionsArePerFunction();
    testProjectedMoveMarksSourceMoved();
    testPipelineBorrowConflict();
    testStaticSliceCoercionRejected();
    testCopyIntoBorrowedCarrierConflicts();
    testMoveIntoBorrowedCarrierConflicts();
    testBorrowIntoBorrowedCarrierConflicts();
    testCallIntoBorrowedCarrierConflicts();
    testSharedLoanCarrierWriteConflict();
    testCarrierWriteAfterLastUseAllowed();
    return 0;
}
