#include "langc/analysis/ownership.h"
#include "langc/mir/mir.h"
#include "langc/sema/hir.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using langc::analysis::InitializationReport;
using langc::mir::MirBlock;
using langc::mir::MirFunction;
using langc::mir::MirInst;
using langc::mir::MirLocal;
using langc::mir::MirPlace;
using langc::mir::MirProgram;
using langc::mir::MirTerminator;
using langc::sema::TypeKind;

MirFunction& addFunction(MirProgram& program, const std::string& name = "f") {
    program.functions.emplace_back();
    MirFunction& function = program.functions.back();
    function.name = name;
    return function;
}

std::uint32_t addLocal(MirFunction& function, const std::string& name,
                       const bool needs_drop = false, const bool parameter = false,
                       const bool mutable_binding = true) {
    const std::uint32_t id = static_cast<std::uint32_t>(function.locals.size());
    MirLocal local;
    local.id = id;
    local.type = TypeKind::I32;
    local.name = name;
    local.needs_drop = needs_drop;
    local.parameter = parameter;
    local.mutable_binding = mutable_binding;
    function.locals.push_back(local);
    if (parameter) {
        function.parameters.push_back(id);
    }
    return id;
}

std::uint32_t addBlock(MirFunction& function) {
    const std::uint32_t id = static_cast<std::uint32_t>(function.blocks.size());
    function.blocks.emplace_back();
    function.blocks.back().id = id;
    return id;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void terminateJump(MirFunction& function, const std::uint32_t block, const std::uint32_t target) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Jump;
    terminator.target = target;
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
    function.blocks[block].terminator = terminator;
}

void terminateReturn(MirFunction& function, const std::uint32_t block) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Return;
    function.blocks[block].terminator = terminator;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void terminateReturnValue(MirFunction& function, const std::uint32_t block,
                          const std::uint32_t value) {
    MirTerminator terminator;
    terminator.kind = MirTerminator::Kind::Return;
    terminator.has_value = true;
    terminator.value = value;
    function.blocks[block].terminator = terminator;
}

MirInst instruction(const MirInst::Kind kind) {
    MirInst inst;
    inst.kind = kind;
    return inst;
}

MirInst storageLive(const std::uint32_t local) {
    MirInst inst = instruction(MirInst::Kind::StorageLive);
    inst.dest_place.local = local;
    return inst;
}

MirInst storageDead(const std::uint32_t local) {
    MirInst inst = instruction(MirInst::Kind::StorageDead);
    inst.dest_place.local = local;
    return inst;
}

MirPlace localPlace(const std::uint32_t local) {
    MirPlace place;
    place.local = local;
    return place;
}

