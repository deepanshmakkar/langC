#!/usr/bin/env bash
# Gate row: clang-tidy over the tracked sources.
# One invocation per file, eight at a time: identical per-file analysis to a single invocation,
# but it fits inside a gate slot. The row fails on a tool failure as well as on any diagnostic,
# so a broken clang-tidy can never be reported as a clean tree.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"
LOG="build/m10b/clang-tidy.log"
mkdir -p build/m10b
printf '%s\n' "$@" | xargs -P8 -n1 clang-tidy -p build/debug >"$LOG" 2>&1
status=$?
if [ "$status" -ne 0 ]; then
    tail -20 "$LOG"
    exit 1
fi
if grep -q "error:" "$LOG"; then
    grep "error:" "$LOG"
    exit 1
fi
exit 0
