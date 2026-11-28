#!/usr/bin/env bash
# M10b differential: each workload must build and exit identically at O0, O1 and O2.
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$root"
langc="${LANGC:-build/release/langc}"
[ -x "$langc" ] || langc=build/debug/langc
out="${OUT:-build/m10b/diff}"
rm -rf "$out"; mkdir -p "$out"
fail=0
for src in tests/m4/corpus/*.lang reports/m9/workloads/*.lang reports/m10/workloads/*.lang; do
    [ -e "$src" ] || continue
    name="$(basename "$src" .lang)"
    declare -A status
    for level in O0 O1 O2; do
        bin="$out/$name.$level"
        if ! timeout 30 "$langc" build "$src" --opt=$level -o "$bin" >"$out/$name.$level.build.log" 2>&1; then
            echo "FAIL build $name $level"; fail=1; continue
        fi
        timeout 30 "$bin" >/dev/null 2>&1; status[$level]=$?
    done
    if [ -n "${status[O0]:-}" ] && { [ "${status[O0]}" != "${status[O1]:-}" ] || [ "${status[O0]}" != "${status[O2]:-}" ]; }; then
        echo "FAIL status $name O0=${status[O0]} O1=${status[O1]:-?} O2=${status[O2]:-?}"; fail=1
    fi
done
if [ "$fail" -eq 0 ]; then echo "differential: all workloads agree at O0/O1/O2"; fi
exit "$fail"
