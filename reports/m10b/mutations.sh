#!/usr/bin/env bash
# M10b mutation harness: every new invariant and every new transformation must be load-bearing.
# Each mutant is applied to one source expression, rebuilt and run through langc_ssa_opt_tests;
# a mutant that still passes means the suite does not pin the behaviour it claims.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"
OPT="src/ssa/opt.cpp"
SSA="src/ssa/ssa.cpp"
SCRATCH="build/m10b/mut"
mkdir -p "$SCRATCH"
LOG="reports/m10b/mutations.log"
: >"$LOG"
# One pristine copy per mutated file, taken before any mutant runs. A per-mutant backup is not
# enough: if a run is interrupted (or a mutant's own backup is already mutated), the tree drifts
# and the next "restore" writes the mutation back.
ORIG="$SCRATCH/original"
mkdir -p "$ORIG"
MUTATED_FILES=("src/ssa/opt.cpp" "src/ssa/ssa.cpp" "src/ssa/typed.cpp" "src/llvm/llvm_ir.cpp")
restore_sources() {
    # `target`, not `file`: bash functions see their caller's locals, and clobbering run_mutant's
    # `file` silently redirected mutants to the wrong source file.
    for target in "${MUTATED_FILES[@]}"; do
        [ -f "$ORIG/$(basename "$target")" ] && cp "$ORIG/$(basename "$target")" "$target"
    done
}
for target in "${MUTATED_FILES[@]}"; do
    cp "$target" "$ORIG/$(basename "$target")"
done
trap restore_sources EXIT INT TERM
failures=0

apply() { # file, old, new
    python3 - "$1" "$2" "$3" <<'PY'
import sys
path, old, new = sys.argv[1], sys.argv[2], sys.argv[3]
text = open(path).read()
assert old in text, "mutation anchor not found in " + path
open(path, "w").write(text.replace(old, new, 1))
PY
}

run_mutant() { # label, file, old, new, [binary]
    local label="$1" file="$2" old="$3" new="$4"
    local binary="${5:-./build/debug/langc_ssa_opt_tests}"
    restore_sources
    if ! apply "$file" "$old" "$new"; then
        restore_sources
        echo "MUTANT $label APPLY-FAILED" | tee -a "$LOG"
        failures=1
        return
    fi
    local build_rc=0 test_rc=0
    cmake --build --preset debug >"$SCRATCH/build.log" 2>&1 || build_rc=$?
    if [ "$build_rc" -eq 0 ]; then
        "$binary" >"$SCRATCH/test.log" 2>&1 || test_rc=$?
    fi
    restore_sources
    if [ "$build_rc" -ne 0 ]; then
        echo "MUTANT $label BUILD-FAILED rc=$build_rc" | tee -a "$LOG"
        failures=1
    elif [ "$test_rc" -eq 0 ]; then
        echo "MUTANT $label SURVIVED (suite still green)" | tee -a "$LOG"
        failures=1
    else
        # Keep the diagnostic so the log shows *why* a mutant died, not only that it did.
        local reason
        reason="$(grep -m1 -E 'Assertion|FAILED|terminate called|what\(\)|memory iteration|missing diagnostic|SSA ' "$SCRATCH/test.log" 2>/dev/null | cut -c1-160)"
        echo "MUTANT $label killed rc=$test_rc :: ${reason:-no diagnostic captured}" | tee -a "$LOG"
    fi
}

disable_pass() { # label, function name
    run_mutant "$1" "$OPT" "bool $2(SsaFunction& function) {" \
        "bool $2(SsaFunction& function) {
    if (true) {
        return false;
    }"
}

disable_check() { # label, message
    run_mutant "$1" "$SSA" "throw std::runtime_error(\"$2\");" "(void)0;"
}

disable_pass no-slot-promote slotPromote
disable_pass no-store-forward storeForward
disable_pass no-load-cse loadCse
disable_pass no-dse deadStoreElimination
disable_pass no-sroa sroa
disable_pass no-load-licm loadLicm
run_mutant no-inline-slot-refusal "$OPT" "    if (!callee.slots.empty()) {
        // A slot is zero-initialized per call and lives in the callee's entry block; inlining
        // would move it into the caller's entry block and change its lifetime.
        return false;
    }" ""
disable_check no-slot-alloca "SSA slot has no alloca"
disable_check no-effect-range "SSA effect declaration function out of range"
disable_check no-effect-duplicate "SSA duplicate effect declaration"
disable_check no-alloca-entry "SSA alloca outside the entry block"
disable_check no-duplicate-alloca "SSA duplicate alloca for slot"
disable_check no-address-bind "SSA memory access address is not an alloca"
disable_check no-width-power "SSA memory access width is not a power of two"
disable_check no-scalar-whole-slot "SSA scalar access must cover the whole slot"
disable_check no-load-type "SSA load result type mismatch"
disable_check no-store-type "SSA store value type mismatch"
disable_check no-address-return "SSA address value returned"
run_mutant no-store-root "$OPT" "            if (mayTrap(inst) || inst.kind == SsaInst::Kind::Store) {" "            if (mayTrap(inst)) {"
run_mutant promote-dominance-reversed "$OPT" "            const bool later_block = load.block != store.block && dom[load.block][store.block];" "            const bool later_block = load.block != store.block && dom[store.block][load.block];"
run_mutant promote-aggregate-allowed "$OPT" "        if (function.slots[slot_index].aggregate != kNoValue) {
            continue;
        }" "        if (false) {
            continue;
        }"
run_mutant alias-must-may "$OPT" "    if (left.slot == right.slot && left.offset == right.offset && left.width == right.width) {
        return Alias::MustAlias;
    }" "    if (false) {
        return Alias::MustAlias;
    }"