MirInst initialize(const std::uint32_t local) {
    MirInst inst = instruction(MirInst::Kind::ConstInt);
    inst.dest = local;
    inst.type = TypeKind::I32;
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
MirInst move(const std::uint32_t source, const std::uint32_t destination) {
    MirInst inst = instruction(MirInst::Kind::Move);
    inst.source_place.local = source;
    inst.dest_place.local = destination;
    inst.dest = destination;
    return inst;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
MirInst copy(const std::uint32_t source, const std::uint32_t destination) {
    MirInst inst = instruction(MirInst::Kind::Copy);
    inst.lhs = source;
    inst.dest = destination;
    return inst;
}

bool hasCode(const InitializationReport& report, const std::string& code) {
    for (const auto& diagnostic : report.diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

std::size_t countCode(const InitializationReport& report, const std::string& code) {
    std::size_t count = 0;
    for (const auto& diagnostic : report.diagnostics) {
        if (diagnostic.code == code) {
            ++count;
        }
    }
    return count;
}

struct DropRun {
    std::size_t count = 0;
    std::vector<std::uint32_t> order;
};

DropRun runPath(const MirFunction& function, const std::vector<std::uint32_t>& path) {
    std::vector<bool> flag(function.locals.size(), false);
    for (const MirLocal& local : function.locals) {
        if (local.parameter) {
            flag[local.id] = true;
        }
    }
    DropRun run;
    for (const std::uint32_t block_id : path) {
        for (const MirInst& inst : function.blocks[block_id].instructions) {
            switch (inst.kind) {
            case MirInst::Kind::StorageLive:
            case MirInst::Kind::StorageDead:
                flag[inst.dest_place.local] = false;
                break;
            case MirInst::Kind::Move:
                flag[inst.source_place.local] = false;
                flag[inst.dest_place.local] = true;
                break;
            case MirInst::Kind::Drop:
            case MirInst::Kind::DropIfInitialized:
                if (flag[inst.source_place.local]) {
                    ++run.count;
                    run.order.push_back(inst.source_place.local);
                }
                flag[inst.source_place.local] = false;
                break;
            default:
                if (inst.dest != langc::mir::kNoValue) {
                    flag[inst.dest] = true;
                }
                break;
            }
        }
    }
    return run;
}

void testStraightLineMove() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), move(x, y)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.drop_flags == 2);
    assert(report.inserted_drops == 1);
    const DropRun run = runPath(function, {block});
    assert(run.count == 1);
    assert(run.order == std::vector<std::uint32_t>{y});
}

void testUseAfterMove() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t z = addLocal(function, "z", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), move(x, y), move(x, z)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
    assert(!hasCode(report, "E0401"));
    assert(report.inserted_drops == 0);
}

void testMaybeInitializedRead() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t initialized = addBlock(function);
    const std::uint32_t uninitialized = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x)};
    terminateBranch(function, entry, condition, initialized, uninitialized);
    function.blocks[initialized].instructions = {initialize(x)};
    terminateJump(function, initialized, join);
    terminateJump(function, uninitialized, join);
    function.blocks[join].instructions = {copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0401") == 1);
    assert(!hasCode(report, "E0402"));
}

void testReinitialization() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t z = addLocal(function, "z", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), move(x, y), initialize(x),
                                           move(x, z)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 2);
    const DropRun run = runPath(function, {block});
    assert(run.count == 2);
    assert((run.order == std::vector<std::uint32_t>{z, y}));
}

void testConditionalInitialization() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t initialized = addBlock(function);
    const std::uint32_t skipped = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x)};
    terminateBranch(function, entry, condition, initialized, skipped);
    function.blocks[initialized].instructions = {initialize(x)};
    terminateJump(function, initialized, join);
    terminateJump(function, skipped, join);
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 1);
    assert(function.blocks[join].instructions.back().kind == MirInst::Kind::DropIfInitialized);
    assert(runPath(function, {entry, initialized, join}).count == 1);
    assert(runPath(function, {entry, skipped, join}).count == 0);
}

void testLoopBackedge() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t header = addBlock(function);
    const std::uint32_t body = addBlock(function);
    const std::uint32_t exit = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x), initialize(x)};
    terminateJump(function, entry, header);
    terminateBranch(function, header, condition, body, exit);
    function.blocks[body].instructions = {move(x, y), initialize(x)};
    terminateJump(function, body, header);
    terminateReturn(function, exit);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 3);
    const DropRun looped = runPath(function, {entry, header, body, header, exit});
    assert(looped.count == 2);
    assert((looped.order == std::vector<std::uint32_t>{y, x}));
    const DropRun twice = runPath(function, {entry, header, body, header, body, header, exit});
    assert(twice.count == 3);
    assert((twice.order == std::vector<std::uint32_t>{y, y, x}));
    const DropRun skipped = runPath(function, {entry, header, exit});
    assert(skipped.count == 1);
    assert((skipped.order == std::vector<std::uint32_t>{x}));
}

void testStorageDeadDropsFirst() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), storageDead(x)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 1);
    const DropRun run = runPath(function, {block});
    assert(run.count == 1);
    assert(run.order == std::vector<std::uint32_t>{x});
}

