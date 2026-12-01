# langC

A small, self-hosted compiler toolchain for x86-64 Linux. langC takes a compact
statically typed language and turns it into a native ELF executable, with a
native SSE2 backend, a runtime ABI, and the usual developer tooling.

It exists for two reasons: to be small enough to read end to end, and to exercise
a real compiler pipeline - frontend, semantic analysis, SSA, an optimizer, a
native backend, and a runtime - without pulling in LLVM.

## What it can do today

- Scalar types: `i8`..`i64`, `u8`..`u64`, `isize`/`usize`, `f32`/`f64`, `bool`,
  and `unit`.
- Arithmetic, comparisons, casts, functions, `extern "C"`, and `unsafe` FFI
  blocks.
- Bundled modules (`core`, `alloc`, `io`, `fmt`, `math`).
- `while` loops and mutable bindings (`let mut`, assignment).
- An SSA-based backend with scheduling, linear-scan and graph-coloring register
  allocation, and machine-level verification.
- Tooling: a formatter, a test runner, CLI diagnostics with source spans, DWARF
  line info, and `--dump-*` inspection flags.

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

## Objectives

- Correct native code generation with ABI conformance.
- Deterministic, verifiable register allocation.
- Diagnostics and tooling that are actually pleasant to use.

## Performance

Compiling a small single-file program takes roughly 0.3 s in a Debug build.
See `reports/m16/raw/benchmark-run.log` for a sample run.

## License

MIT License. Copyright (c) 2025 deepanshmakkar. See LICENSE for details.

---

## MIT License

Copyright (c) 2025 deepanshmakkar

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.