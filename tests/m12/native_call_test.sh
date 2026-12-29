#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: native_call_test.sh <langc_native_call_tests>" >&2
    exit 2
fi

root=$(cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d "$root/.tmp/m12-call.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

"$1" "$tmp/calls.s"
"${LANGC_CC:-cc}" -std=c11 -Wall -Wextra -Werror -fPIC -DLANGC_NATIVE_AGGREGATE_TEST -c \
    "$root/tests/m12/abi_call_harness.c" -o "$tmp/harness.o"
"${LANGC_CXX:-c++}" "$tmp/calls.s" "$tmp/harness.o" -o "$tmp/calls"
set +e
"$tmp/calls"
status=$?
set -e
[[ $status -eq 174 ]]
readelf -h "$tmp/calls" | grep -q 'DYN'
grep -q 'call probe@PLT' "$tmp/calls.s"
grep -q 'call rax' "$tmp/calls.s"
echo "native scalar, aggregate, and indirect call ABI tests passed"