void testParameterDropsReverseOrder() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t first = addLocal(function, "first", true, true);
    const std::uint32_t second = addLocal(function, "second", true, true);
    const std::uint32_t block = addBlock(function);
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 2);
    const DropRun run = runPath(function, {block});
    assert(run.count == 2);
    assert((run.order == std::vector<std::uint32_t>{second, first}));
}

void testImmutableAssignment() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t source = addLocal(function, "source", true, true);
    const std::uint32_t target = addLocal(function, "target", true, false, false);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(target), initialize(target),
                                           move(source, target)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0409") == 1);
}

void testPartialMove() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true, true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t block = addBlock(function);
    MirInst partial = move(x, y);
    partial.source_place.projections.push_back({langc::mir::MirProjection::Kind::Field, 0});
    function.blocks[block].instructions = {partial};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0403") == 1);
}

void testProjectedMoveConsumesSource() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t source = addLocal(function, "source", true);
    const std::uint32_t reference = addLocal(function, "reference", false, false);
    function.locals[reference].reference = true;
    const std::uint32_t target = addLocal(function, "target");
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {initialize(source)};
    MirInst borrow;
    borrow.kind = MirInst::Kind::BorrowMutable;
    borrow.dest = reference;
    borrow.source_place = localPlace(source);
    function.blocks[block].instructions.push_back(borrow);
    MirInst store = move(source, source);
    store.source_place = localPlace(source);
    store.dest_place = localPlace(reference);
    store.dest_place.projections.push_back({langc::mir::MirProjection::Kind::DerefMutableRef, 0});
    function.blocks[block].instructions.push_back(store);
    function.blocks[block].instructions.push_back(copy(target, source));
    terminateReturn(function, block);
    const InitializationReport report = langc::analysis::analyzeInitialization(program, false);
    assert(countCode(report, "E0401") == 1);
}

void testIdempotentDropElaboration() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x)};
    terminateReturn(function, block);

    const InitializationReport first = langc::analysis::analyzeInitialization(program);
    assert(first.diagnostics.empty());
    assert(first.inserted_drops == 1);
    const std::size_t instructions = function.blocks[block].instructions.size();
    const InitializationReport second = langc::analysis::analyzeInitialization(program);
    assert(second.diagnostics.empty());
    assert(second.inserted_drops == 0);
    assert(function.blocks[block].instructions.size() == instructions);
}

void testUnreachableBlockIgnored() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t dead = addBlock(function);
    terminateReturn(function, entry);
    function.blocks[dead].instructions = {copy(x, out)};
    terminateReturn(function, dead);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 0);
}

void testTerminatorReads() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), move(x, y)};
    terminateReturnValue(function, block, x);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
    assert(report.inserted_drops == 0);
}

void testBranchConditionRead() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t left = addBlock(function);
    const std::uint32_t right = addBlock(function);
    function.blocks[entry].instructions = {move(condition, y)};
    terminateBranch(function, entry, condition, left, right);
    terminateReturn(function, left);
    terminateReturn(function, right);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
}

void testReturnValueNotDropped() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x)};
    terminateReturnValue(function, block, x);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 0);
    const DropRun run = runPath(function, {block});
    assert(run.count == 0);
}

void testOverwriteAfterRead() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    MirInst add = instruction(MirInst::Kind::Binary);
    add.dest = x;
    add.lhs = x;
    add.rhs = x;
    add.type = TypeKind::I32;
    function.blocks[block].instructions = {storageLive(x), initialize(x), add};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.inserted_drops == 2);
    const std::vector<MirInst>& instructions = function.blocks[block].instructions;
    assert(instructions[0].kind == MirInst::Kind::StorageLive);
    assert(instructions[1].kind == MirInst::Kind::ConstInt);
    assert(instructions[2].kind == MirInst::Kind::Binary);
    assert(instructions[3].kind == MirInst::Kind::Drop);
    assert(instructions[4].kind == MirInst::Kind::Move);
    const std::uint32_t temporary = instructions[2].dest;
    assert(temporary != x);
    assert(function.locals[temporary].needs_drop);
    const DropRun run = runPath(function, {block});
    assert(run.count == 2);
    assert((run.order == std::vector<std::uint32_t>{x, x}));
}

