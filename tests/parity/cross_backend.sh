#!/usr/bin/env bash
# Cross-backend differential test: compile + run identical source on LLVM
# and native backends, compare observable behavior (stdout, stderr, exit code).
set -euo pipefail

langc="$1"
shift
corpus_dir="${1:-}"
shift || true
if [ -z "$corpus_dir" ]; then
    corpus_dir="$(cd "$(dirname "$0")/../../tests/m4/corpus" && pwd)"
fi

case "$langc" in /*) ;; *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;; esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmp_root="$root/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/parity.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

checks=0; failures=0
for file in "$corpus_dir"/*.lang; do
    [ -e "$file" ] || continue
    checks=$((checks + 1))
    name="$(basename "$file")"
    set +e
    "$langc" run "$file" --backend=llvm >"$tmpdir/llvm.out" 2>"$tmpdir/llvm.err"; llvm_rc=$?
    "$langc" run "$file" --backend=native >"$tmpdir/native.out" 2>"$tmpdir/native.err"; native_rc=$?
    set -e
    if [ "$llvm_rc" -ne "$native_rc" ]; then
        echo "FAIL $name: exit llvm=$llvm_rc native=$native_rc"; failures=$((failures+1)); continue
    fi
    if ! cmp -s "$tmpdir/llvm.out" "$tmpdir/native.out"; then
        echo "FAIL $name: stdout differs"; diff "$tmpdir/llvm.out" "$tmpdir/native.out" || true; failures=$((failures+1)); continue
    fi
    if ! cmp -s "$tmpdir/llvm.err" "$tmpdir/native.err"; then
        echo "FAIL $name: stderr differs"; diff "$tmpdir/llvm.err" "$tmpdir/native.err" || true; failures=$((failures+1)); continue
    fi
    expected="${file%.lang}.expected"
    if [ -f "$expected" ]; then
        if [ "$(tr -d '[:space:]' < "$expected")" != "$llvm_rc" ]; then
            echo "FAIL $name: exit $llvm_rc, expected $(cat "$expected")"; failures=$((failures+1)); continue
        fi
        if [ -s "$tmpdir/llvm.err" ]; then
            echo "FAIL $name: expected a clean run, got diagnostics"; cat "$tmpdir/llvm.err"; failures=$((failures+1)); continue
        fi
    fi
    echo "PASS $name: rc=$llvm_rc"
done
echo "Cross-backend parity checks: $checks, failures: $failures"
exit "$failures"