run_mutant alias-default "$OPT" "    if (left.slot == right.slot && left.offset == right.offset && left.width == right.width) {
        return Alias::MustAlias;
    }
    return Alias::MayAlias;
}" "    if (left.slot == right.slot && left.offset == right.offset && left.width == right.width) {
        return Alias::MustAlias;
    }
    return Alias::NoAlias;
}"
run_mutant load-cse-call-barrier "$OPT" "                // aliasOf answers MayAlias for a call, so one test covers both barriers.
                if (memoryWriter(prior) && aliasOf(prior, load) != Alias::NoAlias) {
                    break;
                }
            }
            if (!merged) {" "            }
            if (!merged) {"
run_mutant store-forward-barrier "$OPT" "                if (memoryWriter(prior) && aliasOf(prior, load) != Alias::NoAlias) {
                    break;
                }
            }
            if (!forwarded) {" "            }
            if (!forwarded) {"
run_mutant dse-call-barrier "$OPT" "                if (memoryWriter(later) && aliasOf(later, store) != Alias::NoAlias) {
                    break;
                }" "                if (false) {
                    break;
                }"
run_mutant load-licm-call-sentinel "$OPT" "                if (inst.kind == SsaInst::Kind::Call && memoryWriter(inst)) {
                    written.push_back(kNoValue);
                }" "                if (inst.kind == SsaInst::Kind::Call && memoryWriter(inst)) {
                }"
run_mutant load-licm-store-barrier "$OPT" "                if (inst.kind == SsaInst::Kind::Store) {
                    written.push_back(inst.address);
                }" "                if (inst.kind == SsaInst::Kind::Store) {
                }"
run_mutant bool-slot-typed "src/ssa/typed.cpp" "            return slot.aggregate == langc::ssa::kNoValue ? scalarFromSema(slot.element)" \
    "            return slot.aggregate == langc::ssa::kNoValue ? scalar(Type::Kind::I32)"
run_mutant bool-slot-llvm "src/llvm/llvm_ir.cpp" "        return llvmType(slot.element);" \
    "        return llvmType(sema::TypeKind::I32);" ./build/debug/langc_llvm_memory_tests
run_mutant store-projection-unit "src/ssa/typed.cpp" "                        inst.opcode = Opcode::Store;
                        // The typed store rule compares the instruction type with the pointee.
                        inst.type = scalarFromSema(accessed);" \
    "                        inst.opcode = Opcode::Store;
                        inst.type = scalar(Type::Kind::Unit);"
run_mutant alloca-dest-range "$SSA" "                if (inst.dest >= function.values.size()) {" \
    "                if (false) {"
run_mutant sccp-load-overdefined "$OPT" "        if (inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Alloca) {" \
    "        if (false && inst.kind == SsaInst::Kind::Load) {"
run_mutant dce-erases-alloca "$OPT" "inst.kind != SsaInst::Kind::Alloca &&" \
    "true &&"
run_mutant no-zero-init "src/llvm/llvm_ir.cpp" "            out << \"  store \" << slotType(function, function.slots[inst.slot])
                << \" zeroinitializer, ptr \" << value(inst.dest) << \", align \"
                << function.slots[inst.slot].alignment << '\\n';" "" ./build/debug/langc_llvm_memory_tests
run_mutant no-effect-equality "$SSA" "                if (inst.effects != effectsFor(program, inst)) {" "                if (false) {"
disable_check no-class-table "SSA value class table size mismatch"
disable_check no-canonical-layout "SSA aggregate layout is not canonical"
disable_check no-field-exact "SSA aggregate access is not an exact field"
disable_check no-scalar-slot-size "SSA scalar slot size mismatch"
disable_check no-class-closure "SSA address values must be alloca results"
disable_check no-address-phi "SSA phi operand is an address"
run_mutant gvn-merges-memory "$OPT" "            if (inst.kind == SsaInst::Kind::Call || inst.kind == SsaInst::Kind::Alloca ||
                inst.kind == SsaInst::Kind::Load || inst.kind == SsaInst::Kind::Store ||
                inst.dest == kNoValue) {" \
    "            if (inst.kind == SsaInst::Kind::Call || inst.dest == kNoValue) {"
run_mutant inline-drops-class-copy "$OPT" "                    caller.value_class.push_back(value < callee.value_class.size()" \
    "                    (void)0; if (false) caller.value_class.push_back(value < callee.value_class.size()"
run_mutant printer-hides-slot "$OPT" "                out << \"alloca slot\" << inst.slot << ' ' << typeText(inst.type);" \
    "                out << \"alloca\" << ' ' << typeText(inst.type);"
run_mutant call-unknown-not-thrown "$SSA" "            throw std::runtime_error(\"SSA call to unknown function\");" \
    "            (void)0;"
run_mutant call-missing-not-thrown "$SSA" "            throw std::runtime_error(\"SSA call to \" + inst.callee + \" has no effect declaration\");" \
    "            (void)0;"

# Tool and compiler output can carry trailing blanks; the gate compares staged whitespace.
sed -i 's/[[:space:]]*$//' "$LOG"
# Restore-then-rebuild: the harness leaves the last mutant's binary behind, so the tree must be
# rebuilt from the restored sources before anything else uses build/debug.
cmake --build --preset debug >"$SCRATCH/rebuild.log" 2>&1 || failures=$((failures + 1))
./build/debug/langc_ssa_opt_tests >"$SCRATCH/restored.log" 2>&1 || failures=$((failures + 1))

if [ "$failures" -ne 0 ]; then
    echo "FAIL: at least one mutant survived or failed to build" >&2
fi
exit "$failures"