void testDropIfPreservesUninitialized() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t initialized = addBlock(function);
    const std::uint32_t skipped = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x)};
    terminateBranch(function, entry, condition, initialized, skipped);
    function.blocks[initialized].instructions = {initialize(x)};
    terminateJump(function, initialized, join);
    terminateJump(function, skipped, join);
    MirInst conditional = instruction(MirInst::Kind::DropIfInitialized);
    conditional.source_place.local = x;
    function.blocks[join].instructions = {conditional, copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0401") == 1);
    assert(countCode(report, "E0402") == 0);
}

void testVerifierRejectsMissingDrop() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x)};
    terminateReturn(function, block);
    function.drops_elaborated = true;

    bool threw = false;
    try {
        (void)langc::analysis::analyzeInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testMoveOriginLabel() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t out = addLocal(function, "out", false);
    const std::uint32_t block = addBlock(function);
    MirInst move_x = move(x, y);
    move_x.span = {10, 20};
    function.blocks[block].instructions = {storageLive(x), initialize(x), move_x, copy(x, out)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.size() == 1);
    assert(report.diagnostics[0].code == "E0402");
    assert(report.diagnostics[0].labels.size() == 1);
    assert(report.diagnostics[0].labels[0].span.byte_start == 10);
    assert(report.diagnostics[0].labels[0].span.byte_end == 20);
}

void testDropFlags() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t parameter = addLocal(function, "parameter", true, true);
    const std::uint32_t local = addLocal(function, "local", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(local), initialize(local)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(report.diagnostics.empty());
    assert(report.drop_flags == 2);
    assert(report.flags.size() == 2);
    assert(report.flags[0].local == parameter && report.flags[0].parameter_initialized);
    assert(report.flags[1].local == local && !report.flags[1].parameter_initialized);
    assert(report.inserted_drops == 2);
    const DropRun run = runPath(function, {block});
    assert(run.count == 2);
    assert((run.order == std::vector<std::uint32_t>{local, parameter}));
}

void testMaybeInitializedNotes() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t out = addLocal(function, "out", true);
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t initialized = addBlock(function);
    const std::uint32_t skipped = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x)};
    terminateBranch(function, entry, condition, initialized, skipped);
    function.blocks[initialized].instructions = {initialize(x)};
    terminateJump(function, initialized, join);
    terminateJump(function, skipped, join);
    function.blocks[join].instructions = {copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0401") == 1);
    bool named = false;
    for (const std::string& note : report.diagnostics[0].notes) {
        if (note.find("incoming edge from block") != std::string::npos) {
            named = true;
        }
    }
    assert(named);
}

