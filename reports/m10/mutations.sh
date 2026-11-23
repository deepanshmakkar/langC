#!/usr/bin/env bash
# M10a mutation harness: every pass must be load-bearing for tests/unit/ssa_opt_test.cpp.
# Each mutation is a single textual patch to src/ssa/opt.cpp that must turn the suite red.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"
mkdir -p build/m10
backup=build/m10/opt.bak
cp src/ssa/opt.cpp "$backup"
failures=0

mutate() {
    local name="$1" from="$2" to="$3"
    python3 - "$from" "$to" <<'PY' || { echo "$name PATCH-FAILED"; failures=$((failures + 1)); return; }
import sys
src, dst = sys.argv[1], sys.argv[2]
path = "src/ssa/opt.cpp"
text = open(path).read()
if text.count(src) != 1:
    sys.exit(1)
open(path, "w").write(text.replace(src, dst))
PY
    if ! cmake --build --preset debug >/dev/null 2>&1; then
        echo "$name BUILD-FAILED"
        failures=$((failures + 1))
    else
        ./build/debug/langc_ssa_opt_tests >/dev/null 2>&1
        local rc=$?
        if [ "$rc" -eq 0 ]; then
            echo "$name STILL-GREEN"
            failures=$((failures + 1))
        else
            echo "$name red rc=$rc"
        fi
    fi
    cp "$backup" src/ssa/opt.cpp
}

mutate no-edge-tracking \
    'const bool known = condition.state == 1 && condition.type == TypeKind::Bool;' \
    'const bool known = false;'
mutate no-preheader 'bool canonicalizeLoops(SsaFunction& function) {' 'bool canonicalizeLoops(SsaFunction& function) { return false;'
mutate no-licm 'bool licm(SsaFunction& function) {' 'bool licm(SsaFunction& function) { return false;'
mutate no-iv 'bool ivSimplify(SsaFunction& function) {' 'bool ivSimplify(SsaFunction& function) { return false;'
mutate no-strength-reduce 'bool strengthReduce(SsaFunction& function) {' 'bool strengthReduce(SsaFunction& function) { return false;'
mutate no-adce 'bool adce(SsaFunction& function) {' 'bool adce(SsaFunction& function) { return false;'
mutate no-inline 'bool inlineFunctions(SsaProgram& program) {' 'bool inlineFunctions(SsaProgram& program) { return false;'
mutate no-tail-inline 'if (callee.blocks.size() == 1 && callee.blocks[0].phis.empty() &&' 'if (false && callee.blocks[0].phis.empty() &&'
mutate no-inline-phi-retarget 'if (incoming.first == split_block) {
                            incoming.first = continuation;' 'if (incoming.first == split_block) {
                            (void)split_block;'
mutate no-duplicate-name-guard 'if (index.size() != program.functions.size()) {' 'if (false) {'
mutate no-inline-entry-phi-guard '!callee.blocks[callee.entry].phis.empty()) {' 'false) {'
mutate no-refusal-value-rollback 'caller.values.resize(original_values);
                return false;
            }
            const std::uint32_t base' 'return false;
            }
            const std::uint32_t base'
mutate sr-self-loop-header 'if (induction.latch == induction.header) {' 'if (false) {'
mutate no-eq-ne-range 'if (op == sema::HirExpr::BinaryOp::Equal || op == sema::HirExpr::BinaryOp::NotEqual) {' 'if (false) {'
mutate no-unreachable-callee-guard 'if (call.dest != kNoValue && returns.empty()) {' 'if (false) {'
mutate no-single-site-tail-requirement 'if (only_tail) {' 'if (only_tail && false) {'
mutate no-iv-header-guard '!loop.members[index] || index == induction.header' '!loop.members[index]'
mutate no-branch-phi-retarget 'split_targets.push_back(block.terminator.true_target);
                split_targets.push_back(block.terminator.false_target);' ''

mutate no-adce-join-phi-guard 'if (!function.blocks[join].phis.empty()) {' 'if (false) {'
mutate no-phi-marking-dce 'for (const SsaPhi& phi : block.phis) {
            for (const auto& incoming : phi.incoming) {
                mark(incoming.second);' 'for (const SsaPhi& phi : block.phis) {
            for (const auto& incoming : phi.incoming) {
                (void)incoming;'

cp "$backup" src/ssa/opt.cpp
cmake --build --preset debug >/dev/null 2>&1
./build/debug/langc_ssa_opt_tests >/dev/null 2>&1 || { echo "baseline broken after restore"; failures=$((failures + 1)); }
echo "mutations: $failures failure(s)"
exit "$failures"
