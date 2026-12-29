#include "langc/analysis/borrow.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace langc::analysis {
namespace {

using mir::kNoValue;
using LocalSets = std::map<std::uint32_t, std::set<std::uint32_t>>;
constexpr std::uint32_t kMovedReference = std::numeric_limits<std::uint32_t>::max();

struct Key {
    std::uint32_t block = 0;
    std::uint32_t instruction = 0;
    friend bool operator<(const Key& a, const Key& b) noexcept {
        if (a.block != b.block) {
            return a.block < b.block;
        }
        return a.instruction < b.instruction;
    }
};

struct FunctionAnalysis {
    const mir::MirFunction& function;
    BorrowReport& report;
    std::map<Key, std::uint32_t> base_loans;
    std::map<Key, std::map<std::uint32_t, std::uint32_t>> child_loans;
    std::map<Key, std::uint32_t> call_loans;
    std::vector<LocalSets> before;
    std::vector<LocalSets> after;
    std::vector<std::vector<LocalSets>> live_before;
    std::vector<std::vector<LocalSets>> live_after;
    std::vector<LocalSets> block_live_in;
    std::vector<LocalSets> block_live_out;
    std::vector<std::vector<LocalSets>> point_before;
    std::set<std::uint32_t> own_loans;
    std::map<std::uint32_t, frontend::Span> moved_spans;

    FunctionAnalysis(const mir::MirFunction& f, BorrowReport& r) : function(f), report(r) {}

    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    [[nodiscard]] std::uint32_t newLoan(mir::MirPlace place, bool mutable_loan, std::uint32_t block,
                                        std::uint32_t instruction, std::uint32_t parent,
                                        frontend::Span span, bool parameter_loan = false,
                                        std::uint32_t parameter = mir::kNoValue) {
        Loan loan;
        loan.id = static_cast<std::uint32_t>(report.loans.size());
        loan.place = std::move(place);
        loan.mutable_loan = mutable_loan;
        loan.origin_block = block;
        loan.origin_instruction = instruction;
        loan.parent = parent;
        loan.span = span;
        loan.parameter_loan = parameter_loan;
        loan.static_loan = loan.place.root != mir::MirPlace::Root::Local;
        loan.parameter = parameter;
        report.loans.push_back(std::move(loan));
        report.loans.back().region = report.loans.back().id;
        own_loans.insert(report.loans.back().id);
        return static_cast<std::uint32_t>(report.loans.size() - 1U);
    }

    void addConstraint(std::uint32_t shorter, std::uint32_t longer, frontend::Span span) {
        const RegionConstraint candidate{shorter, longer, span};
        if (std::none_of(report.constraints.begin(), report.constraints.end(),
                         [&](const RegionConstraint& existing) {
                             return existing.shorter == candidate.shorter &&
                                    existing.longer == candidate.longer;
                         })) {
            report.constraints.push_back(candidate);
        }
    }

    void addOutlive(std::uint32_t shorter, std::uint32_t longer) {
        const std::pair<std::uint32_t, std::uint32_t> candidate{shorter, longer};
        if (std::find(report.outlives.begin(), report.outlives.end(), candidate) ==
            report.outlives.end()) {
            report.outlives.push_back(candidate);
        }
    }

    void precreateLoans() {
        for (std::size_t b = 0; b < function.blocks.size(); ++b) {
            const mir::MirBlock& block = function.blocks[b];
            for (std::size_t i = 0; i < block.instructions.size(); ++i) {
                const mir::MirInst& inst = block.instructions[i];
                if ((inst.kind == mir::MirInst::Kind::BorrowShared ||
                     inst.kind == mir::MirInst::Kind::BorrowMutable) &&
                    !inst.reborrow) {
                    const std::uint32_t id =
                        newLoan(inst.source_place, inst.kind == mir::MirInst::Kind::BorrowMutable,
                                block.id, static_cast<std::uint32_t>(i), kNoValue, inst.span);
                    report.loans[id].carrier = inst.dest;
                    base_loans[Key{static_cast<std::uint32_t>(b), static_cast<std::uint32_t>(i)}] =
                        id;
                } else if (inst.kind == mir::MirInst::Kind::Call && isReferenceLocal(inst.dest)) {
                    const std::uint32_t id =
                        newLoan(localPlace(inst.dest), function.locals[inst.dest].mutable_reference,
                                block.id, static_cast<std::uint32_t>(i), kNoValue, inst.span);
                    report.loans[id].carrier = inst.dest;
                    call_loans[Key{static_cast<std::uint32_t>(b), static_cast<std::uint32_t>(i)}] =
                        id;
                }
            }
        }
    }

    [[nodiscard]] mir::MirPlace childPlace(std::uint32_t parent, const mir::MirInst& inst) const {
        mir::MirPlace child_place = report.loans[parent].place;
        for (std::size_t projection = 1; projection < inst.source_place.projections.size();
             ++projection) {
            child_place.projections.push_back(inst.source_place.projections[projection]);
        }
        return child_place;
    }

    [[nodiscard]] std::uint32_t childLoan(const Key& key, std::uint32_t parent,
                                          const mir::MirInst& inst, std::uint32_t block) {
        auto& by_parent = child_loans[key];
        const auto found = by_parent.find(parent);
        if (found != by_parent.end()) {
            return found->second;
        }
        if (parent >= report.loans.size()) {
            throw std::runtime_error("MIR reborrow parent loan is out of range");
        }
        const Loan parent_loan = report.loans[parent];
        const mir::MirPlace child_place = childPlace(parent, inst);
        const std::uint32_t id = newLoan(
            child_place, inst.kind == mir::MirInst::Kind::BorrowMutable, block, key.instruction,
            parent, inst.span, parent_loan.parameter_loan, parent_loan.parameter);
        report.loans[id].static_loan = parent_loan.static_loan;
        report.loans[id].carrier = inst.dest;
        by_parent[parent] = id;
        return id;
    }

