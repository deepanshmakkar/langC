#!/usr/bin/env bash
# Captures the M8 optimizer baseline: wall-clock compile time, emitted LLVM IR size,
# binary size and runtime for tests/m4/corpus. Measurements must run with our optimizer
# absent (commit efcb244); the LLVM path already compiles with clang++ -O0.
set -euo pipefail
cd "$(dirname "$0")/../.."
LANGC=${LANGC:-build/release/langc}
OUT=${OUT:-reports/m9}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
printf 'program\tcompile_ms\tir_bytes\tbin_bytes\trun_ms\trun_status\n'
for src in tests/m4/corpus/*.lang; do
  name=$(basename "$src" .lang)
  best_compile=""
  for _ in 1 2 3 4 5; do
    start=$(date +%s%N)
    "$LANGC" build "$src" -o "$TMP/$name" >/dev/null 2>&1 || { echo -e "$name\tBUILD_FAIL" >&2; break; }
    end=$(date +%s%N)
    ms=$(( (end - start) / 1000000 ))
    if [ -z "$best_compile" ] || [ "$ms" -lt "$best_compile" ]; then best_compile=$ms; fi
  done
  "$LANGC" build "$src" --emit=llvm-ir -o "$TMP/$name.ll" >/dev/null 2>&1 || true
  ir=$(wc -c < "$TMP/$name.ll" 2>/dev/null || echo 0)
  bin=$(wc -c < "$TMP/$name" 2>/dev/null || echo 0)
  run_ms=""; run_st=""
  if [ -x "$TMP/$name" ]; then
    start=$(date +%s%N); set +e
    "$TMP/$name" >/dev/null 2>&1; run_st=$?
    set -e
    end=$(date +%s%N); run_ms=$(( (end - start) / 1000000 ))
  fi
  echo -e "$name\t$best_compile\t$ir\t$bin\t$run_ms\t$run_st"
done