void testVerifierRejectsMissingStorageDeadDrop() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), storageDead(x)};
    terminateReturn(function, block);
    function.drops_elaborated = true;

    bool threw = false;
    try {
        (void)langc::analysis::analyzeInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testImmutableWriteKinds() {
    MirProgram program;
    {
        MirFunction& function = addFunction(program, "immutable_const");
        const std::uint32_t target = addLocal(function, "target", false, false, false);
        const std::uint32_t block = addBlock(function);
        function.blocks[block].instructions = {initialize(target), initialize(target)};
        terminateReturn(function, block);
    }
    {
        MirFunction& function = addFunction(program, "immutable_copy");
        const std::uint32_t source = addLocal(function, "source");
        const std::uint32_t target = addLocal(function, "target", false, false, false);
        const std::uint32_t block = addBlock(function);
        function.blocks[block].instructions = {initialize(source), initialize(target),
                                               copy(source, target)};
        terminateReturn(function, block);
    }
    {
        MirFunction& function = addFunction(program, "immutable_binary");
        const std::uint32_t source = addLocal(function, "source");
        const std::uint32_t target = addLocal(function, "target", false, false, false);
        const std::uint32_t block = addBlock(function);
        MirInst binary = instruction(MirInst::Kind::Binary);
        binary.dest = target;
        binary.lhs = source;
        binary.rhs = source;
        binary.type = TypeKind::I32;
        function.blocks[block].instructions = {initialize(source), initialize(target), binary};
        terminateReturn(function, block);
    }
    {
        MirFunction& function = addFunction(program, "immutable_call");
        const std::uint32_t source = addLocal(function, "source");
        const std::uint32_t target = addLocal(function, "target", false, false, false);
        const std::uint32_t block = addBlock(function);
        MirInst call = instruction(MirInst::Kind::Call);
        call.dest = target;
        call.type = TypeKind::I32;
        call.arguments = {source};
        function.blocks[block].instructions = {initialize(source), initialize(target), call};
        terminateReturn(function, block);
    }
    {
        MirFunction& function = addFunction(program, "immutable_move");
        const std::uint32_t source = addLocal(function, "source");
        const std::uint32_t target = addLocal(function, "target", false, false, false);
        const std::uint32_t block = addBlock(function);
        function.blocks[block].instructions = {initialize(source), initialize(target),
                                               move(source, target)};
        terminateReturn(function, block);
    }

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0409") == 5);
}

void testProjectedDropRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    MirInst drop = instruction(MirInst::Kind::Drop);
    drop.source_place.local = x;
    drop.source_place.projections.push_back(langc::mir::MirProjection{});
    function.blocks[block].instructions = {storageLive(x), initialize(x), drop};
    terminateReturn(function, block);

    bool threw = false;
    try {
        (void)langc::analysis::analyzeInitialization(program);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void testDestroyedOriginLabel() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t block = addBlock(function);
    MirInst drop = instruction(MirInst::Kind::Drop);
    drop.source_place.local = x;
    drop.span = {30, 40};
    function.blocks[block].instructions = {storageLive(x), initialize(x), drop, copy(x, out)};
    terminateReturn(function, block);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
    assert(report.diagnostics[0].labels.size() == 1);
    assert(report.diagnostics[0].labels[0].message == "value destroyed here");
    assert(report.diagnostics[0].labels[0].span.byte_start == 30);
    assert(report.diagnostics[0].labels[0].span.byte_end == 40);
}

void testMaybeMovedOriginLabel() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t moved = addBlock(function);
    const std::uint32_t skipped = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x)};
    terminateBranch(function, entry, condition, moved, skipped);
    MirInst moved_x = move(x, y);
    moved_x.span = {10, 20};
    function.blocks[moved].instructions = {initialize(x), moved_x};
    terminateJump(function, moved, join);
    terminateJump(function, skipped, join);
    function.blocks[join].instructions = {copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0401") == 1);
    assert(report.diagnostics[0].message == "`x` is possibly moved");
    assert(report.diagnostics[0].labels.size() == 1);
    assert(report.diagnostics[0].labels[0].span.byte_start == 10);
    assert(report.diagnostics[0].labels[0].span.byte_end == 20);
    bool saw_moved_note = false;
    for (const std::string& note : report.diagnostics[0].notes) {
        assert(note != "the local is initialized on only some incoming paths");
        if (note == "the local is moved on only some incoming paths") {
            saw_moved_note = true;
        }
    }
    assert(saw_moved_note);
}

void testMovedPredecessorNote() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t moved = addBlock(function);
    const std::uint32_t kept = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x), initialize(x)};
    terminateBranch(function, entry, condition, moved, kept);
    MirInst move_x = move(x, y);
    move_x.span = {10, 20};
    function.blocks[moved].instructions = {move_x};
    terminateJump(function, moved, join);
    terminateJump(function, kept, join);
    function.blocks[join].instructions = {copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
    bool named = false;
    for (const std::string& note : report.diagnostics[0].notes) {
        if (note == "incoming edge from block 1: value moved at [10,20)") {
            named = true;
        }
    }
    assert(named);
}

