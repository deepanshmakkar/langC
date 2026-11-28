#!/usr/bin/env bash
# Per-level IR byte equality: the M10b compiler must emit the same LLVM IR as the accepted
# M10a commit 578c1ae at every level for the 16-workload corpus (no source program uses slots).
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$root"
ours="${OURS:-build/release/langc}"
baseline="${BASELINE:-build/m10b/base/build/release/langc}"
if [ ! -x "$baseline" ]; then
    # The gate wipes build/, so the baseline worktree is recreated from the accepted commit.
    rm -rf build/m10b/base
    git worktree prune
    git worktree add --detach build/m10b/base 578c1ae >/dev/null 2>&1
    ( cd build/m10b/base && env CXX=clang++ cmake --preset release >/dev/null 2>&1 && cmake --build --preset release >/dev/null 2>&1 )
fi
out="reports/m10b/byte_equality.tsv"
scratch="build/m10b/bytes"
rm -rf "$scratch"; mkdir -p "$scratch"
printf 'workload\tlevel\tbaseline_sha\tours_sha\tequal\n' >"$out"
fail=0
for src in tests/m4/corpus/*.lang reports/m9/workloads/*.lang reports/m10/workloads/*.lang; do
    [ -e "$src" ] || continue
    name="$(basename "$src" .lang)"
    for level in O0 O1 O2; do
        if ! "$baseline" build "$src" --emit=llvm-ir -o "$scratch/$name.$level.base.ll" --opt=$level >/dev/null 2>&1; then
            printf '%s\t%s\t-\t-\tno\n' "$name" "$level" >>"$out"
            echo "FAIL: baseline compiler failed on $name at $level" >&2
            fail=1
            continue
        fi
        if ! "$ours" build "$src" --emit=llvm-ir -o "$scratch/$name.$level.ours.ll" --opt=$level >/dev/null 2>&1; then
            printf '%s\t%s\t-\t-\tno\n' "$name" "$level" >>"$out"
            echo "FAIL: our compiler failed on $name at $level" >&2
            fail=1
            continue
        fi
        base_sha="$(sha256sum "$scratch/$name.$level.base.ll" | cut -d' ' -f1)"
        ours_sha="$(sha256sum "$scratch/$name.$level.ours.ll" | cut -d' ' -f1)"
        if [ "${#base_sha}" -ne 64 ] || [ "${#ours_sha}" -ne 64 ]; then
            printf '%s\t%s\t%s\t%s\tno\n' "$name" "$level" "$base_sha" "$ours_sha" >>"$out"
            echo "FAIL: no IR hashed for $name at $level" >&2
            fail=1
            continue
        fi
        equal=no
        [ "$base_sha" = "$ours_sha" ] && equal=yes || fail=1
        printf '%s\t%s\t%s\t%s\t%s\n' "$name" "$level" "$base_sha" "$ours_sha" "$equal" >>"$out"
    done
done
if [ "$fail" -ne 0 ]; then
    echo "FAIL: per-level IR differs from 578c1ae" >&2
fi
exit "$fail"
