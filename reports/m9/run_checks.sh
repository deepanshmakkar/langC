#!/usr/bin/env bash
# Reproducible M9 gate checks for the owner Debian WSL environment.
# Every command, exit code and test count is recorded under reports/m9/.
set -uo pipefail

ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"
export TMPDIR="$ROOT/.tmp"
mkdir -p "$TMPDIR" reports/m9/logs

SUMMARY="reports/m9/checks.tsv"
COUNTS="reports/m9/test_counts.tsv"
printf 'check\texpected\tactual\tstatus\tcommand\n' >"$SUMMARY"
printf 'configuration\ttest_count\tctest_summary\n' >"$COUNTS"
failures=0

run() {
    local name="$1"
    local expected="$2"
    shift 2
    local log="reports/m9/logs/${name}.log"
    local actual status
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
    printf '%s\t%s\t%s\t%s\t%s\n' "$name" "$expected" "$actual" "$status" "$*" >>"$SUMMARY"
    printf '%-32s %-6s rc=%s\n' "$name" "$status" "$actual"
}

record_count() {
    local configuration="$1"
    local log="reports/m9/logs/ctest-${configuration}.log"
    local count summary
    count="$(grep -o 'out of [0-9]*' "$log" | grep -o '[0-9]*' | tail -1)"
    summary="$(grep -o '[0-9]*% tests passed, [0-9]* tests failed out of [0-9]*' "$log" | head -1)"
    printf '%s\t%s\t%s\n' "$configuration" "${count:-unknown}" "${summary:-unknown}" >>"$COUNTS"
}

for compiler in g++ clang++; do
    if [ "$compiler" = "g++" ]; then tag=gcc; else tag=clang; fi
    rm -rf "$ROOT/build"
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
run format-check 0 clang-format --dry-run --Werror "${format_files[@]}"

mapfile -t tidy_files < <(git ls-files --cached --others --exclude-standard '*.cpp')
run clang-tidy 0 clang-tidy -p build/debug "${tidy_files[@]}"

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
run opt-determinism 0 bash -c 'mkdir -p build/m9 && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m9/d1.ll --opt=O1 --dump-passes 2>build/m9/d1.txt && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m9/d2.ll --opt=O1 --dump-passes 2>build/m9/d2.txt && cmp build/m9/d1.ll build/m9/d2.ll && cmp build/m9/d1.txt build/m9/d2.txt'
run opt-dump-contract 0 bash -c 'mkdir -p build/m9 && build/debug/langc build reports/m9/workloads/const_branch.lang --emit=llvm-ir -o build/m9/c.ll --opt=O1 --dump-passes 2>build/m9/c.txt && grep -q ";; after sccp (m9.sccp.1)" build/m9/c.txt && grep -q ";; after dce (m9.dce.1)" build/m9/c.txt'
run opt-level-contract 0 bash -c 'mkdir -p build/m9 && build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m9/o0.ll --opt=O0 2>/dev/null && ! grep -q "\bphi\b" build/m9/o0.ll'
run opt-invalid-level 2 bash -c 'build/debug/langc build reports/m9/workloads/fold_chain.lang --emit=llvm-ir -o build/m9/e.ll --opt=O2'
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
find reports/m9/logs -type f -exec sed -i 's/[[:space:]]*$//' {} +
run diff-check 0 git diff HEAD --check
run untracked-sources 0 bash -c 'test -z "$(git ls-files --others --exclude-standard "*.cpp" "*.h" "*.hpp")"'
run diff-whitespace 0 bash -c 'mkdir -p build/m9 && ! grep -nE "^\+.* $" reports/m9/M9.diff'
run diff-whitespace-selftest 0 bash -c 'mkdir -p build/m9 && cp reports/m9/M9.diff build/m9/ws.diff && printf "+trailing \n" >> build/m9/ws.diff && grep -qE "^\+.* $" build/m9/ws.diff'
run diff-hash 0 bash -c 'test "$(sha256sum reports/m9/M9.diff | cut -d" " -f1)" = "$(cat reports/m9/M9.diff.sha256)"'
run diff-matches-tree 0 bash -c 'git diff HEAD -- . ":(exclude)reports/m9/M9.diff" ":(exclude)reports/m9/M9.diff.sha256" ":(exclude)reports/m9/checks.tsv" ":(exclude)reports/m9/test_counts.tsv" ":(exclude)reports/m9/gate.out" ":(exclude)reports/m9/logs" | cmp - reports/m9/M9.diff'

printf '\nM9 checks: %s failure(s)\n' "$failures"
exit "$failures"