void testMoveAndDropJoinOrigins() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t condition = addLocal(function, "condition", false, true);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t y = addLocal(function, "y", true);
    const std::uint32_t out = addLocal(function, "out");
    const std::uint32_t entry = addBlock(function);
    const std::uint32_t moved = addBlock(function);
    const std::uint32_t dropped = addBlock(function);
    const std::uint32_t join = addBlock(function);
    function.blocks[entry].instructions = {storageLive(x), initialize(x)};
    terminateBranch(function, entry, condition, moved, dropped);
    MirInst move_x = move(x, y);
    move_x.span = {10, 20};
    function.blocks[moved].instructions = {move_x};
    terminateJump(function, moved, join);
    MirInst drop_x = instruction(MirInst::Kind::Drop);
    drop_x.source_place.local = x;
    drop_x.span = {30, 40};
    function.blocks[dropped].instructions = {drop_x};
    terminateJump(function, dropped, join);
    function.blocks[join].instructions = {copy(x, out)};
    terminateReturn(function, join);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0402") == 1);
    bool moved_note = false;
    bool destroyed_note = false;
    for (const std::string& note : report.diagnostics[0].notes) {
        if (note == "incoming edge from block 1: value moved at [10,20)") {
            moved_note = true;
        }
        if (note == "incoming edge from block 2: value destroyed at [30,40)") {
            destroyed_note = true;
        }
    }
    assert(moved_note);
    assert(destroyed_note);
}

void testLoweredBindingsImmutable() {
    using langc::sema::HirExpr;
    using langc::sema::HirFunction;
    using langc::sema::HirParameter;
    using langc::sema::HirProgram;
    using langc::sema::HirStmt;

    auto integer = [](const std::int32_t value) {
        auto expression = std::make_unique<HirExpr>();
        expression->kind = HirExpr::Kind::Integer;
        expression->type = TypeKind::I32;
        expression->integer = value;
        return expression;
    };

    HirProgram hir;
    HirFunction function;
    function.name = "lowered_param";
    function.file = "lowering.lang";
    function.result = TypeKind::I32;
    function.local_count = 2;
    function.parameters.push_back(HirParameter{"param", TypeKind::I32, {}});
    HirStmt binding;
    binding.kind = HirStmt::Kind::Let;
    binding.local = 1;
    binding.type = TypeKind::I32;
    binding.span = {2, 3};
    binding.expr = integer(1);
    HirStmt overwrite;
    overwrite.kind = HirStmt::Kind::Let;
    overwrite.local = 0;
    overwrite.type = TypeKind::I32;
    overwrite.span = {5, 10};
    overwrite.expr = integer(2);
    auto use = std::make_unique<HirExpr>();
    use->kind = HirExpr::Kind::Local;
    use->type = TypeKind::I32;
    use->local = 1;
    HirStmt returned;
    returned.kind = HirStmt::Kind::Return;
    returned.expr = std::move(use);
    function.body.type = TypeKind::I32;
    function.body.statements.push_back(std::move(binding));
    function.body.statements.push_back(std::move(overwrite));
    function.body.statements.push_back(std::move(returned));
    hir.functions.push_back(std::move(function));

    MirProgram program = langc::mir::lower(hir);
    assert(program.functions.size() == 1);
    assert(program.functions[0].locals.size() >= 2);
    assert(program.functions[0].locals[0].parameter);
    assert(!program.functions[0].locals[0].mutable_binding);
    assert(!program.functions[0].locals[1].mutable_binding);

    const InitializationReport report = langc::analysis::analyzeInitialization(program);
    assert(countCode(report, "E0409") == 1);
    assert(report.diagnostics[0].message == "cannot assign to immutable binding `param`");
    assert(report.diagnostics[0].span.byte_start == 5);
    assert(report.diagnostics[0].span.byte_end == 10);
}

void expectRuntimeError(const MirProgram& program, const std::string& message) {
    bool threw = false;
    try {
        (void)langc::analysis::analyzeInitialization(const_cast<MirProgram&>(program));
    } catch (const std::runtime_error& error) {
        assert(std::string(error.what()) == message);
        threw = true;
    }
    assert(threw);
}

