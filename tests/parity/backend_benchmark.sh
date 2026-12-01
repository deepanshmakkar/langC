#!/usr/bin/env bash
# Backend compile + runtime benchmark for a single source fixture.
set -euo pipefail
langc="$1"; file="$2"
case "$langc" in /*) ;; *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;; esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmpdir="$(mktemp -d "$root/.tmp/paritybench.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

for backend in llvm native; do
    echo "== backend=$backend =="
    for i in 1 2 3; do
        start=$(date +%s%N)
        "$langc" build "$file" --backend="$backend" -o "$tmpdir/out.$backend" >/dev/null 2>&1
        end=$(date +%s%N)
        echo "compile $i: $(( (end-start)/1000000 )) ms"
    done
    # runtime (3 runs, 1M-ish not needed; single run reported)
    rstart=$(date +%s%N)
    "$tmpdir/out.$backend" >/dev/null 2>&1 || true
    rend=$(date +%s%N)
    echo "runtime: $(( (rend-rstart)/1000000 )) ms"
    ls -l "$tmpdir/out.$backend" | awk '{print "size: "$5" bytes"}'
done