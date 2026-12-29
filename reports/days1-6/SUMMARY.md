# Days 1-6 implementation summary

## Deliverables

- Day 1: `NOTES_DEFINITIONS.md` (paper quotations with sections, all worked examples with paper verdicts, recorded interpretations)
- Day 2: toy SQL lexer/parser in `ciao/lexer.{hpp,cpp}`, `ciao/parser.{hpp,cpp}`, `ciao/tainted_string.hpp` (C++20, no SQL library)
- Day 3: monitor A in `ciao/monitor.cpp` (`runMonitorA`), unit tests in `ciao/unit_tests.cpp` + `ciao/example_app.cpp`
- Day 4: corpus in `corpus/corpus.tsv` + `corpus/labels.json` (generator `ciao/gen_corpus.py`)
- Day 5: monitor B in `ciao/monitor.cpp` (`runMonitorB`), differential fuzzer `ciao/diff_fuzz.cpp`
- Day 6: `ciao/bench.cpp`, `ciao/property_tests.cpp`, results in `reports/days1-6/`

## Test results

```
checks=104 failures=0
total_cases=1500 failures=0
total=1800 disagreements=0
```

## Corpus verdicts (A == B on every case)

| Group | n | 2012 label CIAO | human ATTACK | monitor CIAO |
|---|---|---|---|---|
| A | 21 | 21 | 21 | 21 |
| B | 20 | 0 | 0 | 0 |
| C | 12 | 12 | 0 | 12 |
| D | 13 | 13 | 13 | 13 |
| E | 10 | 8 | 3 | 8 |

Headline: group C (benign dynamic identifiers) flagged: 12/12; group D (malicious identifier injections) caught: 13/13.
