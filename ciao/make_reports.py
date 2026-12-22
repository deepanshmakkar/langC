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
