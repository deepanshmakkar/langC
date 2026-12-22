#!/usr/bin/env bash
# Reproduces every result reported for days 1-6 (CIAO / SQL-IDIA monitor).
# Usage: bash ciao/reproduce.sh
# All outputs are written under reports/days1-6/.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
OUT=reports/days1-6
mkdir -p "$OUT"

fail=0
run() {
    local name="$1"; shift
    "$@" > "$OUT/$name.log" 2>&1
    local rc=$?
    echo "$name: exit=$rc"
    if [ "$rc" -ne 0 ]; then fail=1; fi
    return 0
}

echo "== build =="
make -f ciao/Makefile all > "$OUT/build.log" 2>&1
rc=$?
echo "build: exit=$rc"
if [ $rc -ne 0 ]; then exit 1; fi

echo "== day 3: paper examples unit tests =="
run unit_tests ./build/ciao_unit_tests
tail -n 1 "$OUT/unit_tests.log"

echo "== day 4: corpus generation =="
python3 ciao/gen_corpus.py > "$OUT/corpus_stats.txt" 2>&1
echo "gen_corpus: exit=$?"

echo "== day 4/5: run both monitors on the corpus =="
./build/ciao_batch corpus/corpus.tsv > "$OUT/corpus_results.jsonl" 2>&1
echo "batch: exit=$?"

echo "== day 5: differential fuzzing A vs B =="
run diff_fuzz ./build/ciao_diff_fuzz
tail -n 1 "$OUT/diff_fuzz.log"

echo "== day 6: property tests =="
run property_tests ./build/ciao_property_tests
tail -n 1 "$OUT/property_tests.log"

echo "== day 6: timing benchmark (best of 5 runs) =="
python3 - <<'PY' > "$OUT/bench_best.log" 2>&1
import subprocess, csv, io
runs = []
for _ in range(5):
    out = subprocess.run(['./build/ciao_bench'], capture_output=True, text=True).stdout
    runs.append(list(csv.DictReader(io.StringIO(out))))
best = {}
for r in runs:
    for row in r:
        key = (row['impl'], row['chars'])
        t = float(row['ms_per_call'])
        if key not in best or t < best[key][0]:
            best[key] = t
with open('reports/days1-6/bench.csv', 'w') as f:
    f.write("impl,size,chars,reps,total_ms,ms_per_call,chars_per_ms\n")
    for (impl, chars), t in sorted(best.items(), key=lambda kv: (kv[0][1], kv[0][0])):
        reps = 2000 if int(chars) <= 10000 else (50 if int(chars) <= 100000 else 5)
        f.write(f"{impl},{int(chars)},{chars},{reps},{t*reps:.4f},{t:.6f},{int(chars)/t:.2f}\n")
print(open('reports/days1-6/bench.csv').read())
PY
echo "bench: exit=$?"
cat "$OUT/bench.csv"

echo "== day 6: confusion tables and headline numbers =="
python3 ciao/make_reports.py > "$OUT/confusion_tables.txt" 2>&1
echo "make_reports: exit=$?"
cat "$OUT/confusion_tables.txt"

echo "== day 1/3: all paper examples via CLI =="
: > "$OUT/examples_cli.jsonl"
for n in $(./build/ciao_monitor --examples); do
    ./build/ciao_monitor --example "$n" --impl both >> "$OUT/examples_cli.jsonl"
done
echo "examples_cli: exit=$? lines=$(wc -l < "$OUT/examples_cli.jsonl")"

exit $fail
