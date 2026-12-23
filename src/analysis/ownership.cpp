#include "langc/analysis/ownership.h"
#include "langc/analysis/borrow.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace langc::analysis {
namespace {

constexpr std::uint8_t kUninitialized = 1U;
constexpr std::uint8_t kInitialized = 2U;
constexpr std::uint8_t kMoved = 4U;

struct LocalState {
    std::uint8_t atoms = kUninitialized;
    frontend::Span moved_at;
    bool destroyed = false;
};

using State = std::vector<LocalState>;

bool isScalarType(const sema::TypeKind type) {
    switch (type) {
    case sema::TypeKind::I8:
    case sema::TypeKind::I16:
    case sema::TypeKind::I32:
    case sema::TypeKind::I64:
    case sema::TypeKind::Isize:
    case sema::TypeKind::U8:
    case sema::TypeKind::U16:
    case sema::TypeKind::U32:
    case sema::TypeKind::U64:
    case sema::TypeKind::Usize:
    case sema::TypeKind::F32:
    case sema::TypeKind::F64:
    case sema::TypeKind::Bool:
        return true;
    case sema::TypeKind::Unit:
    case sema::TypeKind::Never:
    case sema::TypeKind::Error:
        return false;
    }
    return false;
}

bool has(const State& state, const std::uint32_t local, const std::uint8_t atom) {
    return local < state.size() && (state[local].atoms & atom) != 0;
}

bool exactlyInitialized(const State& state, const std::uint32_t local) {
    return local < state.size() && state[local].atoms == kInitialized;
}

bool sameState(const State& left, const State& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (left[index].atoms != right[index].atoms ||
            left[index].destroyed != right[index].destroyed ||
            left[index].moved_at.byte_start != right[index].moved_at.byte_start ||
            left[index].moved_at.byte_end != right[index].moved_at.byte_end) {
            return false;
        }
    }
    return true;
}

std::vector<std::uint32_t> successors(const mir::MirBlock& block) {
    std::vector<std::uint32_t> result;
    switch (block.terminator.kind) {
    case mir::MirTerminator::Kind::Jump:
        result.push_back(block.terminator.target);
        break;
    case mir::MirTerminator::Kind::Branch:
        result.push_back(block.terminator.true_target);
        result.push_back(block.terminator.false_target);
        break;
    default:
        break;
    }
    return result;
}

std::vector<std::vector<std::uint32_t>> predecessors(const mir::MirFunction& function) {
    std::vector<std::vector<std::uint32_t>> result(function.blocks.size());
    for (const mir::MirBlock& block : function.blocks) {
        for (const std::uint32_t next : successors(block)) {
            if (next < result.size()) {
                result[next].push_back(block.id);
            }
        }
    }
    return result;
}

bool isWrite(const mir::MirInst& inst) {
    switch (inst.kind) {
    case mir::MirInst::Kind::ConstInt:
    case mir::MirInst::Kind::ConstBool:
    case mir::MirInst::Kind::ConstFloat:
    case mir::MirInst::Kind::Unary:
    case mir::MirInst::Kind::Binary:
    case mir::MirInst::Kind::Call:
    case mir::MirInst::Kind::Copy:
    case mir::MirInst::Kind::Cast:
        return inst.dest != mir::kNoValue;
    default:
        return false;
    }
}

bool hasProjection(const mir::MirPlace& place) {
    return place.root != mir::MirPlace::Root::Local || !place.projections.empty();
}

void writeLocal(State& state, const std::uint32_t local) {
    if (local < state.size()) {
        state[local] = {kInitialized, {}, false};
    }
}

void markMoved(State& state, const std::uint32_t local, const frontend::Span span) {
    if (local < state.size()) {
        state[local].atoms = kMoved;
        state[local].moved_at = span;
        state[local].destroyed = false;
    }
}

void dropLocal(State& state, const std::uint32_t local, const frontend::Span span) {
    if (local >= state.size()) {
        return;
    }
    if ((state[local].atoms & kInitialized) != 0) {
        state[local].atoms =
            static_cast<std::uint8_t>((state[local].atoms & (kUninitialized | kMoved)) | kMoved);
        state[local].moved_at = span;
        state[local].destroyed = true;
    }
}

