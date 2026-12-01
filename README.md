# langC — x86-64 compiler toolchain

langC is a self-hosted compiler toolchain targeting x86-64 Linux. It compiles a
small, statically typed language to native ELF executables, with a native backend
(SSE2), a runtime ABI, and developer tooling.

## Motives and rationale

- Provide a compact, auditable compiler for teaching and experimentation.
- Exercise a full pipeline (frontend → sema → SSA → optimizer → native backend → runtime).
- Keep the implementation self-contained: no LLVM dependency for the native path.

## Scope (brief)

- Language: scalar types (i8..i64, u8..u64, isize/usize, f32/f64, bool, unit),
  arithmetic, comparisons, casts, functions, `extern "C"`, `unsafe` FFI blocks,
  bundled modules.
- Backend: SSA-based, scheduling, linear-scan and graph-coloring register
  allocation, machine verification.
- Tooling: formatter, test runner, CLI diagnostics, DWARF line info, `--dump-*`.

Out of scope (deferred): structs/enums/traits/generics/closures/loops-in-source,
arrays/slices/strings, full ownership checker. See milestone records in `reports/`.

## Build and use

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug -j
./build/debug/langc --help
./build/debug/langc build path/to/prog.lang --backend=native -o out
./out
```

Run tests:

```sh
ctest --test-dir build/debug
```

## Objectives

- Correct native code generation with ABI conformance.
- Deterministic, verifiable register allocation.
- Usable diagnostics and developer tooling.

## Benchmarks (sample)

Compile time for a small program: ~0.3 s (Debug, single file). See
`reports/m16/raw/benchmark-run.log`.

## License

MIT License. Copyright (c) 2025 deepanshmakkar. See LICENSE for details.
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