    [[nodiscard]] bool isReferenceLocal(std::uint32_t local) const {
        return local < function.locals.size() && function.locals[local].reference;
    }

    [[nodiscard]] std::uint32_t copySource(const mir::MirInst& inst) const {
        if (inst.source_place.local != kNoValue) {
            return inst.source_place.local;
        }
        return inst.lhs;
    }

    [[nodiscard]] std::uint32_t writeDest(const mir::MirInst& inst) const {
        if (inst.dest_place.local != kNoValue) {
            return inst.dest_place.local;
        }
        return inst.dest;
    }

    void transfer(const mir::MirInst& inst, std::uint32_t block, std::uint32_t index,
                  LocalSets& state) {
        const Key key{block, index};
        switch (inst.kind) {
        case mir::MirInst::Kind::BorrowShared:
        case mir::MirInst::Kind::BorrowMutable: {
            if (!isReferenceLocal(inst.dest)) {
                return;
            }
            state[inst.dest].clear();
            if (inst.reborrow) {
                const std::uint32_t source = inst.source_place.local;
                if (!isReferenceLocal(source)) {
                    return;
                }
                const auto parents = state.find(source);
                if (parents == state.end()) {
                    return;
                }
                for (const std::uint32_t parent : parents->second) {
                    if (parent >= report.loans.size()) {
                        continue;
                    }
                    state[inst.dest].insert(childLoan(key, parent, inst, block));
                }
            } else {
                state[inst.dest].insert(base_loans.at(key));
                if (inst.source_place.projections.empty() &&
                    isReferenceLocal(inst.source_place.local)) {
                    const auto inner = state.find(inst.source_place.local);
                    if (inner != state.end()) {
                        state[inst.dest].insert(inner->second.begin(), inner->second.end());
                    }
                }
            }
            return;
        }
        case mir::MirInst::Kind::Copy: {
            if (!inst.dest_place.projections.empty() && isReferenceLocal(inst.dest) &&
                isReferenceLocal(copySource(inst))) {
                for (const std::uint32_t loan : state[inst.dest_place.local]) {
                    if (loan < report.loans.size() &&
                        report.loans[loan].place.projections.empty() &&
                        isReferenceLocal(report.loans[loan].place.local)) {
                        state[report.loans[loan].place.local] = state[copySource(inst)];
                    }
                }
                return;
            }
            if (!inst.dest_place.projections.empty()) {
                return;
            }
            if (!isReferenceLocal(inst.dest)) {
                return;
            }
            const std::uint32_t source = copySource(inst);
            if (isReferenceLocal(source)) {
                if (hasDeref(inst.source_place) && inst.dest_place.projections.empty()) {
                    std::set<std::uint32_t> loaded;
                    for (const std::uint32_t loan : state[source]) {
                        if (loan < report.loans.size() &&
                            report.loans[loan].place.projections.empty() &&
                            isReferenceLocal(report.loans[loan].place.local)) {
                            const auto stored = state.find(report.loans[loan].place.local);
                            if (stored != state.end()) {
                                loaded.insert(stored->second.begin(), stored->second.end());
                            }
                        }
                    }
                    state[inst.dest] = std::move(loaded);
                } else {
                    state[inst.dest] = state[source];
                }
            } else {
                state[inst.dest].clear();
            }
            return;
        }
        case mir::MirInst::Kind::Move: {
            const std::uint32_t source = inst.source_place.local;
            const std::uint32_t dest = inst.dest_place.local;
            if (hasDeref(inst.source_place)) {
                return;
            }
            if (!isReferenceLocal(dest) || !inst.dest_place.projections.empty()) {
                if (isReferenceLocal(source) && isReferenceLocal(dest)) {
                    for (const std::uint32_t loan : state[dest]) {
                        if (loan < report.loans.size() &&
                            report.loans[loan].place.projections.empty() &&
                            isReferenceLocal(report.loans[loan].place.local)) {
                            state[report.loans[loan].place.local] = state[source];
                        }
                    }
                    state[source] = {kMovedReference};
                    moved_spans[source] = inst.span;
                }
                return;
            }
            if (isReferenceLocal(source)) {
                state[dest] = state[source];
                state[source] = {kMovedReference};
                moved_spans[source] = inst.span;
            } else {
                state[dest].clear();
            }
            return;
        }
        case mir::MirInst::Kind::StorageDead:
        case mir::MirInst::Kind::Drop:
        case mir::MirInst::Kind::DropIfInitialized:
            state[inst.source_place.local].clear();
            return;
        default: {
            const std::uint32_t dest = writeDest(inst);
            if (inst.kind == mir::MirInst::Kind::Call) {
                std::set<std::uint32_t> inherited;
                std::uint32_t referent_loan = kNoValue;
                for (const std::uint32_t argument : inst.arguments) {
                    if (!isReferenceLocal(argument)) {
                        continue;
                    }
                    if (referent_loan == kNoValue && !state[argument].empty()) {
                        referent_loan = *state[argument].begin();
                    }
                    inherited.insert(state[argument].begin(), state[argument].end());
                    if (function.locals[argument].mutable_reference) {
                        state[argument] = {kMovedReference};
                        moved_spans[argument] = inst.span;
                    }
                }
                if (!isReferenceLocal(dest)) {
                    return;
                }
                inherited.erase(kMovedReference);
                state[dest].clear();
                const auto result = call_loans.find(key);
                if (result != call_loans.end()) {
                    Loan& result_loan = report.loans[result->second];
                    const std::uint32_t result_region = result_loan.region;
                    std::uint32_t chain_loan = kNoValue;
                    for (const std::uint32_t loan : inherited) {
                        const bool is_call_loan =
                            std::any_of(call_loans.begin(), call_loans.end(),
                                        [&](const auto& entry) { return entry.second == loan; });
                        if (is_call_loan && (chain_loan == kNoValue || loan > chain_loan)) {
                            chain_loan = loan;
                        }
                    }
                    std::set<std::uint32_t> targets;
                    if (chain_loan != kNoValue) {
                        targets.insert(chain_loan);
                    } else {
                        targets = inherited;
                    }
                    for (const std::uint32_t loan : targets) {
                        if (loan < report.loans.size()) {
                            addConstraint(result_region, report.loans[loan].region, inst.span);
                            addOutlive(result_region, report.loans[loan].region);
                        }
                    }
                    if (referent_loan < report.loans.size()) {
                        const Loan& referent = report.loans[referent_loan];
                        result_loan.place = referent.place;
                        result_loan.parameter_loan = referent.parameter_loan;
                        result_loan.parameter = referent.parameter;
                        result_loan.static_loan = referent.static_loan;
                    }
                    state[dest] = std::move(inherited);
                    state[dest].insert(result->second);
                } else {
                    state[dest] = std::move(inherited);
                }
                return;
            }
            if (isReferenceLocal(dest)) {
                state[dest].clear();
            }
            return;
        }
        }
    }

