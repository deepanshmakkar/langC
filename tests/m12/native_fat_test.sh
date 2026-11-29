#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
generator=$1
tmp=$(mktemp -d "$root/.tmp/m12-fat.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
"$generator" "$tmp/fat.s"
grep -B1 'call .*6c656e6774685f666174' "$tmp/fat.s" > "$tmp/length-fat-call.txt"
grep -q 'mov rdi, rax' "$tmp/length-fat-call.txt"
"${LANGC_CC:-cc}" -std=c11 -Wall -Wextra -Werror -fPIC -c \
    "$root/tests/m12/abi_call_harness.c" -o "$tmp/harness.o"
"${LANGC_CXX:-c++}" "$tmp/fat.s" "$tmp/harness.o" -o "$tmp/fat"
set +e
"$tmp/fat"
status=$?
set -e
if [[ $status -ne 17 ]]; then
    echo "fat-reference ABI returned $status, expected 17" >&2
    exit 1
fi
readelf -h "$tmp/fat" | grep -q 'DYN'
