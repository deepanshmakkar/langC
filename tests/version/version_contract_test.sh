#!/usr/bin/env bash
# Checks the M1 deterministic version contract: required fields, stable output
# across runs, and no stderr noise.
set -euo pipefail

bin="${1:?usage: version_contract_test.sh PATH_TO_LANGC}"
# Keep test scratch space inside the writable build/source tree; the owner
# environment mounts /tmp read-only.
tmp_root="${PWD}/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-version.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

"$bin" version >"$tmpdir/out1" 2>"$tmpdir/err1"
"$bin" version >"$tmpdir/out2" 2>"$tmpdir/err2"

test ! -s "$tmpdir/err1"
test ! -s "$tmpdir/err2"
cmp -s "$tmpdir/out1" "$tmpdir/out2"

grep -Eq '^langc [0-9]+\.[0-9]+\.[0-9]+$' "$tmpdir/out1"
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    head="$(git rev-parse --short=12 HEAD)"
    grep -Eq "^build: ${head}(-dirty)?$" "$tmpdir/out1"
else
    grep -Eq '^build: unversioned$' "$tmpdir/out1"
fi
grep -Eq '^target: x86_64-unknown-linux-gnu$' "$tmpdir/out1"
grep -Eq '^LLVM: ([0-9]+(\.[0-9]+)+.*|unavailable \(LLVM support not built\))$' "$tmpdir/out1"

printf 'PASS version contract\n'
