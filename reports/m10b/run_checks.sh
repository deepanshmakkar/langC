#!/usr/bin/env bash
# Reproducible M10b gate checks for the owner Debian WSL environment.
# Every command, exit code and test count is recorded under reports/m10b/.
set -uo pipefail

ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"
export TMPDIR="$ROOT/.tmp"
mkdir -p "$TMPDIR" reports/m10b/logs

SUMMARY="reports/m10b/checks.tsv"
COUNTS="reports/m10b/test_counts.tsv"
# RESUME=1 skips rows already recorded as PASS, so a long gate can be completed in several
# invocations without repeating work; a plain run (RESUME unset) starts from an empty table.
resume="${RESUME:-0}"
kept=""
if [ "$resume" = 1 ] && [ -f "$SUMMARY" ]; then
    kept="$(mktemp)"
    cp "$SUMMARY" "$kept"
else
    printf 'check\texpected\tactual\tstatus\tcommand\n' >"$SUMMARY"
fi
printf 'configuration\ttest_count\tctest_summary\n' >"$COUNTS"
failures=0

has_pass() {
    awk -F'\t' -v name="$1" '$1 == name && $4 == "PASS" { found = 1 } END { exit !found }' "$kept"
}

run() {
    local name="$1"
    local expected="$2"
    shift 2
    local log="reports/m10b/logs/${name}.log"
    local actual status
    if [ -n "$kept" ] && has_pass "$name"; then
        printf '%-32s %-6s\n' "$name" SKIP-PASS
        return 0
    fi
    {
        printf '$ %s\n' "$*"
        "$@"
    } >"$log" 2>&1
    actual=$?
    if [ "$actual" -eq "$expected" ]; then
        status=PASS
    else
        status=FAIL
        failures=$((failures + 1))
    fi
    if [ -n "$kept" ] && has_pass "$name"; then
        :
    fi
    printf '%s\t%s\t%s\t%s\t%s\n' "$name" "$expected" "$actual" "$status" "$*" >>"$SUMMARY"
    printf '%-32s %-6s rc=%s\n' "$name" "$status" "$actual"
}

record_count() {
    local configuration="$1"
    local log="reports/m10b/logs/ctest-${configuration}.log"
    local count summary
    count="$(grep -o 'out of [0-9]*' "$log" | grep -o '[0-9]*' | tail -1)"
    summary="$(grep -o '[0-9]*% tests passed, [0-9]* tests failed out of [0-9]*' "$log" | head -1)"
    printf '%s\t%s\t%s\n' "$configuration" "${count:-unknown}" "${summary:-unknown}" >>"$COUNTS"
}

for compiler in g++ clang++; do
    if [ "$compiler" = "g++" ]; then tag=gcc; else tag=clang; fi
    # A resumed run keeps the tree it already built; a fresh run starts from scratch.
    [ -n "$kept" ] || rm -rf "$ROOT/build"
    for preset in debug release asan ubsan; do
        run "configure-${tag}-${preset}" 0 env CXX="$compiler" cmake --preset "$preset"
        run "build-${tag}-${preset}" 0 cmake --build --preset "$preset"
        run "ctest-${tag}-${preset}" 0 ctest --preset "$preset" -j4
        record_count "${tag}-${preset}"
    done
    if [ "$tag" = "clang" ]; then
        run "configure-clang-asan-ubsan" 0 env CXX="$compiler" cmake --preset asan-ubsan
        run "build-clang-asan-ubsan" 0 cmake --build --preset asan-ubsan
        run "ctest-clang-asan-ubsan" 0 ctest --preset asan-ubsan -j4
        record_count "clang-asan-ubsan"
    fi
done

