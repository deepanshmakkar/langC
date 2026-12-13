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