    static void mergeInto(LocalSets& destination, const LocalSets& source) {
        for (const auto& [local, loans] : source) {
            auto& target = destination[local];
            for (const std::uint32_t loan : loans) {
                target.insert(loan);
            }
        }
    }

    [[nodiscard]] bool same(const LocalSets& a, const LocalSets& b) const {
        return a == b;
    }

    void solveForward() {
        before.assign(function.blocks.size(), {});
        after.assign(function.blocks.size(), {});
        point_before.assign(function.blocks.size(), {});
        std::vector<LocalSets> incoming(function.blocks.size());
        if (function.entry >= function.blocks.size()) {
            return;
        }
        for (const std::uint32_t parameter : function.parameters) {
            if (!isReferenceLocal(parameter)) {
                continue;
            }
            mir::MirPlace place = localPlace(parameter);
            mir::MirProjection pointee;
            pointee.kind = function.locals[parameter].mutable_reference
                               ? mir::MirProjection::Kind::DerefMutableRef
                               : mir::MirProjection::Kind::DerefSharedRef;
            place.projections.push_back(pointee);
            const std::uint32_t id = newLoan(place, function.locals[parameter].mutable_reference,
                                             function.blocks[function.entry].id, 0, kNoValue,
                                             function.span, true, parameter);
            report.loans[id].carrier = parameter;
            incoming[function.entry][parameter].insert(id);
        }

        std::vector<bool> queued(function.blocks.size(), false);
        std::vector<bool> visited(function.blocks.size(), false);
        std::deque<std::size_t> worklist;
        worklist.push_back(function.entry);
        queued[function.entry] = true;
        while (!worklist.empty()) {
            const std::size_t b = worklist.front();
            worklist.pop_front();
            queued[b] = false;
            visited[b] = true;
            LocalSets state = incoming[b];
            const mir::MirBlock& block = function.blocks[b];
            for (std::size_t i = 0; i < block.instructions.size(); ++i) {
                transfer(block.instructions[i], static_cast<std::uint32_t>(b),
                         static_cast<std::uint32_t>(i), state);
            }
            for (const std::uint32_t successor : successors(block)) {
                if (successor >= function.blocks.size()) {
                    continue;
                }
                LocalSets merged = incoming[successor];
                mergeInto(merged, state);
                if (!visited[successor] || !same(merged, incoming[successor])) {
                    incoming[successor] = std::move(merged);
                    if (!queued[successor]) {
                        queued[successor] = true;
                        worklist.push_back(successor);
                    }
                }
            }
        }

        for (std::size_t b = 0; b < function.blocks.size(); ++b) {
            LocalSets state = incoming[b];
            const mir::MirBlock& block = function.blocks[b];
            before[b] = state;
            point_before[b].resize(block.instructions.size());
            for (std::size_t i = 0; i < block.instructions.size(); ++i) {
                point_before[b][i] = state;
                transfer(block.instructions[i], static_cast<std::uint32_t>(b),
                         static_cast<std::uint32_t>(i), state);
            }
            after[b] = state;
            if (block.instructions.empty()) {
                after[b] = state;
            }
        }
    }

