#!/usr/bin/env bash
set -euo pipefail

langc="$1"
evaluator="$2"
case "$langc" in
    /*) ;;
    *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;;
esac
case "$evaluator" in
    /*) ;;
    *) evaluator="$(cd "$(dirname "$evaluator")" && pwd)/$(basename "$evaluator")" ;;
esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmp_root="$root/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-diff.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

checks=0
failures=0
for file in "$root/tests/m4/corpus/"*.lang; do
    checks=$((checks + 1))
    set +e
    eval_out="$("$evaluator" "$file")"
    eval_rc=$?
    "$langc" run "$file" >"$tmpdir/out" 2>"$tmpdir/err"
    run_rc=$?
    set -e
    if [ "$eval_rc" -ne 0 ]; then
        echo "FAIL $(basename "$file"): evaluator rc=$eval_rc"
        failures=$((failures + 1))
        continue
    fi
    case "$eval_out" in
        "ok "*)
            expected=${eval_out#ok }
            if [ "$run_rc" -ne "$expected" ]; then
                echo "FAIL $(basename "$file"): evaluator=$expected compiled=$run_rc"
                failures=$((failures + 1))
            else
                echo "PASS $(basename "$file"): $expected"
            fi
            ;;
        trap)
            if [ "$run_rc" -ne 132 ] || ! grep -q "terminated by signal" "$tmpdir/err"; then
                echo "FAIL $(basename "$file"): evaluator trap but compiled rc=$run_rc"
                failures=$((failures + 1))
            else
                echo "PASS $(basename "$file"): trap"
            fi
            ;;
        *)
            echo "FAIL $(basename "$file"): bad evaluator output '$eval_out'"
            failures=$((failures + 1))
            ;;
    esac
done
echo "M4 differential checks: $checks, failures: $failures"
exit "$failures"
