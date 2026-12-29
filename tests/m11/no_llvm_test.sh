#!/usr/bin/env bash
set -euo pipefail

langc="$1"
case "$langc" in
    /*) ;;
    *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;;
esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmpdir="$(mktemp -d "$root/.tmp/langc-no-llvm.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT
export PATH="$(dirname "$langc"):/usr/bin:/bin"
export LANGC_CXX=/usr/bin/c++
export LANGC_CC=/usr/bin/cc
checks=0

check_grep() {
    local pattern="$1" file="$2"
    grep -Eq "$pattern" "$file"
    checks=$((checks + 1))
    echo "PASS $pattern in $(basename "$file")"
}
check_no_grep() {
    local pattern="$1" file="$2"
    if grep -Eq "$pattern" "$file"; then
        echo "FAIL forbidden $pattern in $file" >&2
        exit 1
    fi
    checks=$((checks + 1))
    echo "PASS no $pattern in $(basename "$file")"
}

"$langc" build "$root/tests/m11/corpus/ok.lang" --backend=native -o "$tmpdir/ok"
set +e
"$tmpdir/ok"
rc=$?
set -e
[ "$rc" -eq 5 ]
checks=$((checks + 1)); echo "PASS native run rc=5"
readelf -d "$tmpdir/ok" >"$tmpdir/dynamic"
readelf -Ws "$tmpdir/ok" >"$tmpdir/symbols"
nm -u "$tmpdir/ok" >"$tmpdir/undefined"
nm "$tmpdir/ok" >"$tmpdir/defined"
check_no_grep 'LLVM|llvm' "$tmpdir/dynamic"
check_no_grep 'LLVM|llvm' "$tmpdir/symbols"
check_no_grep 'LLVM|llvm|__lang' "$tmpdir/undefined"
check_grep 'langc_rt_trap' "$tmpdir/defined"
check_grep '_L1M1_5_6372617465F4_6d61696e' "$tmpdir/defined"

"$langc" build "$root/tests/m11/corpus/division.lang" --backend=native -o "$tmpdir/division"
objdump -d "$tmpdir/division" >"$tmpdir/division.dump"
check_grep 'idiv' "$tmpdir/division.dump"
"$langc" build "$root/tests/m11/corpus/division.lang" --backend=native --emit=asm -o "$tmpdir/division.s"
check_grep '\.note\.GNU-stack' "$tmpdir/division.s"
echo "no-LLVM native tests passed ($checks checks)"
