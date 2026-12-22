# langC

langC is a compiler for x86-64 Linux, written in C++. It takes a small
statically typed language and produces a native ELF executable. The codebase
is meant to stay readable end to end, from the parser down to the runtime.

## The language

Scalar types cover signed and unsigned integers (`i8` to `i64`, `u8` to
`u64`), `isize` and `usize`, floats (`f32`, `f64`), `bool`, and `unit`.
Programs have functions, casts, `extern "C"` declarations, and `unsafe`
blocks for FFI. Five modules ship with the compiler: `core`, `alloc`, `io`,
`fmt`, and `math`.

Control flow includes `if`, `while`, and C-style `for` loops with `break`
and `continue`. Bindings are immutable unless you write `let mut`, and
assignment to an immutable binding is an error (`E0409`). The operators
`&&` and `||` short-circuit.

Milestone 18 added structs and enums. Both are declared at module level in
the same module that uses them, and a `pub` prefix on the declaration is
accepted. Structs are built with literals, enums with `Enum::Variant` or
`Enum::Variant(payload)`. Fields can be read and, on a `let mut` binding,
written, including fields of nested structs. Assigning one aggregate to
another copies every field. `match` works on enum, `bool`, and integer
values, and the compiler rejects a `match` that is missing a case (`E0501`)
or has a duplicate or unreachable arm (`E0502`).

Some of this is still missing. Aggregates cannot be passed as parameters
or returned from functions, references to aggregates are not supported,
and aggregates from another module cannot be used. There is no `impl` or
`Drop`, and `match` does not accept a struct scrutinee. These cases are
rejected with an `E0701` diagnostic.

```langc
struct Point {
    x: i32,
    y: i32,
}

fn main() -> i32 {
    let p: Point = Point { x: 3, y: 4 };
    return p.x + p.y;
}
```

This program returns 7.

## How it compiles

The frontend parses the source and runs semantic analysis. Aggregates are
flattened there into one scalar local per field (dotted paths for nested
structs, a tag plus one slot per variant for enums), so everything after
that point, HIR, MIR, SSA, and both backends, only deals with scalars.

From SSA onward there are two outputs. The native backend emits SSE2
machine code with instruction scheduling, two register allocators
(linear-scan and graph-coloring), and a machine-level verifier. The second
backend emits LLVM IR. The parity suites under `tests/parity/` run the same
programs on both backends and require the same exit code from each.

## Tooling

The driver has `check`, `build`, `run`, `test`, and `fmt` commands.
Diagnostics carry source spans and can be printed as human-readable text
or JSON. `-g` adds DWARF line tables and CFI. For looking inside the
compiler there are `--dump-passes`, `--time-passes`, and `--dump-sched-dag`
flags. Milestones M1 through M18 are accepted; `PROJECT_LEDGER.md` records
what each one covered.

## Taint and code-injection monitor (CIAO / SQL-IDIA)

This repository also contains a small, self-contained toolchain for studying SQL
code-injection attacks as defined by Ray and Ligatti (POPL 2012), with the
identifier-injection cases from Cetin, Goldgof and Ligatti (CNS 2019) and the
concatenation patterns from Dennis et al. (SECRYPT 2024). It lives in `ciao/` and
builds standalone with C++20. It does not depend on the langC compiler and does not
change it.

The core idea from the 2012 paper is simple. A query is built by concatenating
trusted template text with untrusted input, and every character remembers whether it
came from that input. The monitor then asks of every tainted character: can it still
be part of a closed value (a string, number, TRUE, FALSE or NULL literal) in the
resulting query? If the answer is no for any tainted character, the output is a
code-injection attack (CIAO).

What is included:

- `NOTES_DEFINITIONS.md`: exact definitions quoted from the three papers with
  section numbers, every worked example with the paper's own verdict, and the
  interpretations recorded for ambiguous points.
- `ciao/tainted_string.hpp`: a string where each character carries one taint bit.
  Concatenation keeps the flags.
- `ciao/lexer.{hpp,cpp}`: a hand-written SQL lexer for a toy subset (SELECT, INSERT,
  WHERE, ORDER BY, LIMIT, string/integer/float/TRUE/FALSE/NULL literals, operators,
  parentheses, `--` and `/* */` comments, whitespace). No SQL library is used, so
  taint is tracked exactly per character.
- `ciao/parser.{hpp,cpp}`: a recursive-descent parser for the same subset.
- `ciao/monitor.{hpp,cpp}`: two independent monitors.
  - Implementation A makes a single pass over the token stream and checks each
tainted token against the non-code rule, including tainted whitespace and comments,
malformed tokens, literals placed in non-value positions, and tainted spans that
cross a token boundary.
  - Implementation B parses the whole query into a tree and checks every tainted
character against the literal nodes of that tree.
- `ciao/example_app.cpp`: the 32 toy application outputs used in tests, including 24
examples taken directly from the papers.
- `ciao/unit_tests.cpp`: checks that every paper example reproduces the paper's
verdict under both monitors (104 checks).
- `ciao/gen_corpus.py`: generates the 76-case corpus in `corpus/corpus.tsv`, with
hand labels for the 2012 definition and for human judgment, assigned before any
monitor runs.
- `ciao/batch.cpp`, `ciao/diff_fuzz.cpp`, `ciao/bench.cpp`, `ciao/property_tests.cpp`:
corpus runner, differential fuzzer for A vs B, timing benchmark, and property tests.
- `ciao/reproduce.sh` and `ciao/make_reports.py`: rebuild everything and regenerate
all results under `reports/days1-6/`.

The measured results are:

- The 24 paper examples reproduce the paper's verdicts under both monitors.
- Both monitors agree on all 76 corpus cases and on 1800 random differential fuzz
  cases. The fuzzer initially found 14 disagreements, all from unparseable programs
  where A accepted tainted value tokens; fixed by applying the definition's rule that
  an unparseable program has no closed values.
- Corpus confusion table against the hand labels for the 2012 definition: 76 of 76
  match. Against human judgment, the monitor flags all 12 benign dynamic identifiers
  (group C) as attacks, and catches all 13 malicious identifier injections (group D).
  This is the well-known limitation of the 2012 definition: identifiers are code, so
  dynamic identifiers are indistinguishable from injected ones.
- Timing from 100 to 1,000,000 characters: implementation A goes from 0.00146 ms to
  0.624 ms per call and implementation B from 0.00158 ms to 2.469 ms per call, linear
  in input size in the large range.
- Property tests: 1500 cases, 0 failures. Random benign literals always pass, random
  inputs with an unescaped quote that breaks out of a literal are always flagged, and
  random benign integers always pass.

Build and run:

```sh
make -f ciao/Makefile all
./build/ciao_monitor --example rl12_fig2_1 --impl both
./build/ciao_monitor --query "SELECT * FROM t WHERE name='' OR 1=1 --'" --taint 28:39 --impl both
./build/ciao_unit_tests
bash ciao/reproduce.sh
```

## Build and run

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug -j
./build/debug/langc --help
./build/debug/langc build path/to/prog.lang --backend=native -o out
./out
```

Run the test suite:

```sh
ctest --test-dir build/debug
```

## License

MIT License. Copyright (c) 2025 deepanshmakkar. The full text is in the
[LICENSE](LICENSE) file.