mapfile -t format_files < <(git ls-files --cached --others --exclude-standard '*.cpp' '*.h' '*.hpp')
run mutation-count 0 bash -c 'mkdir -p build/m10b && awk "/^(run_mutant|disable_pass|disable_check) /{print \$2}" reports/m10b/mutations.sh | sort > build/m10b/mut-calls.txt && sed -n "s/^MUTANT \([^ ]*\) killed.*/\1/p" reports/m10b/mutations.log | sort > build/m10b/mut-killed.txt && test "$(uniq -d build/m10b/mut-calls.txt | wc -l)" -eq 0 && cmp -s build/m10b/mut-calls.txt build/m10b/mut-killed.txt && cmp -s build/m10b/mut-calls.txt reports/m10b/mutation-labels.txt'

run format-check 0 clang-format --dry-run --Werror "${format_files[@]}"

mapfile -t tidy_files < <(git ls-files --cached --others --exclude-standard '*.cpp')
run clang-tidy 0 bash reports/m10b/tidy.sh "${tidy_files[@]}"

run version-output 0 build/debug/langc version
run version-contract 0 bash tests/version/version_contract_test.sh build/debug/langc
run help 0 build/debug/langc --help
run check-help 0 build/debug/langc check --help
run unknown-command 2 build/debug/langc bogus
run check-contract 0 bash tests/m2/frontend_contract_test.sh build/debug/langc
run m2-golden 0 bash tests/m2/golden_test.sh build/debug/langc
run bridge-contract 0 bash tests/bridge/bridge_contract_test.sh build/debug/langc
run sema-tests 0 build/debug/langc_sema_tests
run ssa-tests 0 build/debug/langc_ssa_tests
run ssa-ir-tests 0 build/debug/langc_ssa_ir_tests
run ssa-opt-tests 0 build/debug/langc_ssa_opt_tests
# The randomized invariant generator lives in the same binary; ssa-opt-tests runs it, so there
# is no separate row (a duplicate row would inflate the evidence, not add a check).
run opt-differential 0 bash tests/m9/opt_differential.sh build/debug/langc
run opt-o2-differential 0 bash reports/m10b/opt_differential.sh
run opt-determinism 0 bash -c 'mkdir -p build/m10b && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m10b/d1.ll --opt=O1 --dump-passes 2>build/m10b/d1.txt && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m10b/d2.ll --opt=O1 --dump-passes 2>build/m10b/d2.txt && cmp build/m10b/d1.ll build/m10b/d2.ll && cmp build/m10b/d1.txt build/m10b/d2.txt'
run opt-dump-contract-o1 0 bash -c 'mkdir -p build/m10b && build/debug/langc build reports/m9/workloads/const_branch.lang --emit=llvm-ir -o build/m10b/c1.ll --opt=O1 --dump-passes 2>build/m10b/c1.txt && sed -n "s/^;; after \([^ ]* ([^)]*)\).*/\1/p" build/m10b/c1.txt > build/m10b/s1.txt && diff build/m10b/s1.txt reports/m10b/pipeline-O1.txt'
run opt-dump-contract-o2 0 bash -c 'mkdir -p build/m10b && build/debug/langc build reports/m9/workloads/const_branch.lang --emit=llvm-ir -o build/m10b/c2.ll --opt=O2 --dump-passes 2>build/m10b/c2.txt && sed -n "s/^;; after \([^ ]* ([^)]*)\).*/\1/p" build/m10b/c2.txt > build/m10b/s2.txt && diff build/m10b/s2.txt reports/m10b/pipeline-O2.txt'
run ssa-opt-test-registration 0 bash -c 'mkdir -p build/m10b && sed -n "s/^    run(\"\\([^\"]*\\)\".*/\\1/p" tests/unit/ssa_opt_test.cpp | sort > build/m10b/run-names && sed -n "s/^void \\(test[A-Za-z0-9_]*\\).*/\\1/p" tests/unit/ssa_opt_test.cpp | sort > build/m10b/def-names && test "$(sort -u build/m10b/run-names | wc -l)" -eq "$(wc -l < build/m10b/run-names)" && cmp -s build/m10b/run-names build/m10b/def-names'
run opt-contracts 0 bash -c 'for contract in m10b.sroa.1 m10b.promote.1 m10b.alias.1 m10b.sf.1 m10b.lcse.1 m10b.dse.1 m10b.licm.2; do grep -q "\`$contract\`" reports/m10b/M10B_IMPLEMENTATION.md || exit 1; done'
run m10b-clang-accepts-ir 0 bash -c 'mkdir -p build/m10b && build/debug/langc_llvm_memory_tests build/m10b/memory.ll && clang -x ir -c build/m10b/memory.ll -o build/m10b/memory.o'
run m10b-memory-differential 0 bash -c 'mkdir -p build/m10b/tmp && export TMPDIR="$PWD/build/m10b/tmp" && for level in O0 O1 O2; do build/debug/langc_llvm_memory_tests build/m10b/mem.$level.ll $level || exit 1; clang build/m10b/mem.$level.ll reports/m10b/mem_wrapper.c build/debug/runtime/liblangc_runtime.a -o build/m10b/mem.$level 2>/dev/null || exit 1; done && test "$(build/m10b/mem.O0)" = 9 && test "$(build/m10b/mem.O1)" = 9 && test "$(build/m10b/mem.O2)" = 9'
run m10b-byte-equality 0 bash reports/m10b/byte_equality.sh
run opt-o2-determinism 0 bash -c 'mkdir -p build/m10b && build/debug/langc build reports/m9/workloads/dup_expr.lang --emit=llvm-ir -o build/m10b/e1.ll --opt=O2 --dump-passes 2>build/m10b/e1.txt && build/debug/langc build reports/m9/workloads/dup_expr.lang --emit=llvm-ir -o build/m10b/e2.ll --opt=O2 --dump-passes 2>build/m10b/e2.txt && cmp build/m10b/e1.ll build/m10b/e2.ll && cmp build/m10b/e1.txt build/m10b/e2.txt'
run m10b-mutations 0 bash reports/m10b/mutations.sh
run opt-level-contract 0 bash -c 'mkdir -p build/m10b && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m10b/o0.ll --opt=O0 2>/dev/null && ! grep -q "\bphi\b" build/m10b/o0.ll'
run opt-invalid-level 2 bash -c 'build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m10b/x.ll --opt=O3'
run ssa-opt-tests-asan 0 build/asan/langc_ssa_opt_tests
run ssa-opt-tests-ubsan 0 build/ubsan/langc_ssa_opt_tests
run ssa-opt-tests-asan-ubsan 0 build/asan-ubsan/langc_ssa_opt_tests
run ownership-tests 0 build/debug/langc_ownership_tests
run borrow-tests 0 build/debug/langc_borrow_tests
run generics-tests 0 build/debug/langc_generics_tests
run closure-tests 0 build/debug/langc_closure_tests
run generics-tests-asan 0 build/asan/langc_generics_tests
run closure-tests-asan 0 build/asan/langc_closure_tests
run generics-tests-ubsan 0 build/ubsan/langc_generics_tests
run closure-tests-ubsan 0 build/ubsan/langc_closure_tests
run generics-tests-asan-ubsan 0 build/asan-ubsan/langc_generics_tests
run closure-tests-asan-ubsan 0 build/asan-ubsan/langc_closure_tests
run ssa-ir-tests-asan 0 build/asan/langc_ssa_ir_tests
run ssa-ir-tests-ubsan 0 build/ubsan/langc_ssa_ir_tests
run ssa-ir-tests-asan-ubsan 0 build/asan-ubsan/langc_ssa_ir_tests
run m4-differential 0 bash tests/m4/differential_test.sh build/debug/langc build/debug/langc_evaluator_driver
run sema-contract 0 bash tests/m3/semantic_contract_test.sh build/debug/langc
run m4-e2e 0 bash tests/m4/end_to_end_test.sh build/debug/langc
run m4-e2e-asan 0 bash tests/m4/end_to_end_test.sh build/asan/langc
run m4-e2e-ubsan 0 bash tests/m4/end_to_end_test.sh build/ubsan/langc
run m4-e2e-asan-ubsan 0 bash tests/m4/end_to_end_test.sh build/asan-ubsan/langc
run m2-fuzz 0 build/debug/langc_frontend_fuzz_smoke
run cmake-presets 0 cmake --list-presets
run ci-yaml 0 python3 -c 'import yaml; yaml.safe_load(open(".github/workflows/ci.yml"))'
run elf-header 0 readelf -h build/debug/langc
run asan-instrumentation 0 bash -c 'nm -a build/asan/langc | grep -q __asan_report'
run ubsan-instrumentation 0 bash -c 'nm -a build/ubsan/langc | grep -q __ubsan_handle'
run asan-runtime-instrumentation 0 bash -c 'nm -a build/asan/langc_runtime_tests | grep -q __asan_report'
run ubsan-runtime-instrumentation 0 bash -c 'nm -a build/ubsan/langc_runtime_tests | grep -q __ubsan_handle'
run asan-frontend-instrumentation 0 bash -c 'nm -a build/asan/langc | grep -q __asan_report'
run ubsan-frontend-instrumentation 0 bash -c 'nm -a build/ubsan/langc | grep -q __ubsan_handle'
run asan-sema-instrumentation 0 bash -c 'nm -a build/asan/langc_sema_tests | grep -q __asan_report'
run ubsan-sema-instrumentation 0 bash -c 'nm -a build/ubsan/langc_sema_tests | grep -q __ubsan_handle'
run asan-generics-instrumentation 0 bash -c 'nm -a build/asan/langc_generics_tests | grep -q __asan_report'
run ubsan-generics-instrumentation 0 bash -c 'nm -a build/ubsan/langc_generics_tests | grep -q __ubsan_handle'
run asan-closure-instrumentation 0 bash -c 'nm -a build/asan/langc_closure_tests | grep -q __asan_report'
run ubsan-closure-instrumentation 0 bash -c 'nm -a build/ubsan/langc_closure_tests | grep -q __ubsan_handle'
run release-uninstrumented 0 bash -c 'test -x build/release/langc && ! nm -a build/release/langc | grep -q __asan_report'
run ctest-debug-no-tmpdir 0 env -u TMPDIR ctest --preset debug

