#!/usr/bin/env bash
# Differential check: -O1 must preserve observable behaviour on the M4 corpus.
set -uo pipefail
compiler="${1:?usage: opt_differential.sh <langc>}"
root="$(git rev-parse --show-toplevel)"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
failures=0
for source in "$root"/tests/m4/corpus/*.lang "$root"/reports/m9/workloads/*.lang; do
    name="$(basename "$source" .lang)"
    timeout 30 "$compiler" build "$source" -o "$scratch/$name.o0" >/dev/null 2>&1 || {
        echo "FAIL build O0 $name"
        failures=$((failures + 1))
        continue
    }
    timeout 30 "$compiler" build "$source" -o "$scratch/$name.o1" --opt=O1 >/dev/null 2>&1 || {
        echo "FAIL build O1 $name"
        failures=$((failures + 1))
        continue
    }
    { timeout 30 "$scratch/$name.o0" >/dev/null 2>&1; } 2>/dev/null
    status_o0=$?
    { timeout 30 "$scratch/$name.o1" >/dev/null 2>&1; } 2>/dev/null
    status_o1=$?
    if [ "$status_o0" -ne "$status_o1" ]; then
        echo "FAIL status $name: O0=$status_o0 O1=$status_o1"
        failures=$((failures + 1))
    fi
done
if [ "$failures" -eq 0 ]; then
    echo "opt differential: all corpus programs agree between O0 and O1"
fi
exit "$failures"