    [[nodiscard]] std::vector<std::uint32_t> successors(const mir::MirBlock& block) const {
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

    [[nodiscard]] mir::MirPlace localPlace(std::uint32_t local) const {
        mir::MirPlace place;
        place.root = mir::MirPlace::Root::Local;
        place.local = local;
        return place;
    }

    [[nodiscard]] std::set<std::uint32_t> uses(const mir::MirInst& inst) const {
        std::set<std::uint32_t> result;
        const auto add = [&](std::uint32_t local) {
            if (isReferenceLocal(local)) {
                result.insert(local);
            }
        };
        add(inst.lhs);
        add(inst.rhs);
        if (inst.kind != mir::MirInst::Kind::StorageLive &&
            inst.kind != mir::MirInst::Kind::StorageDead && inst.kind != mir::MirInst::Kind::Drop &&
            inst.kind != mir::MirInst::Kind::DropIfInitialized) {
            add(inst.source_place.local);
            for (const auto& projection : inst.source_place.projections) {
                if (!isDeref(projection.kind)) {
                    continue;
                }
                for (const Loan& loan : report.loans) {
                    if (loan.carrier == inst.source_place.local && loan.place.projections.empty() &&
                        isReferenceLocal(loan.place.local)) {
                        add(loan.place.local);
                    }
                }
            }
        }
        if (!inst.dest_place.projections.empty()) {
            add(inst.dest_place.local);
        }
        for (const std::uint32_t argument : inst.arguments) {
            add(argument);
        }
        return result;
    }

    [[nodiscard]] std::set<std::uint32_t> defs(const mir::MirInst& inst) const {
        std::set<std::uint32_t> result;
        const auto add = [&](std::uint32_t local) {
            if (isReferenceLocal(local)) {
                result.insert(local);
            }
        };
        add(inst.dest);
        if (inst.dest_place.projections.empty()) {
            add(inst.dest_place.local);
        }
        if (inst.kind == mir::MirInst::Kind::StorageDead || inst.kind == mir::MirInst::Kind::Drop) {
            add(inst.source_place.local);
        }
        return result;
    }

    [[nodiscard]] std::set<std::uint32_t> terminatorUses(const mir::MirTerminator& term) const {
        std::set<std::uint32_t> result;
        if ((term.kind == mir::MirTerminator::Kind::Return && term.has_value) ||
            term.kind == mir::MirTerminator::Kind::Branch) {
            const std::uint32_t local =
                term.kind == mir::MirTerminator::Kind::Return ? term.value : term.condition;
            if (isReferenceLocal(local)) {
                result.insert(local);
            }
        }
        return result;
    }

    void solveLiveness() {
        live_before.assign(function.blocks.size(), {});
        live_after.assign(function.blocks.size(), {});
        for (std::size_t b = 0; b < function.blocks.size(); ++b) {
            live_before[b].resize(function.blocks[b].instructions.size());
            live_after[b].resize(function.blocks[b].instructions.size());
        }
        block_live_in.assign(function.blocks.size(), {});
        block_live_out.assign(function.blocks.size(), {});
        bool changed = true;
        while (changed) {
            changed = false;
            for (std::size_t reverse = function.blocks.size(); reverse > 0; --reverse) {
                const std::size_t b = reverse - 1;
                LocalSets out;
                for (const std::uint32_t successor : successors(function.blocks[b])) {
                    if (successor < function.blocks.size()) {
                        mergeInto(out, block_live_in[successor]);
                    }
                }
                LocalSets state = out;
                const mir::MirBlock& block = function.blocks[b];
                for (const std::uint32_t local : terminatorUses(block.terminator)) {
                    state[local];
                }
                for (std::size_t i = block.instructions.size(); i > 0; --i) {
                    const std::size_t index = i - 1;
                    live_after[b][static_cast<std::uint32_t>(index)] = state;
                    const std::set<std::uint32_t> defined = defs(block.instructions[index]);
                    const std::set<std::uint32_t> used = uses(block.instructions[index]);
                    for (const std::uint32_t local : defined) {
                        state.erase(local);
                    }
                    for (const std::uint32_t local : used) {
                        state[local];
                    }
                    live_before[b][static_cast<std::uint32_t>(index)] = state;
                }
                if (block_live_out[b] != out || block_live_in[b] != state) {
                    block_live_out[b] = out;
                    block_live_in[b] = state;
                    changed = true;
                }
            }
        }
    }

    [[nodiscard]] std::set<std::uint32_t>
    activeLoans(std::size_t b, std::size_t i, const LocalSets& state, bool include_uses) const {
        std::set<std::uint32_t> active;
        const LocalSets& live = live_before[b][i];
        const std::set<std::uint32_t> used = uses(function.blocks[b].instructions[i]);
        for (const auto& [local, loans] : state) {
            if (!isReferenceLocal(local)) {
                continue;
            }
            if (!include_uses && live.find(local) == live.end()) {
                continue;
            }
            if (include_uses && live.find(local) == live.end() && used.find(local) == used.end()) {
                continue;
            }
            active.insert(loans.begin(), loans.end());
        }
        bool added = true;
        while (added) {
            added = false;
            for (const std::uint32_t id :
                 std::vector<std::uint32_t>(active.begin(), active.end())) {
                if (id >= report.loans.size()) {
                    continue;
                }
                const std::uint32_t parent = report.loans[id].parent;
                if (parent != kNoValue && active.insert(parent).second) {
                    added = true;
                }
            }
        }
        return active;
    }

    static bool sameRoot(const mir::MirPlace& a, const mir::MirPlace& b) {
        if (a.root != b.root) {
            return false;
        }
        switch (a.root) {
        case mir::MirPlace::Root::Local:
            return a.local == b.local;
        case mir::MirPlace::Root::Global:
            return a.global == b.global;
        case mir::MirPlace::Root::Static:
            return a.static_item == b.static_item;
        }
        return false;
    }

    [[nodiscard]] bool overlap(const mir::MirPlace& a, const mir::MirPlace& b) const {
        if (!sameRoot(a, b)) {
            return hasDerefProjection(a) || hasDerefProjection(b);
        }
        if (a.projections.empty() && !b.projections.empty() &&
            isDeref(b.projections.front().kind)) {
            return false;
        }
        if (b.projections.empty() && !a.projections.empty() &&
            isDeref(a.projections.front().kind)) {
            return false;
        }
        const std::size_t count = std::min(a.projections.size(), b.projections.size());
        for (std::size_t i = 0; i < count; ++i) {
            const mir::MirProjection& left = a.projections[i];
            const mir::MirProjection& right = b.projections[i];
            if (left.kind != right.kind) {
                if (isDeref(left.kind) || isDeref(right.kind) ||
                    left.kind == mir::MirProjection::Kind::DynamicIndex ||
                    right.kind == mir::MirProjection::Kind::DynamicIndex) {
                    return true;
                }
                return false;
            }
            switch (left.kind) {
            case mir::MirProjection::Kind::Field:
                if (left.field_index != right.field_index) {
                    return false;
                }
                break;
            case mir::MirProjection::Kind::ConstantIndex:
                if (left.constant_index != right.constant_index) {
                    return false;
                }
                break;
            case mir::MirProjection::Kind::DynamicIndex:
            case mir::MirProjection::Kind::DerefSharedRef:
            case mir::MirProjection::Kind::DerefMutableRef:
            case mir::MirProjection::Kind::DerefRawPointer:
                return true;
            }
        }
        return true;
    }

    [[nodiscard]] static bool isDeref(mir::MirProjection::Kind kind) {
        return kind == mir::MirProjection::Kind::DerefSharedRef ||
               kind == mir::MirProjection::Kind::DerefMutableRef ||
               kind == mir::MirProjection::Kind::DerefRawPointer;
    }

    [[nodiscard]] static bool hasDerefProjection(const mir::MirPlace& place) {
        return std::any_of(
            place.projections.begin(), place.projections.end(),
            [](const mir::MirProjection& projection) { return isDeref(projection.kind); });
    }

    void diagnose(const std::string& code, frontend::Span span, std::string message,
                  const std::vector<std::pair<frontend::Span, std::string>>& labels = {},
                  const std::vector<std::string>& notes = {}) {
        for (const BorrowDiagnostic& existing : report.diagnostics) {
            if (existing.code == code && existing.span.byte_start == span.byte_start &&
                existing.span.byte_end == span.byte_end && existing.file == function.file) {
                return;
            }
        }
        BorrowDiagnostic diagnostic;
        diagnostic.code = code;
        diagnostic.span = span;
        diagnostic.message = std::move(message);
        diagnostic.file = function.file;
        for (const auto& [label_span, label_message] : labels) {
            frontend::DiagnosticLabel label;
            label.span = label_span;
            label.message = label_message;
            diagnostic.labels.push_back(std::move(label));
        }
        diagnostic.notes = notes;
        report.diagnostics.push_back(std::move(diagnostic));
    }

    [[nodiscard]] std::set<std::uint32_t> throughReference(const mir::MirPlace& place,
                                                           const LocalSets& state,
                                                           const std::string& access) const {
        std::set<std::uint32_t> allowed;
        if (place.projections.empty() || !isDeref(place.projections.front().kind)) {
            return allowed;
        }
        const bool mutable_deref =
            place.projections.front().kind == mir::MirProjection::Kind::DerefMutableRef;
        const auto found = state.find(place.local);
        if (found == state.end()) {
            return allowed;
        }
        const auto add_chain = [&](auto&& self, std::uint32_t id) -> void {
            if (id >= report.loans.size() || !allowed.insert(id).second) {
                return;
            }
            if (report.loans[id].parent != kNoValue) {
                self(self, report.loans[id].parent);
            }
        };
        for (const std::uint32_t id : found->second) {
            if (id >= report.loans.size()) {
                continue;
            }
            const bool readable = access == "read" || access == "shared borrow";
            if (report.loans[id].mutable_loan) {
                if (mutable_deref) {
                    add_chain(add_chain, id);
                }
            } else if (readable) {
                add_chain(add_chain, id);
            }
        }
        return allowed;
    }

    [[nodiscard]] bool hasActiveChild(std::uint32_t parent,
                                      const std::set<std::uint32_t>& active) const {
        for (const std::uint32_t id : active) {
            if (id < report.loans.size() && report.loans[id].parent == parent) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool hasConflictingChild(std::uint32_t parent, bool wants_mutable,
                                           const std::set<std::uint32_t>& active,
                                           const mir::MirPlace& candidate) const {
        for (const std::uint32_t id : active) {
            if (id >= report.loans.size() || report.loans[id].parent != parent) {
                continue;
            }
            if (!overlap(candidate, report.loans[id].place)) {
                continue;
            }
            if (wants_mutable || report.loans[id].mutable_loan) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool hasConflictingChildForAccess(std::uint32_t parent,
                                                    const mir::MirPlace& place,
                                                    const std::string& access,
                                                    const std::set<std::uint32_t>& active) const {
        const bool write =
            access == "write" || access == "move" || access == "drop" || access == "mutable borrow";
        const bool carrier = parent < report.loans.size() && place.projections.empty() &&
                             place.local == report.loans[parent].carrier;
        for (const std::uint32_t id : active) {
            if (id >= report.loans.size() || report.loans[id].parent != parent) {
                continue;
            }
            if (!carrier && !overlap(place, report.loans[id].place)) {
                continue;
            }
            if (report.loans[id].mutable_loan || write) {
                return true;
            }
        }
        return false;
    }

    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    void checkReferenceWrite(std::size_t b, std::size_t i, std::uint32_t local,
                             const std::set<std::uint32_t>& active) {
        for (const std::uint32_t id : active) {
            if (id >= report.loans.size()) {
                continue;
            }
            const mir::MirPlace& loan_place = report.loans[id].place;
            if (loan_place.root == mir::MirPlace::Root::Local && loan_place.local == local) {
                diagnose("E0404", function.blocks[b].instructions[i].span,
                         "write to a borrowed reference carrier", loanLabels({id}));
                return;
            }
        }
    }

    void checkAccess(std::size_t b, std::size_t i, const mir::MirPlace& place,
                     const std::string& access, const LocalSets& state,
                     const std::set<std::uint32_t>& active) {
        const std::set<std::uint32_t> allowed = throughReference(place, state, access);
        std::vector<mir::MirPlace> effective;
        if (!place.projections.empty() && isDeref(place.projections.front().kind) &&
            isReferenceLocal(place.local)) {
            bool has_child = false;
            for (const std::uint32_t id : allowed) {
                if (id < report.loans.size() && report.loans[id].parent != kNoValue) {
                    has_child = true;
                }
            }
            for (const std::uint32_t id : allowed) {
                if (id >= report.loans.size()) {
                    continue;
                }
                if (has_child && report.loans[id].parent == kNoValue) {
                    continue;
                }
                mir::MirPlace resolved = report.loans[id].place;
                for (std::size_t projection = 1; projection < place.projections.size();
                     ++projection) {
                    resolved.projections.push_back(place.projections[projection]);
                }
                effective.push_back(std::move(resolved));
            }
        }
        if (effective.empty()) {
            effective.push_back(place);
        }
        if (place.root == mir::MirPlace::Root::Local) {
            const auto carrier = state.find(place.local);
            if (carrier != state.end()) {
                if (carrier->second.count(kMovedReference) != 0) {
                    const auto origin = moved_spans.find(place.local);
                    std::vector<std::pair<frontend::Span, std::string>> labels;
                    if (origin != moved_spans.end()) {
                        labels.push_back({origin->second, "value moved here"});
                    }
                    diagnose("E0402", function.blocks[b].instructions[i].span,
                             "use of moved reference", labels);
                    return;
                }
                for (const std::uint32_t id : carrier->second) {
                    bool conflict = false;
                    for (const mir::MirPlace& resolved : effective) {
                        if (hasConflictingChildForAccess(id, resolved, access, active)) {
                            conflict = true;
                            break;
                        }
                    }
                    if (conflict) {
                        diagnose(
                            "E0407", function.blocks[b].instructions[i].span,
                            "use of suspended parent reference",
                            {{report.loans[id].span, "parent loan is suspended by a live child"}});
                        return;
                    }
                }
            }
        }
        for (const mir::MirPlace& resolved : effective) {
            for (const std::uint32_t id : active) {
                if (id >= report.loans.size()) {
                    continue;
                }
                const Loan& loan = report.loans[id];
                if (!overlap(resolved, loan.place)) {
                    continue;
                }
                const bool is_write = access == "write" || access == "move" || access == "drop";
                if (allowed.find(id) != allowed.end()) {
                    continue;
                }
                if (hasActiveChild(id, active) && (resolved.local == loan.place.local)) {
                    diagnose("E0407", function.blocks[b].instructions[i].span,
                             "use of suspended parent reference",
                             {{loan.span, "parent loan is suspended by a live child"}});
                    return;
                }
                if (loan.mutable_loan || is_write) {
                    diagnose("E0404", function.blocks[b].instructions[i].span,
                             "conflicting " + access + " while place is borrowed",
                             {{loan.span,
                               loan.mutable_loan ? "mutable loan origin" : "shared loan origin"}});
                    return;
                }
            }
        }
    }

    [[nodiscard]] std::vector<std::pair<frontend::Span, std::string>>
    loanLabels(const std::set<std::uint32_t>& ids) const {
        std::vector<std::pair<frontend::Span, std::string>> labels;
        for (const std::uint32_t id : ids) {
            if (id < report.loans.size()) {
                labels.emplace_back(report.loans[id].span, report.loans[id].mutable_loan
                                                               ? "mutable loan origin"
                                                               : "shared loan origin");
            }
        }
        return labels;
    }

    void checkInstruction(std::size_t b, std::size_t i, const LocalSets& state) {
        const mir::MirInst& inst = function.blocks[b].instructions[i];
        std::set<std::uint32_t> active = activeLoans(b, i, state, true);
        switch (inst.kind) {
        case mir::MirInst::Kind::BoundsCheck: {
            if (inst.source_place.local >= function.locals.size() ||
                inst.bounds_index >= function.locals.size() ||
                inst.bounds_length >= function.locals.size()) {
                throw std::runtime_error("MIR bounds check operand out of range");
            }
            if (inst.source_place.local != kNoValue) {
                checkAccess(b, i, inst.source_place, "read", state, active);
            }
            if (inst.bounds_index != kNoValue) {
                checkAccess(b, i, localPlace(inst.bounds_index), "read", state, active);
            }
            if (inst.bounds_length != kNoValue) {
                checkAccess(b, i, localPlace(inst.bounds_length), "read", state, active);
            }
            return;
        }
        case mir::MirInst::Kind::BorrowShared:
        case mir::MirInst::Kind::BorrowMutable: {
            const bool wants_mutable = inst.kind == mir::MirInst::Kind::BorrowMutable;
            if (inst.reborrow) {
                const std::uint32_t source = inst.source_place.local;
                if (!isReferenceLocal(source)) {
                    diagnose("E0407", inst.span, "reborrow requires a reference");
                    return;
                }
                if (inst.source_place.projections.empty() ||
                    !isDeref(inst.source_place.projections.front().kind)) {
                    diagnose("E0407", inst.span,
                             "reborrow requires dereferencing the parent reference");
                    return;
                }
                const auto parents = state.find(source);
                if (parents == state.end() || parents->second.empty()) {
                    diagnose("E0407", inst.span, "reborrow requires a live reference carrier");
                    return;
                }
                if (parents->second.count(kMovedReference) != 0) {
                    diagnose("E0402", inst.span, "reborrow of a moved reference");
                    return;
                }
                for (const std::uint32_t parent : parents->second) {
                    const mir::MirPlace candidate = childPlace(parent, inst);
                    if (hasConflictingChild(parent, wants_mutable, active, candidate)) {
                        diagnose("E0407", inst.span,
                                 "parent reference is already suspended by a live reborrow",
                                 {{report.loans[parent].span, "parent loan origin"}});
                        return;
                    }
                    if (parent < report.loans.size() && wants_mutable &&
                        !report.loans[parent].mutable_loan) {
                        diagnose("E0407", inst.span,
                                 "cannot reborrow a shared reference as mutable",
                                 {{report.loans[parent].span, "shared loan origin"}});
                        return;
                    }
                }
            } else {
                checkAccess(b, i, inst.source_place,
                            wants_mutable ? "mutable borrow" : "shared borrow", state, active);
                if (!active.empty()) {
                    for (const std::uint32_t id : active) {
                        if (id < report.loans.size() &&
                            overlap(inst.source_place, report.loans[id].place) &&
                            (wants_mutable || report.loans[id].mutable_loan)) {
                            diagnose("E0404", inst.span,
                                     "conflicting borrow while place is borrowed",
                                     loanLabels({id}));
                            return;
                        }
                    }
                }
            }
            if (inst.dest != kNoValue) {
                if (isReferenceLocal(inst.dest)) {
                    checkReferenceWrite(b, i, inst.dest, active);
                } else {
                    checkAccess(b, i, localPlace(inst.dest), "write", state, active);
                }
            }
            return;
        }
        case mir::MirInst::Kind::Copy: {
            const std::uint32_t source = copySource(inst);
            if (inst.source_place.projections.empty() && isReferenceLocal(source) &&
                function.locals[source].mutable_reference) {
                diagnose("E0406", inst.span,
                         "mutable reference cannot be copied; move or reborrow it",
                         {{inst.span, "exclusive carrier"}});
                return;
            }
            checkAccess(
                b, i, inst.source_place.local != kNoValue ? inst.source_place : localPlace(source),
                "read", state, active);
            if (inst.dest_place.local != kNoValue) {
                checkAccess(b, i, inst.dest_place, "write", state, active);
            } else if (inst.dest != kNoValue) {
                if (isReferenceLocal(inst.dest)) {
                    checkReferenceWrite(b, i, inst.dest, active);
                } else {
                    checkAccess(b, i, localPlace(inst.dest), "write", state, active);
                }
            }
            return;
        }
        case mir::MirInst::Kind::Move: {
            if (hasDeref(inst.source_place)) {
                checkAccess(b, i, inst.source_place, "read", state, active);
            } else {
                checkAccess(b, i, inst.source_place, "move", state, active);
            }
            if (inst.dest_place.local != kNoValue) {
                if (inst.dest_place.projections.empty() &&
                    isReferenceLocal(inst.dest_place.local)) {
                    checkReferenceWrite(b, i, inst.dest_place.local, active);
                } else {
                    checkAccess(b, i, inst.dest_place, "write", state, active);
                }
            }
            return;
        }
        case mir::MirInst::Kind::Drop:
        case mir::MirInst::Kind::DropIfInitialized:
            checkAccess(b, i, inst.source_place, "drop", state, active);
            return;
        case mir::MirInst::Kind::StorageDead: {
            const std::uint32_t local = inst.source_place.local;
            for (const std::uint32_t id : active) {
                if (id < report.loans.size() && report.loans[id].place.local == local) {
                    diagnose("E0405", inst.span, "reference outlives referent storage",
                             {{report.loans[id].span, "borrow origin"}});
                    return;
                }
            }
            return;
        }
        case mir::MirInst::Kind::Call: {
            for (const std::uint32_t argument : inst.arguments) {
                checkAccess(b, i, localPlace(argument), "read", state, active);
            }
            if (inst.dest != kNoValue) {
                if (isReferenceLocal(inst.dest)) {
                    checkReferenceWrite(b, i, inst.dest, active);
                } else {
                    checkAccess(b, i, localPlace(inst.dest), "write", state, active);
                }
            }
            return;
        }
        case mir::MirInst::Kind::ConstInt:
        case mir::MirInst::Kind::ConstBool:
            if (inst.dest != kNoValue && !isReferenceLocal(inst.dest)) {
                checkAccess(b, i, localPlace(inst.dest), "write", state, active);
            }
            return;
        case mir::MirInst::Kind::Unary:
        case mir::MirInst::Kind::Cast:
            if (inst.lhs != kNoValue) {
                checkAccess(b, i, localPlace(inst.lhs), "read", state, active);
            }
            if (inst.dest != kNoValue && !isReferenceLocal(inst.dest)) {
                checkAccess(b, i, localPlace(inst.dest), "write", state, active);
            }
            return;
        case mir::MirInst::Kind::Binary:
            if (inst.lhs != kNoValue) {
                checkAccess(b, i, localPlace(inst.lhs), "read", state, active);
            }
            if (inst.rhs != kNoValue) {
                checkAccess(b, i, localPlace(inst.rhs), "read", state, active);
            }
            if (inst.dest != kNoValue && !isReferenceLocal(inst.dest)) {
                checkAccess(b, i, localPlace(inst.dest), "write", state, active);
            }
            return;
        default:
            return;
        }
    }

    [[nodiscard]] static bool hasDeref(const mir::MirPlace& place) {
        return std::any_of(
            place.projections.begin(), place.projections.end(),
            [](const mir::MirProjection& projection) { return isDeref(projection.kind); });
    }

    void checkReturn(std::size_t b, const LocalSets& state) {
        const mir::MirTerminator& term = function.blocks[b].terminator;
        if (term.kind != mir::MirTerminator::Kind::Return || !term.has_value) {
            return;
        }
        if (!isReferenceLocal(term.value)) {
            if (function.result_is_reference) {
                diagnose("E0405", term.span, "reference result returns a non-reference value");
            }
            return;
        }
        if (function.result_is_reference &&
            (function.locals[term.value].mutable_reference != function.result_mutable_reference ||
             function.locals[term.value].fat_reference != function.result_fat_reference)) {
            diagnose("E0405", term.span, "returned reference kind does not match the result type");
            return;
        }
        const auto found = state.find(term.value);
        if (found == state.end() || found->second.empty()) {
            diagnose("E0405", term.span, "returned reference is not live",
                     {{term.span, "returned carrier"}});
            return;
        }
        if (found->second.count(kMovedReference) != 0) {
            const auto origin = moved_spans.find(term.value);
            std::vector<std::pair<frontend::Span, std::string>> labels;
            if (origin != moved_spans.end()) {
                labels.push_back({origin->second, "value moved here"});
            }
            diagnose("E0402", term.span, "return of moved reference", labels);
            return;
        }
        for (const std::uint32_t id : found->second) {
            if (id >= report.loans.size()) {
                continue;
            }
            const Loan& loan = report.loans[id];
            if (loan.static_loan) {
                continue;
            }
            if (function.return_lifetime == mir::ReturnLifetime::Parameter && loan.parameter_loan &&
                loan.parameter == function.return_lifetime_parameter) {
                continue;
            }
            diagnose("E0405", term.span, "returned reference escapes its referent region",
                     {{loan.span, "borrow origin"}},
                     {"the function result lifetime does not tie this reference to an input"});
            return;
        }
    }

    static bool supportedKind(mir::MirInst::Kind kind) {
        switch (kind) {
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
            return true;
        }
        return false;
    }

    void solveRegions() {
        report.regions.resize(report.loans.size());
        for (const std::uint32_t id : own_loans) {
            const Loan& loan = report.loans[id];
            Region region;
            region.id = loan.region;
            const bool whole_function =
                loan.parameter_loan || loan.static_loan || loan.carrier == kNoValue;
            for (std::size_t b = 0; b < function.blocks.size(); ++b) {
                if (whole_function) {
                    region.points.insert(static_cast<std::uint32_t>(b));
                    continue;
                }
                bool live = false;
                for (std::size_t i = 0; i < point_before[b].size() && !live; ++i) {
                    for (const auto& [local, loans] : point_before[b][i]) {
                        if (loans.count(loan.id) != 0 && live_before[b][i].count(local) != 0) {
                            live = true;
                            break;
                        }
                    }
                }
                if (live || loan.origin_block == b) {
                    region.points.insert(static_cast<std::uint32_t>(b));
                }
            }
            report.regions[id] = std::move(region);
        }
        std::vector<std::pair<std::uint32_t, std::uint32_t>> function_outlives;
        for (const auto& pair : report.outlives) {
            if (own_loans.count(pair.first) != 0 && own_loans.count(pair.second) != 0) {
                function_outlives.push_back(pair);
            }
        }
        bool changed = true;
        while (changed) {
            changed = false;
            const std::vector<std::pair<std::uint32_t, std::uint32_t>> snapshot = function_outlives;
            for (const auto& [shorter, middle] : snapshot) {
                for (const auto& [inner, longer] : snapshot) {
                    if (middle != inner) {
                        continue;
                    }
                    const std::pair<std::uint32_t, std::uint32_t> derived{shorter, longer};
                    if (std::find(function_outlives.begin(), function_outlives.end(), derived) ==
                        function_outlives.end()) {
                        function_outlives.push_back(derived);
                        addOutlive(shorter, longer);
                        changed = true;
                    }
                }
            }
        }
        for (const auto& [shorter_id, longer_id] : function_outlives) {
            const std::set<std::uint32_t>& shorter = report.regions[shorter_id].points;
            const std::set<std::uint32_t>& longer = report.regions[longer_id].points;
            if (!std::includes(longer.begin(), longer.end(), shorter.begin(), shorter.end())) {
                diagnose("E0405", report.loans[shorter_id].span,
                         "region constraint cannot be satisfied",
                         {{report.loans[longer_id].span, "required outlives region"}});
            }
        }
    }

    void checkTerminator(std::size_t b, const LocalSets& state) {
        const mir::MirTerminator& term = function.blocks[b].terminator;
        if (term.kind != mir::MirTerminator::Kind::Branch ||
            term.condition >= function.locals.size()) {
            return;
        }
        std::set<std::uint32_t> active;
        for (const auto& [local, loans] : state) {
            if (isReferenceLocal(local) && block_live_out[b].count(local) != 0) {
                active.insert(loans.begin(), loans.end());
            }
        }
        for (const std::uint32_t id : active) {
            if (id < report.loans.size() &&
                overlap(localPlace(term.condition), report.loans[id].place) &&
                report.loans[id].mutable_loan) {
                diagnose("E0404", term.span, "condition read conflicts with a live borrow",
                         loanLabels({id}));
                return;
            }
        }
    }

    void run() {
        for (const mir::MirBlock& block : function.blocks) {
            for (const mir::MirInst& inst : block.instructions) {
                if (!supportedKind(inst.kind)) {
                    throw std::runtime_error("unsupported borrow construct");
                }
            }
        }
        if (function.entry >= function.blocks.size()) {
            return;
        }
        precreateLoans();
        solveForward();
        solveLiveness();
        for (std::size_t b = 0; b < function.blocks.size(); ++b) {
            const mir::MirBlock& block = function.blocks[b];
            for (std::size_t i = 0; i < block.instructions.size(); ++i) {
                checkInstruction(b, i, point_before[b][i]);
            }
            checkTerminator(b, after[b]);
            checkReturn(b, after[b]);
        }
        solveRegions();
        for (const mir::MirLocal& local : function.locals) {
            if (local.reference) {
                ++report.carriers;
            }
        }
    }
};

} // namespace

BorrowReport analyzeBorrowing(mir::MirProgram& program) {
    BorrowReport report;
    for (const mir::MirFunction& function : program.functions) {
        FunctionAnalysis analysis(function, report);
        analysis.run();
    }
    return report;
}

} // namespace langc::analysis