# Tool output can carry trailing blanks; normalize captured logs before the tree check.
find reports/m10b/logs -type f -exec sed -i 's/[[:space:]]*$//' {} +
run diff-check 0 git diff HEAD --check
run untracked-sources 0 bash -c 'test -z "$(git ls-files --others --exclude-standard "*.cpp" "*.h" "*.hpp")"'
run diff-whitespace 0 bash -c 'mkdir -p build/m10b && ! grep -nE "^\+.* $" reports/m10b/M10B.diff'
run diff-whitespace-selftest 0 bash -c 'mkdir -p build/m10b && cp reports/m10b/M10B.diff build/m10b/ws.diff && printf "+trailing \n" >> build/m10b/ws.diff && grep -qE "^\+.* $" build/m10b/ws.diff'
run diff-hash 0 bash -c 'test "$(sha256sum reports/m10b/M10B.diff | cut -d" " -f1)" = "$(cat reports/m10b/M10B.diff.sha256)"'
run diff-matches-tree 0 bash -c 'git diff HEAD -- . ":(exclude)reports/m10b/M10B.diff" ":(exclude)reports/m10b/M10B.diff.sha256" ":(exclude)reports/m10b/checks.tsv" ":(exclude)reports/m10b/test_counts.tsv" ":(exclude)reports/m10b/gate.out" ":(exclude)reports/m10b/logs" ":(exclude)reports/m10b/mutations.log" ":(exclude)reports/m10b/byte_equality.tsv" ":(exclude)reports/m10b/opt_vs_baseline_578c1ae.tsv" ":(exclude)reports/m10b/baseline_578c1ae.tsv" | cmp - reports/m10b/M10B.diff'

printf '\nM10 checks: %s failure(s)\n' "$failures"
exit "$failures"