void testVerifierRejectsLiveStorage() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), storageLive(x)};
    terminateReturn(function, block);
    function.drops_elaborated = true;
    expectRuntimeError(program, "MIR StorageLive on a live local");
}

void testVerifierRejectsConditionalDropWithoutInit() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    MirInst drop = instruction(MirInst::Kind::DropIfInitialized);
    drop.source_place.local = x;
    function.blocks[block].instructions = {storageLive(x), drop};
    terminateReturn(function, block);
    function.drops_elaborated = true;
    expectRuntimeError(program, "MIR conditional drop without an initialized path");
}

void testVerifierRejectsMissingOverwriteDrop() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x", true);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageLive(x), initialize(x), initialize(x)};
    terminateReturn(function, block);
    function.drops_elaborated = true;
    expectRuntimeError(program, "MIR missing drop before overwrite");
}

void testParameterMetadataRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    function.locals[x].parameter = true;
    const std::uint32_t block = addBlock(function);
    terminateReturn(function, block);
    expectRuntimeError(program, "MIR parameter metadata is inconsistent");
}

void testStorageLocalRangeRejected() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t block = addBlock(function);
    function.blocks[block].instructions = {storageDead(0)};
    terminateReturn(function, block);
    expectRuntimeError(program, "MIR storage place is not a whole local");
}

void testLegacyCopyOnlyBoundaries() {
    MirProgram program;
    MirFunction& function = addFunction(program);
    const std::uint32_t x = addLocal(function, "x");
    const std::uint32_t block = addBlock(function);
    terminateReturn(function, block);
    (void)x;
    langc::analysis::checkBorrowing(program);
    langc::analysis::checkDrops(program);

    MirInst invalid;
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    invalid.kind = static_cast<MirInst::Kind>(99);
    function.blocks[block].instructions.push_back(invalid);
    bool rejected = false;
    try {
        langc::analysis::checkBorrowing(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    rejected = false;
    try {
        langc::analysis::checkDrops(program);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    MirProgram non_copy;
    MirFunction& function_with_unit = addFunction(non_copy);
    const std::uint32_t unit = addLocal(function_with_unit, "unit_local");
    function_with_unit.locals[unit].type = TypeKind::Unit;
    const std::uint32_t unit_block = addBlock(function_with_unit);
    terminateReturn(function_with_unit, unit_block);
    // M6 replaces the M4 Copy-only borrow boundary; drop checking remains Copy-only.
    langc::analysis::checkBorrowing(non_copy);
    rejected = false;
    try {
        langc::analysis::checkDrops(non_copy);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

} // namespace

int main() {
    testStraightLineMove();
    testTerminatorReads();
    testBranchConditionRead();
    testReturnValueNotDropped();
    testOverwriteAfterRead();
    testDropIfPreservesUninitialized();
    testMoveOriginLabel();
    testDropFlags();
    testMaybeInitializedNotes();
    testVerifierRejectsMissingDrop();
    testVerifierRejectsMissingStorageDeadDrop();
    testVerifierRejectsLiveStorage();
    testVerifierRejectsConditionalDropWithoutInit();
    testVerifierRejectsMissingOverwriteDrop();
    testParameterMetadataRejected();
    testStorageLocalRangeRejected();
    testImmutableWriteKinds();
    testProjectedDropRejected();
    testDestroyedOriginLabel();
    testMovedPredecessorNote();
    testMaybeMovedOriginLabel();
    testMoveAndDropJoinOrigins();
    testLoweredBindingsImmutable();
    testUseAfterMove();
    testMaybeInitializedRead();
    testReinitialization();
    testConditionalInitialization();
    testLoopBackedge();
    testStorageDeadDropsFirst();
    testParameterDropsReverseOrder();
    testImmutableAssignment();
    testPartialMove();
    testProjectedMoveConsumesSource();
    testIdempotentDropElaboration();
    testUnreachableBlockIgnored();
    testLegacyCopyOnlyBoundaries();
    return 0;
}
