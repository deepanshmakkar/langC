#!/usr/bin/env bash
# M10a measurements: same workloads and environment as the M8/M9 baselines,
# O0/O1/O2 compared with the LLVM step pinned to -O0.
set -uo pipefail
root="$(git rev-parse --show-toplevel)"
cd "$root"
compiler="${1:-build/release/langc}"
out="reports/m10b/opt_vs_baseline_578c1ae.tsv"
scratch="build/m10b/measure"
mkdir -p "$scratch"
printf 'workload\tir_o0\tir_o1\tir_o2\texe_o0\texe_o1\texe_o2\trun_o0_ms\trun_o1_ms\trun_o2_ms\tstatus_o0\tstatus_o1\tstatus_o2\n' >"$out"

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

for source in tests/m4/corpus/*.lang reports/m9/workloads/*.lang reports/m10/workloads/*.lang; do
    [ -e "$source" ] || continue
    name="$(basename "$source" .lang)"
    for level in O0 O1 O2; do
        "$compiler" build "$source" --emit=llvm-ir -o "$scratch/$name.ll.$level" --opt=$level >/dev/null 2>&1
        "$compiler" build "$source" -o "$scratch/$name.bin.$level" --opt=$level >/dev/null 2>&1
    done
    ir0=$(wc -c <"$scratch/$name.ll.O0"); ir1=$(wc -c <"$scratch/$name.ll.O1"); ir2=$(wc -c <"$scratch/$name.ll.O2")
    exe0=$(wc -c <"$scratch/$name.bin.O0"); exe1=$(wc -c <"$scratch/$name.bin.O1"); exe2=$(wc -c <"$scratch/$name.bin.O2")
    { "$scratch/$name.bin.O0" >/dev/null 2>&1; } 2>/dev/null; s0=$?
    { "$scratch/$name.bin.O1" >/dev/null 2>&1; } 2>/dev/null; s1=$?
    { "$scratch/$name.bin.O2" >/dev/null 2>&1; } 2>/dev/null; s2=$?
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" \
        "$ir0" "$ir1" "$ir2" "$exe0" "$exe1" "$exe2" \
        "$(best_of "$scratch/$name.bin.O0")" "$(best_of "$scratch/$name.bin.O1")" "$(best_of "$scratch/$name.bin.O2")" \
        "$s0" "$s1" "$s2" >>"$out"
done
cat "$out"
