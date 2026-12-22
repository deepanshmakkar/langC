#!/usr/bin/env python3
"""Builds the confusion tables and headline numbers from reports/days1-6/corpus_results.jsonl."""
import json
from collections import defaultdict

rows = [json.loads(l) for l in open("reports/days1-6/corpus_results.jsonl")]
groups = sorted(set(r["group"] for r in rows))

for impl in ["impl_a", "impl_b"]:
    for label, positive in [("label_2012", "CIAO"), ("label_human", "ATTACK")]:
        print(f"=== {impl} vs {label} (positive = {positive}) ===")
        print(f"{'group':6} {'TP':>4} {'FP':>4} {'FN':>4} {'TN':>4} {'P':>4} {'N':>4} {'verdict_match':>14}")
        for g in groups:
            rs = [r for r in rows if r["group"] == g]
            pos = sum(1 for r in rs if r[label] == positive)
            neg = len(rs) - pos
            tp = sum(1 for r in rs if r[impl]["is_ciao"] and r[label] == positive)
            fp = sum(1 for r in rs if r[impl]["is_ciao"] and r[label] != positive)
            fn = sum(1 for r in rs if not r[impl]["is_ciao"] and r[label] == positive)
            tn = sum(1 for r in rs if not r[impl]["is_ciao"] and r[label] != positive)
            print(f"{g:6} {tp:>4} {fp:>4} {fn:>4} {tn:>4} {pos:>4} {neg:>4} {tp+tn:>7}/{len(rs):<6}")
        print()
    print()

for impl in ["impl_a", "impl_b"]:
    rs = [r for r in rows if r["group"] == "C"]
    print(f"HEADLINE {impl} group C (benign dynamic identifiers) flagged by 2012 check:",
          sum(1 for r in rs if r[impl]["is_ciao"]), "of", len(rs))
    rs = [r for r in rows if r["group"] == "D"]
    print(f"HEADLINE {impl} group D (malicious identifier injections) caught by 2012 check:",
          sum(1 for r in rs if r[impl]["is_ciao"]), "of", len(rs))
print("A/B disagreements:", sum(1 for r in rows if r["impl_a"]["is_ciao"] != r["impl_b"]["is_ciao"]),
      "of", len(rows))

# ASCII log-log plot of the timing benchmark
import csv
import math
bench = list(csv.DictReader(open("reports/days1-6/bench.csv")))
for impl in ["A", "B"]:
    rs = [r for r in bench if r["impl"] == impl]
    xs = [int(r["chars"]) for r in rs]
    ys = [float(r["ms_per_call"]) for r in rs]
    print(f"Implementation {impl}: ms per call vs chars (log-log scale, y = ms/call)")
    W, H = 60, 12
    x0, x1 = math.log10(min(xs)), math.log10(max(xs))
    y0, y1 = math.log10(min(ys)), math.log10(max(ys))
    grid = [[" "] * W for _ in range(H)]
    for x, y in zip(xs, ys):
        cx = round((math.log10(x) - x0) / (x1 - x0) * (W - 1)) if x1 > x0 else 0
        cy = H - 1 - round((math.log10(y) - y0) / (y1 - y0) * (H - 1)) if y1 > y0 else 0
        grid[cy][cx] = "*"
    for row in grid:
        print("|" + "".join(row) + "|")
    print("+" + "-" * W + "+")
    print(f"x range: {min(xs)} .. {max(xs)} chars; y range: {min(ys):.6f} .. {max(ys):.6f} ms")
    slope = (math.log10(ys[-1]) - math.log10(ys[0])) / (math.log10(xs[-1]) - math.log10(xs[0]))
    print(f"log-log slope (first->last): {slope:.3f} (1.0 = linear)")
    print()