void applyState(State& state, const mir::MirInst& inst) {
    switch (inst.kind) {
    case mir::MirInst::Kind::Move:
        if (has(state, inst.source_place.local, kInitialized)) {
            markMoved(state, inst.source_place.local, inst.span);
        }
        writeLocal(state, inst.dest_place.local);
        break;
    case mir::MirInst::Kind::StorageLive:
    case mir::MirInst::Kind::StorageDead:
        if (inst.dest_place.local < state.size()) {
            state[inst.dest_place.local] = {kUninitialized, {}, false};
        }
        break;
    case mir::MirInst::Kind::Drop:
    case mir::MirInst::Kind::DropIfInitialized:
        dropLocal(state, inst.source_place.local, inst.span);
        break;
    default:
        if (inst.dest != mir::kNoValue) {
            writeLocal(state, inst.dest);
        }
        break;
    }
}

State merge(std::size_t locals, const State& left, const State& right) {
    if (left.size() != locals) {
        return right;
    }
    if (right.size() != locals) {
        return left;
    }
    State result(locals);
    for (std::size_t index = 0; index < locals; ++index) {
        result[index].atoms = static_cast<std::uint8_t>(left[index].atoms | right[index].atoms);
        if ((left[index].atoms & kMoved) != 0) {
            result[index].moved_at = left[index].moved_at;
            result[index].destroyed = left[index].destroyed;
        } else if ((right[index].atoms & kMoved) != 0) {
            result[index].moved_at = right[index].moved_at;
            result[index].destroyed = right[index].destroyed;
        }
    }
    return result;
}

State entryState(const mir::MirFunction& function) {
    State state(function.locals.size());
    for (const mir::MirLocal& local : function.locals) {
        if (local.parameter && local.id < state.size()) {
            state[local.id] = {kInitialized, {}};
        }
    }
    return state;
}

struct Solution {
    std::vector<State> in;
    std::vector<State> out;
    std::vector<bool> reachable;
};

Solution solve(const mir::MirFunction& function,
               const std::vector<std::vector<std::uint32_t>>& preds) {
    const std::size_t count = function.blocks.size();
    Solution solution{std::vector<State>(count, State(function.locals.size())),
                      std::vector<State>(count, State(function.locals.size())),
                      std::vector<bool>(count, false)};
    std::vector<bool> queued(count, false);
    if (function.entry >= count) {
        return solution;
    }
    // Reverse postorder: in acyclic code each block is processed only after every predecessor,
    // so it is visited once instead of once per predecessor path (deeply nested branches are
    // otherwise exponential).
    std::vector<std::size_t> order(count, count);
    {
        std::vector<bool> visited(count, false);
        std::vector<std::size_t> postorder;
        postorder.reserve(count);
        std::vector<std::pair<std::uint32_t, std::size_t>> stack;
        stack.push_back({function.entry, 0});
        visited[function.entry] = true;
        while (!stack.empty()) {
            auto& [block, next_index] = stack.back();
            const std::vector<std::uint32_t> next = successors(function.blocks[block]);
            if (next_index < next.size()) {
                const std::uint32_t child = next[next_index++];
                if (child < count && !visited[child]) {
                    visited[child] = true;
                    stack.push_back({child, 0});
                }
                continue;
            }
            postorder.push_back(block);
            stack.pop_back();
        }
        for (std::size_t index = 0; index < postorder.size(); ++index) {
            order[postorder[postorder.size() - 1 - index]] = index;
        }
    }
    const auto later_first = [&order](const std::uint32_t left, const std::uint32_t right) {
        return order[left] > order[right];
    };
    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, decltype(later_first)> work(
        later_first);
    solution.in[function.entry] = entryState(function);
    solution.reachable[function.entry] = true;
    work.push(function.entry);
    std::vector<std::vector<State>> seen(count);
    while (!work.empty()) {
        const std::uint32_t id = work.top();
        work.pop();
        queued[id] = false;
        State state = id == function.entry ? entryState(function) : State(function.locals.size());
        bool first = id != function.entry;
        for (const std::uint32_t pred : preds[id]) {
            if (!solution.reachable[pred]) {
                continue;
            }
            state = first ? solution.out[pred]
                          : merge(function.locals.size(), state, solution.out[pred]);
            first = false;
        }
        solution.in[id] = state;
        for (const mir::MirInst& inst : function.blocks[id].instructions) {
            applyState(state, inst);
        }
        // A block that kills initialization can alternate between two states across a loop
        // back edge; reuse the first state seen so the fixpoint terminates.
        const bool repeated =
            std::any_of(seen[id].begin(), seen[id].end(),
                        [&](const State& prior) { return sameState(prior, state); });
        if (repeated) {
            // A block that kills initialization can alternate between two states across a
            // loop back edge. Widen to the union of the states seen, and treat a local that
            // any state shows initialized as initialized so the loop keeps that fixpoint.
            State widened = State(function.locals.size());
            const auto widen = [&widened](const State& from) {
                for (std::size_t index = 0; index < from.size(); ++index) {
                    LocalState& target = widened[index];
                    const std::uint8_t bits = from[index].atoms;
                    target.atoms = static_cast<std::uint8_t>(target.atoms | bits);
                    if ((bits & kInitialized) != 0) {
                        target.atoms = static_cast<std::uint8_t>(target.atoms & ~kUninitialized);
                    }
                    if ((from[index].atoms & kMoved) != 0) {
                        target.moved_at = from[index].moved_at;
                    }
                    target.destroyed = target.destroyed || from[index].destroyed;
                }
            };
            for (const State& prior : seen[id]) {
                widen(prior);
            }
            widen(state);
            state = std::move(widened);
        } else {
            seen[id].push_back(state);
        }
        const bool changed = !sameState(state, solution.out[id]);
        if (changed) {
            solution.out[id] = std::move(state);
        }
        for (const std::uint32_t next : successors(function.blocks[id])) {
            if (next >= count) {
                continue;
            }
            const bool newly_reachable = !solution.reachable[next];
            solution.reachable[next] = true;
            if (!queued[next] && (changed || newly_reachable)) {
                queued[next] = true;
                work.push(next);
            }
        }
    }
    return solution;
}

