#!/usr/bin/env bash
# Captures the M10 baseline (M9 head 476198c) with the optimizer off, for later M10a comparison.
# Environment: WSL2 Debian, gcc 14.2.0, clang 19.1.7, release preset, LLVM step pinned to -O0.
set -uo pipefail
root="$(git rev-parse --show-toplevel)"
cd "$root"
compiler="${1:-build/release/langc}"
out="reports/m10b/baseline_578c1ae.tsv"
scratch="build/m10b/baseline"
mkdir -p "$scratch"
printf 'workload\tir_o0_bytes\tir_o1_bytes\texe_o0_bytes\texe_o1_bytes\trun_o0_ms\trun_o1_ms\tstatus_o0\tstatus_o1\n' >"$out"

best_of() {
    local best=999999
    for _ in 1 2 3 4 5; do
        local start end ms
        start=$(date +%s%N)
        "$@" >/dev/null 2>&1
        end=$(date +%s%N)
        ms=$(( (end - start) / 1000000 ))
        if [ "$ms" -lt "$best" ]; then best=$ms; fi
    done
    echo "$best"
}

for source in tests/m4/corpus/*.lang reports/m9/workloads/*.lang; do
    name="$(basename "$source" .lang)"
    "$compiler" build "$source" --emit=llvm-ir -o "$scratch/$name.o0.ll" --opt=O0 >/dev/null 2>&1
    "$compiler" build "$source" --emit=llvm-ir -o "$scratch/$name.o1.ll" --opt=O1 >/dev/null 2>&1
    "$compiler" build "$source" -o "$scratch/$name.o0" --opt=O0 >/dev/null 2>&1
    "$compiler" build "$source" -o "$scratch/$name.o1" --opt=O1 >/dev/null 2>&1
    ir0=$(wc -c <"$scratch/$name.o0.ll")
    ir1=$(wc -c <"$scratch/$name.o1.ll")
    exe0=$(wc -c <"$scratch/$name.o0")
    exe1=$(wc -c <"$scratch/$name.o1")
    { "$scratch/$name.o0" >/dev/null 2>&1; } 2>/dev/null
    status0=$?
    { "$scratch/$name.o1" >/dev/null 2>&1; } 2>/dev/null
    status1=$?
    ms0=$(best_of "$scratch/$name.o0")
    ms1=$(best_of "$scratch/$name.o1")
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$ir0" "$ir1" "$exe0" "$exe1" \
        "$ms0" "$ms1" "$status0" "$status1" >>"$out"
done
cat "$out"
