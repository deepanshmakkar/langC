#!/usr/bin/env bash
# Before/after optimization experiment: compare two compiler binaries.
set -euo pipefail
base="$1"; opt="$2"; file="$3"
case "$base" in /*) ;; *) base="$(cd "$(dirname "$base")" && pwd)/$(basename "$base")" ;; esac
case "$opt" in /*) ;; *) opt="$(cd "$(dirname "$opt")" && pwd)/$(basename "$opt")" ;; esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmpdir="$(mktemp -d "$root/.tmp/optexp.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

for label in base opt; do
    bin="${!label}"
    echo "== $label =="
    for i in 1 2 3; do
        start=$(date +%s%N)
        "$bin" build "$file" -o "$tmpdir/out.$label" >/dev/null 2>&1
        end=$(date +%s%N)
        echo "compile $i: $(( (end-start)/1000000 )) ms"
    done
    ls -l "$tmpdir/out.$label" | awk '{print "size: "$5" bytes"}'
    rstart=$(date +%s%N)
    "$tmpdir/out.$label" >/dev/null 2>&1 || true
    rend=$(date +%s%N)
    echo "runtime: $(( (rend-rstart)/1000000 )) ms"
done