std::string localName(const mir::MirFunction& function, const std::uint32_t local) {
    if (local < function.locals.size() && !function.locals[local].name.empty()) {
        return function.locals[local].name;
    }
    return "#" + std::to_string(local);
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
void addDiagnostic(InitializationReport& report, std::string code, const std::uint32_t local,
                   const frontend::Span span, std::string message, const std::string& file) {
    InitializationDiagnostic diagnostic;
    diagnostic.code = std::move(code);
    diagnostic.local = local;
    diagnostic.span = span;
    diagnostic.message = std::move(message);
    diagnostic.file = file;
    report.diagnostics.push_back(std::move(diagnostic));
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void addOriginLabel(InitializationDiagnostic& diagnostic, const frontend::Span span,
                    const bool destroyed) {
    if (span.byte_end > span.byte_start) {
        diagnostic.labels.push_back(
            {span, destroyed ? "value destroyed here" : "value moved here"});
    }
}

void requireRead(InitializationReport& report, const mir::MirFunction& function, const State& state,
                 const std::uint32_t local, const frontend::Span span) {
    if (local >= state.size()) {
        addDiagnostic(report, "E0401", local, span, "invalid local", function.file);
        return;
    }
    if (has(state, local, kUninitialized)) {
        InitializationDiagnostic diagnostic;
        diagnostic.code = "E0401";
        diagnostic.local = local;
        diagnostic.span = span;
        diagnostic.message = "`" + localName(function, local) + "` is ";
        if ((state[local].atoms & kMoved) != 0) {
            diagnostic.message += "possibly moved";
        } else if ((state[local].atoms & kInitialized) != 0) {
            diagnostic.message += "possibly uninitialized";
        } else {
            diagnostic.message += "read before initialization";
        }
        diagnostic.file = function.file;
        if ((state[local].atoms & kInitialized) != 0) {
            diagnostic.notes.push_back("the local is initialized on only some incoming paths");
        } else if ((state[local].atoms & kMoved) != 0) {
            diagnostic.notes.push_back("the local is moved on only some incoming paths");
        }
        if ((state[local].atoms & kMoved) != 0) {
            addOriginLabel(diagnostic, state[local].moved_at, state[local].destroyed);
        }
        report.diagnostics.push_back(std::move(diagnostic));
    } else if (has(state, local, kMoved)) {
        InitializationDiagnostic diagnostic;
        diagnostic.code = "E0402";
        diagnostic.local = local;
        diagnostic.span = span;
        diagnostic.message = "`" + localName(function, local) + "` is used after move";
        diagnostic.file = function.file;
        addOriginLabel(diagnostic, state[local].moved_at, state[local].destroyed);
        report.diagnostics.push_back(std::move(diagnostic));
    }
}

void requireWrite(InitializationReport& report, const mir::MirFunction& function,
                  const State& state, const std::uint32_t local, const frontend::Span span,
                  const bool declaration = false) {
    if (local >= state.size()) {
        addDiagnostic(report, "E0401", local, span, "invalid local", function.file);
        return;
    }
    // A declaration write targets a fresh local, which cannot be an assignment to an
    // existing binding; only a `let` that reuses an initialized parameter local is checked.
    if (declaration && !function.locals[local].parameter) {
        return;
    }
    if ((state[local].atoms & (kInitialized | kMoved)) != 0 &&
        !function.locals[local].mutable_binding) {
        addDiagnostic(report, "E0409", local, span,
                      "cannot assign to immutable binding `" + localName(function, local) + "`",
                      function.file);
    }
}

void checkBlock(InitializationReport& report, const mir::MirFunction& function,
                const mir::MirBlock& block, State state) {
    for (const mir::MirInst& inst : block.instructions) {
        switch (inst.kind) {
        case mir::MirInst::Kind::Unary:
        case mir::MirInst::Kind::Cast:
        case mir::MirInst::Kind::Copy:
            requireRead(report, function, state, inst.lhs, inst.span);
            requireWrite(report, function, state, inst.dest, inst.span, inst.declaration);
            writeLocal(state, inst.dest);
            break;
        case mir::MirInst::Kind::Binary:
            requireRead(report, function, state, inst.lhs, inst.span);
            requireRead(report, function, state, inst.rhs, inst.span);
            requireWrite(report, function, state, inst.dest, inst.span);
            writeLocal(state, inst.dest);
            break;
        case mir::MirInst::Kind::Call:
            for (const std::uint32_t argument : inst.arguments) {
                requireRead(report, function, state, argument, inst.span);
            }
            if (inst.dest != mir::kNoValue) {
                requireWrite(report, function, state, inst.dest, inst.span);
                writeLocal(state, inst.dest);
            }
            break;
        case mir::MirInst::Kind::ConstInt:
        case mir::MirInst::Kind::ConstBool:
        case mir::MirInst::Kind::ConstFloat:
            requireWrite(report, function, state, inst.dest, inst.span);
            writeLocal(state, inst.dest);
            break;
        case mir::MirInst::Kind::Move: {
            const bool write_through_reference = hasProjection(inst.dest_place) &&
                                                 inst.dest_place.local < function.locals.size() &&
                                                 function.locals[inst.dest_place.local].reference;
            if (hasProjection(inst.source_place) ||
                (hasProjection(inst.dest_place) && !write_through_reference)) {
                addDiagnostic(report, "E0403", inst.source_place.local, inst.span,
                              "partial move is not supported", function.file);
                break;
            }
            if (write_through_reference) {
                requireRead(report, function, state, inst.source_place.local, inst.span);
                if (has(state, inst.source_place.local, kInitialized)) {
                    markMoved(state, inst.source_place.local, inst.span);
                }
                break;
            }
            const std::uint32_t source = inst.source_place.local;
            const std::uint32_t destination = inst.dest_place.local;
            requireWrite(report, function, state, destination, inst.span);
            requireRead(report, function, state, source, inst.span);
            if (has(state, source, kInitialized)) {
                markMoved(state, source, inst.span);
            }
            writeLocal(state, destination);
            break;
        }
        case mir::MirInst::Kind::StorageLive:
        case mir::MirInst::Kind::StorageDead:
            if (hasProjection(inst.dest_place)) {
                addDiagnostic(report, "E0403", inst.dest_place.local, inst.span,
                              "partial storage place is not supported", function.file);
            } else if (inst.dest_place.local >= state.size()) {
                addDiagnostic(report, "E0401", inst.dest_place.local, inst.span, "invalid local",
                              function.file);
            } else {
                state[inst.dest_place.local] = {kUninitialized, {}, false};
            }
            break;
        case mir::MirInst::Kind::Drop:
            if (hasProjection(inst.source_place)) {
                addDiagnostic(report, "E0403", inst.source_place.local, inst.span,
                              "partial drop is not supported", function.file);
                break;
            }
            requireRead(report, function, state, inst.source_place.local, inst.span);
            dropLocal(state, inst.source_place.local, inst.span);
            break;
        case mir::MirInst::Kind::DropIfInitialized:
            if (hasProjection(inst.source_place)) {
                addDiagnostic(report, "E0403", inst.source_place.local, inst.span,
                              "partial drop is not supported", function.file);
            } else if (inst.source_place.local >= state.size()) {
                addDiagnostic(report, "E0401", inst.source_place.local, inst.span, "invalid local",
                              function.file);
            } else {
                dropLocal(state, inst.source_place.local, inst.span);
            }
            break;
        case mir::MirInst::Kind::BorrowShared:
        case mir::MirInst::Kind::BorrowMutable:
            requireWrite(report, function, state, inst.dest, inst.span);
            writeLocal(state, inst.dest);
            break;
        case mir::MirInst::Kind::BoundsCheck:
            requireRead(report, function, state, inst.source_place.local, inst.span);
            requireRead(report, function, state, inst.bounds_index, inst.span);
            requireRead(report, function, state, inst.bounds_length, inst.span);
            break;
        default:
            break;
        }
    }

    if (block.terminator.kind == mir::MirTerminator::Kind::Branch) {
        requireRead(report, function, state, block.terminator.condition, block.terminator.span);
    }
    if (block.terminator.kind == mir::MirTerminator::Kind::Return && block.terminator.has_value) {
        requireRead(report, function, state, block.terminator.value, block.terminator.span);
        if (block.terminator.value < function.locals.size() &&
            function.locals[block.terminator.value].needs_drop) {
            markMoved(state, block.terminator.value, block.terminator.span);
        }
    }
}

void insertDrop(std::vector<mir::MirInst>& output, const std::uint32_t local,
                const bool conditional, const frontend::Span span, std::size_t& inserted) {
    mir::MirInst drop;
    drop.kind = conditional ? mir::MirInst::Kind::DropIfInitialized : mir::MirInst::Kind::Drop;
    drop.source_place.local = local;
    drop.span = span;
    output.push_back(std::move(drop));
    ++inserted;
}

std::uint32_t addTemporary(mir::MirFunction& function, State& state, const std::uint32_t source) {
    mir::MirLocal temporary;
    temporary.id = static_cast<std::uint32_t>(function.locals.size());
    temporary.type = function.locals[source].type;
    temporary.name = function.locals[source].name + "$tmp";
    temporary.needs_drop = function.locals[source].needs_drop;
    temporary.mutable_binding = function.locals[source].mutable_binding;
    function.locals.push_back(std::move(temporary));
    state.push_back({kUninitialized, {}, false});
    return function.locals.back().id;
}

void elaborateBlock(mir::MirFunction& function, mir::MirBlock& block, State state,
                    std::size_t& inserted) {
    std::vector<mir::MirInst> output;
    output.reserve(block.instructions.size() + function.locals.size());
    for (const mir::MirInst& original : block.instructions) {
        mir::MirInst inst = original;
        if (inst.kind == mir::MirInst::Kind::StorageDead) {
            const std::uint32_t local = inst.dest_place.local;
            if (local < state.size() && function.locals[local].needs_drop &&
                has(state, local, kInitialized)) {
                insertDrop(output, local, !exactlyInitialized(state, local), inst.span, inserted);
                dropLocal(state, local, inst.span);
            }
            output.push_back(std::move(inst));
            applyState(state, output.back());
            continue;
        }

        std::uint32_t written = mir::kNoValue;
        if (isWrite(inst)) {
            written = inst.dest;
        } else if (inst.kind == mir::MirInst::Kind::Move) {
            written = inst.dest_place.local;
        }
        const bool self_move =
            inst.kind == mir::MirInst::Kind::Move && written == inst.source_place.local;
        if (written < state.size() && !self_move && function.locals[written].needs_drop &&
            has(state, written, kInitialized)) {
            if (inst.kind == mir::MirInst::Kind::Move) {
                insertDrop(output, written, !exactlyInitialized(state, written), inst.span,
                           inserted);
                dropLocal(state, written, inst.span);
                output.push_back(std::move(inst));
                applyState(state, output.back());
                continue;
            }
            const std::uint32_t temporary = addTemporary(function, state, written);
            inst.dest = temporary;
            output.push_back(std::move(inst));
            applyState(state, output.back());
            insertDrop(output, written, !exactlyInitialized(state, written), original.span,
                       inserted);
            dropLocal(state, written, original.span);
            mir::MirInst move;
            move.kind = mir::MirInst::Kind::Move;
            move.source_place.local = temporary;
            move.dest_place.local = written;
            move.span = original.span;
            output.push_back(std::move(move));
            applyState(state, output.back());
            continue;
        }
        output.push_back(std::move(inst));
        applyState(state, output.back());
    }

    if (block.terminator.kind == mir::MirTerminator::Kind::Return) {
        if (block.terminator.has_value && block.terminator.value < state.size() &&
            function.locals[block.terminator.value].needs_drop) {
            markMoved(state, block.terminator.value, block.terminator.span);
        }
        for (std::size_t index = function.locals.size(); index > 0; --index) {
            const std::uint32_t local = static_cast<std::uint32_t>(index - 1);
            if (function.locals[local].needs_drop && has(state, local, kInitialized)) {
                insertDrop(output, local, !exactlyInitialized(state, local), block.terminator.span,
                           inserted);
                dropLocal(state, local, block.terminator.span);
            }
        }
    }
    block.instructions = std::move(output);
}

void annotatePredecessors(InitializationReport& report, const mir::MirFunction& function,
                          const Solution& solution,
                          const std::vector<std::vector<std::uint32_t>>& preds,
                          const std::uint32_t block_index, const std::size_t first) {
    for (std::size_t index = first; index < report.diagnostics.size(); ++index) {
        InitializationDiagnostic& diagnostic = report.diagnostics[index];
        if (diagnostic.local >= function.locals.size() ||
            (diagnostic.code != "E0401" && diagnostic.code != "E0402")) {
            continue;
        }
        const std::uint8_t atoms = solution.in[block_index][diagnostic.local].atoms;
        if (diagnostic.code == "E0401") {
            if ((atoms & kUninitialized) == 0 || (atoms & (kInitialized | kMoved)) == 0) {
                continue;
            }
            for (const std::uint32_t pred : preds[block_index]) {
                if (solution.reachable[pred] &&
                    !exactlyInitialized(solution.out[pred], diagnostic.local)) {
                    diagnostic.notes.push_back("incoming edge from block " + std::to_string(pred) +
                                               " is not definitely initialized");
                }
            }
        } else {
            for (const std::uint32_t pred : preds[block_index]) {
                if (!solution.reachable[pred] ||
                    !has(solution.out[pred], diagnostic.local, kMoved)) {
                    continue;
                }
                const LocalState& origin = solution.out[pred][diagnostic.local];
                std::string note = "incoming edge from block " + std::to_string(pred) + ": value ";
                note += origin.destroyed ? "destroyed" : "moved";
                if (origin.moved_at.byte_end > origin.moved_at.byte_start) {
                    note += " at [" + std::to_string(origin.moved_at.byte_start) + "," +
                            std::to_string(origin.moved_at.byte_end) + ")";
                }
                diagnostic.notes.push_back(std::move(note));
            }
        }
    }
}

void validateFunction(const mir::MirFunction& function) {
    if (function.entry >= function.blocks.size()) {
        throw std::runtime_error("MIR entry block out of range");
    }
    for (std::size_t index = 0; index < function.locals.size(); ++index) {
        if (function.locals[index].id != index) {
            throw std::runtime_error("MIR local ids are not canonical");
        }
    }
    for (const std::uint32_t parameter : function.parameters) {
        if (parameter >= function.locals.size() || !function.locals[parameter].parameter) {
            throw std::runtime_error("MIR parameter metadata is inconsistent");
        }
    }
    for (std::size_t index = 0; index < function.locals.size(); ++index) {
        if (function.locals[index].parameter &&
            std::find(function.parameters.begin(), function.parameters.end(), index) ==
                function.parameters.end()) {
            throw std::runtime_error("MIR parameter metadata is inconsistent");
        }
    }
    for (std::size_t index = 0; index < function.blocks.size(); ++index) {
        if (function.blocks[index].id != index) {
            throw std::runtime_error("MIR block ids are not canonical");
        }
    }
    for (const mir::MirBlock& block : function.blocks) {
        for (const mir::MirInst& inst : block.instructions) {
            if (isWrite(inst) && inst.dest >= function.locals.size()) {
                throw std::runtime_error("MIR destination out of range");
            }
            if (inst.kind == mir::MirInst::Kind::Move) {
                if (inst.source_place.root != mir::MirPlace::Root::Local ||
                    inst.dest_place.root != mir::MirPlace::Root::Local ||
                    inst.source_place.local >= function.locals.size() ||
                    inst.dest_place.local >= function.locals.size()) {
                    throw std::runtime_error("MIR move place is not a local");
                }
            }
            if (inst.kind == mir::MirInst::Kind::StorageLive ||
                inst.kind == mir::MirInst::Kind::StorageDead) {
                if (hasProjection(inst.dest_place) ||
                    inst.dest_place.local >= function.locals.size()) {
                    throw std::runtime_error("MIR storage place is not a whole local");
                }
            }
            if (inst.kind == mir::MirInst::Kind::BoundsCheck) {
                if (inst.source_place.root != mir::MirPlace::Root::Local ||
                    inst.source_place.local >= function.locals.size() ||
                    inst.bounds_index >= function.locals.size() ||
                    inst.bounds_length >= function.locals.size()) {
                    throw std::runtime_error("MIR bounds check operand out of range");
                }
            }
            if (inst.kind == mir::MirInst::Kind::Drop ||
                inst.kind == mir::MirInst::Kind::DropIfInitialized) {
                if (hasProjection(inst.source_place) ||
                    inst.source_place.local >= function.locals.size()) {
                    throw std::runtime_error("MIR drop place is not a whole local");
                }
            }
        }
        if (block.terminator.kind == mir::MirTerminator::Kind::Return &&
            block.terminator.has_value && block.terminator.value >= function.locals.size()) {
            throw std::runtime_error("MIR return value out of range");
        }
        if (block.terminator.kind == mir::MirTerminator::Kind::Branch &&
            block.terminator.condition >= function.locals.size()) {
            throw std::runtime_error("MIR branch condition out of range");
        }
        for (const std::uint32_t next : successors(block)) {
            if (next >= function.blocks.size()) {
                throw std::runtime_error("MIR branch target out of range");
            }
        }
    }
}

void verifyDropCoverage(const mir::MirProgram& program) {
    for (const mir::MirFunction& function : program.functions) {
        validateFunction(function);
        const auto preds = predecessors(function);
        const Solution solution = solve(function, preds);
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            if (!solution.reachable[index]) {
                continue;
            }
            State state = solution.in[index];
            for (const mir::MirInst& inst : function.blocks[index].instructions) {
                if (inst.kind == mir::MirInst::Kind::StorageLive ||
                    inst.kind == mir::MirInst::Kind::StorageDead) {
                    if (hasProjection(inst.dest_place)) {
                        throw std::runtime_error("MIR projected storage place");
                    }
                }
                if (inst.kind == mir::MirInst::Kind::Drop ||
                    inst.kind == mir::MirInst::Kind::DropIfInitialized) {
                    if (hasProjection(inst.source_place)) {
                        throw std::runtime_error("MIR projected drop place");
                    }
                }
                if (inst.kind == mir::MirInst::Kind::StorageLive) {
                    const std::uint32_t local = inst.dest_place.local;
                    if (has(state, local, kInitialized | kMoved)) {
                        throw std::runtime_error("MIR StorageLive on a live local");
                    }
                }
                if (inst.kind == mir::MirInst::Kind::StorageDead) {
                    const std::uint32_t local = inst.dest_place.local;
                    if (local >= function.locals.size()) {
                        throw std::runtime_error("MIR storage local out of range");
                    }
                    if (function.locals[local].needs_drop && has(state, local, kInitialized)) {
                        throw std::runtime_error("MIR missing drop before StorageDead");
                    }
                }
                if (inst.kind == mir::MirInst::Kind::Drop &&
                    !exactlyInitialized(state, inst.source_place.local)) {
                    throw std::runtime_error("MIR unconditional drop of a non-initialized local");
                }
                if (inst.kind == mir::MirInst::Kind::DropIfInitialized &&
                    !has(state, inst.source_place.local, kInitialized)) {
                    throw std::runtime_error("MIR conditional drop without an initialized path");
                }
                std::uint32_t written = mir::kNoValue;
                if (isWrite(inst)) {
                    written = inst.dest;
                } else if (inst.kind == mir::MirInst::Kind::Move) {
                    written = inst.dest_place.local;
                }
                const bool self_move =
                    inst.kind == mir::MirInst::Kind::Move && written == inst.source_place.local;
                if (written < state.size() && written < function.locals.size() && !self_move &&
                    function.locals[written].needs_drop && has(state, written, kInitialized)) {
                    throw std::runtime_error("MIR missing drop before overwrite");
                }
                applyState(state, inst);
            }
            if (function.blocks[index].terminator.kind == mir::MirTerminator::Kind::Return) {
                const mir::MirTerminator& terminator = function.blocks[index].terminator;
                if (terminator.has_value && !exactlyInitialized(state, terminator.value)) {
                    throw std::runtime_error("MIR return value is not initialized");
                }
                for (std::size_t local = 0; local < function.locals.size(); ++local) {
                    if (!function.locals[local].needs_drop) {
                        continue;
                    }
                    if (has(state, static_cast<std::uint32_t>(local), kInitialized) &&
                        (!terminator.has_value || terminator.value != local)) {
                        throw std::runtime_error("MIR missing drop at return");
                    }
                }
            }
        }
    }
}

void verifyCopyOnly(const mir::MirProgram& program) {
    for (const mir::MirFunction& function : program.functions) {
        for (const mir::MirLocal& local : function.locals) {
            if (!isScalarType(local.type)) {
                throw std::runtime_error("non-Copy local in M4 ownership stage");
            }
        }
        for (const mir::MirBlock& block : function.blocks) {
            for (const mir::MirInst& inst : block.instructions) {
                switch (inst.kind) {
                case mir::MirInst::Kind::ConstInt:
                case mir::MirInst::Kind::ConstBool:
                case mir::MirInst::Kind::ConstFloat:
                case mir::MirInst::Kind::Unary:
                case mir::MirInst::Kind::Binary:
                case mir::MirInst::Kind::Call:
                case mir::MirInst::Kind::Copy:
                case mir::MirInst::Kind::Cast:
                case mir::MirInst::Kind::Move:
                case mir::MirInst::Kind::StorageLive:
                case mir::MirInst::Kind::StorageDead:
                case mir::MirInst::Kind::Drop:
                case mir::MirInst::Kind::DropIfInitialized:
                case mir::MirInst::Kind::BorrowShared:
                case mir::MirInst::Kind::BorrowMutable:
                case mir::MirInst::Kind::BoundsCheck:
                    break;
                default:
                    throw std::runtime_error("unsupported ownership construct in M4");
                }
            }
        }
    }
}

} // namespace

