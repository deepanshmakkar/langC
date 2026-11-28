#!/usr/bin/env bash
set -uo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$root"
report="$root/reports/m11/GATE_RESULTS.tsv"
: >"$report"
printf 'check\texit\ttests\tevidence\n' >>"$report"
failures=0

run() {
    local name="$1" log="$2" count="-" actual=0 text
    shift 2
    printf '$' >>"$report.commands"
    printf ' %q' "$@" >>"$report.commands"
    printf '\n' >>"$report.commands"
    "$@" >"$log" 2>&1 || actual=$?
    if [[ "$name" == ctest-* ]]; then
        text="$(<"$log")"
        if [[ "$text" =~ out\ of\ ([0-9]+) ]]; then count="${BASH_REMATCH[1]}"; fi
    fi
    printf '%s\t%s\t%s\t%s\n' "$name" "$actual" "$count" "$log" >>"$report"
    if [ "$actual" -ne 0 ]; then failures=$((failures + 1)); fi
}

: >"$report.commands"
run shell-syntax reports/m11/shell-syntax.log bash -c \
    'for script in tests/m11/*.sh; do bash -n "$script" || exit; done'
run format reports/m11/format.log clang-format --dry-run --Werror \
    include/langc/backend/machine_ir.h include/langc/backend/x86_64.h \
    src/backend/machine_ir.cpp src/backend/x86_64.cpp src/driver/main.cpp \
    runtime/src/runtime_math.cpp tests/unit/machine_ir_test.cpp
run diff-check reports/m11/diff-check.log git diff --check

for config in debug release asan ubsan asan-ubsan; do
    compiler=clang++
    run "configure-$config" "reports/m11/final-configure-$config.log" \
        env CXX="$compiler" cmake --preset "$config"
    run "build-$config" "reports/m11/final-build-$config.log" \
        cmake --build "build/$config" -j2
    run "ctest-$config" "reports/m11/final-ctest-$config.log" \
        ctest --test-dir "build/$config" --output-on-failure
    run "inventory-$config" "reports/m11/unit-$config.log" \
        "build/$config/langc_machine_ir_tests" --inventory "reports/m11/descriptor-inventory-$config.tsv"
    run "evidence-$config" "reports/m11/evidence-$config.log" \
        tests/m11/evidence.sh "$config"
done

run configure-gcc reports/m11/final-configure-gcc.log \
    env CXX=g++ cmake --preset debug -B build/m11-gcc
run build-gcc reports/m11/final-build-gcc.log cmake --build build/m11-gcc -j2
run ctest-gcc reports/m11/final-ctest-gcc.log \
    env LANGC_CXX=g++ ctest --test-dir build/m11-gcc --output-on-failure
run native-final reports/m11/native-final.log tests/m11/native_test.sh build/debug/langc
run tidy reports/m11/tidy.log clang-tidy -p build/debug \
    src/backend/machine_ir.cpp src/backend/x86_64.cpp src/driver/main.cpp \
    runtime/src/runtime_math.cpp tests/unit/machine_ir_test.cpp

printf 'failed_checks\t%s\n' "$failures" >>"$report"
[ "$failures" -eq 0 ]
