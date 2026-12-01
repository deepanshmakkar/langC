#!/usr/bin/env bash
# Compare LLVM and native backend results against the M4 reference evaluator.
set -euo pipefail
langc="$1"; evaluator="$2"
case "$langc" in /*) ;; *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;; esac
case "$evaluator" in /*) ;; *) evaluator="$(cd "$(dirname "$evaluator")" && pwd)/$(basename "$evaluator")" ;; esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
corpus="${3:-$root/tests/m4/corpus}"
tmpdir="$(mktemp -d "$root/.tmp/refcmp.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

checks=0; failures=0
for file in "$corpus"/*.lang; do
    [ -e "$file" ] || continue
    checks=$((checks+1)); name="$(basename "$file")"
    set +e
    eval_out="$("$evaluator" "$file")"; eval_rc=$?
    "$langc" run "$file" --backend=llvm >"$tmpdir/l.out" 2>"$tmpdir/l.err"; l_rc=$?
    "$langc" run "$file" --backend=native >"$tmpdir/n.out" 2>"$tmpdir/n.err"; n_rc=$?
    set -e
    expected=""; trapflag=0
    case "$eval_out" in
        "ok "*) expected="${eval_out#ok }" ;;
        trap) trapflag=1 ;;
        *) echo "FAIL $name: bad evaluator output '$eval_out'"; failures=$((failures+1)); continue ;;
    esac
    for be in llvm native; do
        rc=""; [ "$be" = "llvm" ] && rc=$l_rc || rc=$n_rc
        if [ "$trapflag" -eq 1 ]; then
            if [ "$rc" -ne 132 ]; then echo "FAIL $name ($be): expected trap got rc=$rc"; failures=$((failures+1)); fi
        else
            if [ "$rc" -ne "$expected" ]; then echo "FAIL $name ($be): expected $expected got $rc"; failures=$((failures+1)); fi
        fi
    done
    echo "PASS $name"
done
echo "Reference comparison checks: $checks, failures: $failures"
exit "$failures"