InitializationReport analyzeInitialization(mir::MirProgram& program, bool elaborate_drops) {
    InitializationReport report;
    for (mir::MirFunction& function : program.functions) {
        validateFunction(function);
        for (const mir::MirLocal& local : function.locals) {
            if (local.needs_drop) {
                report.flags.push_back({local.id, local.parameter});
                ++report.drop_flags;
            }
        }
        const std::vector<std::vector<std::uint32_t>> preds = predecessors(function);
        const Solution solution = solve(function, preds);
        const std::size_t diagnostics_before = report.diagnostics.size();
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            if (solution.reachable[index]) {
                const std::size_t first = report.diagnostics.size();
                checkBlock(report, function, function.blocks[index], solution.in[index]);
                annotatePredecessors(report, function, solution, preds,
                                     static_cast<std::uint32_t>(index), first);
            }
        }
        if (report.diagnostics.size() != diagnostics_before) {
            continue;
        }
        if (elaborate_drops && !function.drops_elaborated) {
            for (std::size_t index = 0; index < function.blocks.size(); ++index) {
                if (solution.reachable[index]) {
                    elaborateBlock(function, function.blocks[index], solution.in[index],
                                   report.inserted_drops);
                }
            }
            function.drops_elaborated = true;
        }
    }
    if (elaborate_drops && report.diagnostics.empty()) {
        verifyDropCoverage(program);
    }
    return report;
}

// Compatibility boundary for M4 tests; new code calls analyzeBorrowing directly.
void checkBorrowing(const mir::MirProgram& program) {
    mir::MirProgram copy = program;
    const BorrowReport report = analyzeBorrowing(copy);
    if (!report.diagnostics.empty()) {
        const BorrowDiagnostic& diagnostic = report.diagnostics.front();
        throw std::runtime_error(diagnostic.code + " at " + diagnostic.file + ":" +
                                 std::to_string(diagnostic.span.byte_start) + ": " +
                                 diagnostic.message);
    }
}

void checkDrops(const mir::MirProgram& program) {
    // M5 drop elaboration runs in analyzeInitialization; this boundary keeps the
    // accepted source subset Copy-only until M6/M7 add Drop-bearing types.
    verifyCopyOnly(program);
}

} // namespace langc::analysis
