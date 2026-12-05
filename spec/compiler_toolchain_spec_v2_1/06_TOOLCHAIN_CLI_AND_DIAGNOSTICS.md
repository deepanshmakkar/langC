# Compiler Driver, CLI and Diagnostics Contract v2.1

**Executable name:** `langc` (placeholder until the language receives a final name).  
**Purpose:** Freeze user-facing compiler commands, output modes, diagnostics and deterministic exit behavior.

## 1. Command model

```text
langc <command> [options] [inputs...]
```

Commands:

| Command | Behavior |
|---|---|
| `check` | Parse, resolve, type-check, monomorphize reachable instances and run ownership/borrow analysis; do not emit object code |
| `build` | Compile and link an executable by default |
| `run` | Build into a temporary directory and execute the program; user argument access is deferred in v1 |
| `test` | Discover `#[test]` functions in the package, generate/run the test harness and report each result |
| `fmt` | Format source files; `--check` reports files that would change without writing |
| `version` | Print compiler version, git/build ID, target and LLVM version (if LLVM support was built) |

`build`, `check`, `run` and `test` require exactly one package root source. `build --emit=exe` and `run` require the exact root-module `fn main() -> unit` or `fn main() -> i32` contract in Language Spec §16; otherwise they report `E0604`. All non-executable emit modes (`obj`, `asm`, `llvm-ir`, `machine-ir`, `ast`, `hir`, `mir`, `ir`), `check` and `test` do not require a source `main`. `build --emit=obj` compiles a source `main` as an ordinary mangled function if present but does not synthesize the hosted C process-entry wrapper. `test` links its generated process-entry dispatcher instead of the ordinary source `main`. Imported modules are discovered from item imports such as `use a::b::Item;`: all path segments except the final item name are the exact module path, resolved under `--module-root` as `a/b.lang`; each non-root module file declares its own path with `module a::b;`. A module-only import is rejected, and the CLI does not use a different path interpretation from Language Spec §14. `mod child;` syntax is not part of v1. Multiple unrelated roots are not accepted in one command in v1. `fmt` accepts one or more source-file paths and requires no package root; `version` and `--help` accept no source input.

## 2. Output modes

`build --emit=<kind>` supports:

- `exe` (default): link PIE executable.
- `obj`: emit ELF relocatable object; do not link.
- `asm`: emit GNU assembler Intel-syntax source.
- `llvm-ir`: emit lowered LLVM IR from verified project SSA.
- `ast`, `hir`, `mir`, `ir`, `machine-ir`: deterministic textual dumps.

`--emit` accepts one kind per invocation in v1. `--emit=llvm-ir` implies the LLVM backend unless `--backend=native` was explicitly supplied, in which case it is an option conflict. `--emit=machine-ir` and `--emit=asm` require the native backend. `--emit=ast`, `hir`, `mir` and `ir` stop after their corresponding verified phase and do not invoke a backend. `--timeout` applies only to the child executable in `run` and each isolated test process in `test`; it does not kill the compiler itself. `--verbose` is valid only with `version` in v1. `-o PATH` selects the output file for any file-producing `build --emit` mode; for textual AST/HIR/MIR/IR/Machine-IR dumps it redirects the dump from stdout to that file. Without `-o`, `--emit=exe` writes `./a.out`, `obj` writes `./a.o`, `asm` writes `./a.s`, and `llvm-ir` writes `./a.ll`; textual AST/HIR/MIR/IR/Machine-IR dumps go to stdout. Diagnostics always go to stderr.

## 3. Required options

| Option | Contract |
|---|---|
| `-O0`, `-O1`, `-O2`, `-Og` | Select versioned optimizer pipeline for `build`, `run` and `test`; default `-O0`. Invalid with `check` and `fmt` because they do not execute the optimizer |
| `-g` | Emit required DWARF line tables and call-frame information |
| `--target=TRIPLE` | Only `x86_64-unknown-linux-gnu` accepted in v1; any other target is an explicit unsupported-target error |
| `--module-root=PATH` | Root directory for resolving non-bundled module files (`a::b` maps to `PATH/a/b.lang`). Optional when no non-bundled modules are imported; required when a non-bundled module is imported. No current-directory or source-directory fallback is allowed; a missing/unresolvable module file reports `E0204` |
| `--backend=llvm\|native` | Select executable backend for `build`, `run` and `test`; `llvm` is the bootstrap/reference path, `native` is the custom backend. The development default is reported by `langc version`; the final release default is `native`. Invalid with `check`/`fmt` |
| `-o PATH` | Output path |
| `--diagnostic-format=human\|json` | Select terminal or JSON diagnostics; default human |
| `--color=auto\|always\|never` | Diagnostic color policy; default auto |
| `--deny-warnings` | Promote warnings to errors |
| `--save-temps` | Preserve intermediate IR, assembly and object files in a deterministic build directory |
| `--dump-passes` | Print the selected pass pipeline and pass IDs |
| `--time-passes` | Print per-pass wall-clock timing to stderr |
| `--dump-ir-before=PASS`, `--dump-ir-after=PASS` | Emit deterministic IR dumps around a named pass |
| `--no-sched` | Disable local machine scheduler for comparison/debugging; not a default release setting |
| `--dump-sched-dag` | Dump per-block scheduling DAGs |
| `--linker-driver=PATH` | Override the default system `c++` driver and must support the expected GNU/Linux PIE link options and link the C++20 runtime |
| `--stdlib-path=PATH` | Override bundled standard-library root; version compatibility is checked |
| `--timeout=SECONDS` | When supplied, must be positive and finite; applies to the child in `run` or each isolated test process in `test`. Default is 30 seconds for `test` and unlimited for `run`. On timeout, terminate the child process and report `E0801`; `run` returns 124, while a timed-out test is a test failure and contributes to overall `test` exit status 1 |
| `--verbose` | Print detailed toolchain/configuration information with `version` |
| `--version`, `--help` | Print information and exit |

Command-option validity is explicit: `--emit` and `-o` are valid only for `build`; `--module-root` is valid for `build`, `check`, `run` and `test`; `--backend` and optimization level are valid for `build`, `run` and `test`; `-g` is valid for build-producing commands; `--no-sched`/`--dump-sched-dag` require `--backend=native`; `--dump-passes`, `--time-passes`, IR dump flags and `--save-temps` are valid for compiler commands that reach the corresponding phase. `check` does not accept `--backend`, `--emit`, `-o`, optimization or linker options. `fmt` accepts only formatting options and source paths. `version` accepts only `--verbose`; `--help` may be used alone or after a command. Invalid combinations are command-line errors. Environment variables must not silently change language semantics or target features; explicitly supported variables may override tool paths only if documented.

## 4. Exit codes

For compiler commands (`check`, `build`, `test`, `fmt`):

- `0`: command succeeded.
- `1`: source/format/test failure.
- `2`: command-line, configuration or unsupported-target error.
- `3`: internal compiler error (ICE).
- `4`: assembler/linker/tool invocation failure.

For `run`, compilation failures use the same codes; after successful compilation, a normal child exit returns the child's status (0–255). If the child is terminated by signal N, `run` returns `min(255, 128+N)` and reports the signal separately on stderr. A `run` timeout is reported as execution failure and returns 124; a test timeout is reported against that test and makes `test` return 1. These values can overlap program exit statuses; stderr identifies whether failure occurred during compilation, timeout or child execution. Program arguments and `std::env::args` are not part of v1; `run` executes with an empty argument vector except for `argv[0]`.

## 5. Diagnostics contract

### 5.1 Human diagnostics

Format:

```text
path/to/file.lang:line:column: error[E0301]: expected `i32`, found `f64`
  --> path/to/file.lang:line:column
   |
NN | source line
   |       ^^^^^ primary range
   = note: additional context
   = help: suggested correction
```

- Lines and columns are 1-based. Internal spans use UTF-8 byte offsets and half-open `[start,end)` ranges; displayed columns count Unicode scalar values, with tabs expanded to the next 4-column stop. Source-file ordering is root file first, then child modules in deterministic depth-first declaration order.
- Diagnostics are deterministic and sorted by source-file order, byte offset, then stable diagnostic code.
- Parser/type error recovery may continue to report further errors, but error nodes/fabricated types must never reach code generation.
- Unsafe-context validation is a semantic diagnostic and uses `E0410`; invalid C-compatible signature shape remains `E0601`, invalid extern declaration form remains `E0603`, and visibility/duplicate import errors retain `E0202`/`E0203`.

### 5.2 Stable diagnostic codes

Code ranges:

| Range | Category |
|---|---|
| `E0001–E0099` | Lexical errors |
| `E0100–E0199` | Syntax/parser errors |
| `E0200–E0299` | Name/module/visibility errors |
| `E0300–E0399` | Type/inference/trait errors |
| `E0400–E0499` | Move/initialization/borrow/lifetime/drop errors |
| `E0500–E0599` | Pattern/exhaustiveness/control-flow errors |
| `E0600–E0699` | FFI/ABI/attribute/hosted-entry errors |
| `E0700–E0799` | Unsupported language/target feature and compile-time/source-diagnostic resource limits |
| `E0800–E0899` | Runtime execution and process/resource errors |
| `W0001–W0099` | Warnings |
| `I9000–I9099` | Internal compiler failures (not source diagnostics) |

Codes are stable once published. Text may improve without changing the code; semantics may not be silently reassigned to an existing code.

Initial stable assignments:

| Code | Diagnostic |
|---|---|
| `E0001` | Invalid character or malformed UTF-8 source sequence |
| `E0002` | Invalid numeric literal/suffix/range |
| `E0003` | Invalid string/character escape or Unicode scalar |
| `E0101` | Unexpected token / expected syntax element |
| `E0102` | Unterminated block/comment/string |
| `E0103` | Parser nesting-depth limit exceeded |
| `E0201` | Unknown name/module |
| `E0202` | Duplicate declaration or import conflict |
| `E0203` | Visibility violation |
| `E0204` | Module cycle or unresolved module file |
| `E0301` | Type mismatch |
| `E0302` | Type or generic inference failed |
| `E0303` | Invalid cast or numeric operation typing |
| `E0304` | Unsatisfied/ambiguous trait or callable bound |
| `E0305` | Invalid/non-constant initializer, constant dependency cycle or compile-time trap |
| `E0401` | Read of uninitialized/maybe-initialized local |
| `E0402` | Use after move |
| `E0403` | Partial move unsupported |
| `E0404` | Conflicting borrow/access |
| `E0405` | Reference escapes its valid region |
| `E0406` | Invalid `Copy`/`Drop` implementation or destruction rule |
| `E0407` | Invalid reborrow or use of a suspended parent reference |
| `E0408` | Invalid closure capture or captured reference outlives referent |
| `E0409` | Assignment to immutable binding/place |
| `E0410` | Unsafe operation or unsafe-function/foreign-function call outside an explicit `unsafe { ... }` block |
| `E0501` | Non-exhaustive match |
| `E0502` | Duplicate or unreachable pattern |
| `E0503` | Invalid return/break/continue/control-flow use |
| `E0504` | Pattern incompatible with scrutinee or invalid payload binding |
| `E0601` | Unsupported or incompatible FFI signature |
| `E0602` | ABI/linkage/representation violation |
| `E0603` | Invalid extern-block item or external declaration |
| `E0604` | Missing or invalid hosted root entry function for executable output |
| `E0701` | Unsupported language feature |
| `E0702` | Unsupported target/target feature |
| `E0703` | Compile-time evaluation or monomorphization resource limit |
| `E0704` | Source-file/package byte or token-count limit |
| `E0705` | Diagnostic-count limit reached |
| `E0801` | Child process timeout (`run` or an isolated test) |
| `E0802–E0899` | Reserved for future runtime/process resource diagnostics; no v1 assignment beyond `E0801` |
| `W0001` | Unused local binding or parameter (underscore-prefixed names are exempt) |
| `W0002` | Unused explicit import |
| `I9000` | Internal compiler error (not a source diagnostic) |
| `I9001` | IR/Machine IR verifier failure |
| `I9002` | Backend/register-allocation invariant failure |

### 5.3 JSON schema

`--diagnostic-format=json` emits one JSON object to stderr with schema version and a diagnostics array:

```json
{
  "schema_version": 1,
  "diagnostics": [
    {
      "severity": "error",
      "code": "E0301",
      "message": "expected `i32`, found `f64`",
      "primary_span": {
        "file": "src/main.lang",
        "byte_start": 42,
        "byte_end": 47,
        "start": {"line": 4, "column": 9},
        "end": {"line": 4, "column": 14}
      },
      "labels": [],
      "notes": [],
      "help": null
    }
  ]
}
```

`labels` contain spans plus explanatory text. `notes` are strings. `help` is optional. Span offsets are UTF-8 byte offsets with half-open end positions. Diagnostic `code` remains a warning code when `--deny-warnings` promotes its severity to `error`. All paths are package-relative where possible and normalized to forward slashes. JSON output is valid UTF-8 and contains no terminal color escapes.

## 6. Built-in attributes and test runner

- `#[repr(C)]` is valid only on eligible structs and is defined in Language Spec §12.2.
- `#[test]` is valid only on private/public zero-argument functions returning `unit`; tests are compiled into a generated harness. The attribute is not allowed on generic or extern functions. The test executable has a generated process-entry `main(argc, argv)` dispatcher that selects one test by an internal ID; it omits the ordinary language-main wrapper; `langc test` runs each test in a separate subprocess so an aborting test does not suppress later results.
- No arbitrary user attributes, macros, `#[inline]` or `#[no_mangle]` are accepted in v1.
- Test functions execute in deterministic discovery order (module path then function name). A failing test is reported with source location and process/test status. Tests that trap run in subprocesses so the test runner can continue and report failure.

## 7. Formatter contract

`langc fmt PATH...` parses each file and writes canonical formatting. It must not change program meaning. `langc fmt --check PATH...` exits 1 if any file would change. Formatter rules: 4-space indentation; LF line endings; no tabs; opening braces on the declaration/control line; spaces around binary operators and after commas; no spaces inside call parentheses; trailing commas in multiline lists/structs/match arms; line width target 100 columns with stable wrapping; blank line between top-level items. The lexer retains comments as trivia with exact source spans. A comment is trailing when a preceding syntactic token occurs earlier on the same physical line with no intervening newline; otherwise it is leading and attaches to the next syntactic token. A comment after the final token is end-of-file trailing trivia. The formatter preserves the exact text and relative order of every comment and preserves this leading/trailing attachment class; it may normalize surrounding whitespace and line placement according to the canonical style. It must be idempotent and covered by golden tests. Invalid syntax is diagnosed; formatter does not guess at malformed code.

## 8. Reproducibility and tool invocation

- Tool versions and paths are printed by `langc version --verbose`.
- All compiler subprocess invocations use argument arrays, never shell interpolation.
- Link/assembler stderr is captured and presented without losing the original command/exit status.
- Build paths embedded in debug info are normalized or remapped where supported.
- No ambient environment variable changes target CPU/features. Target is explicit and defaults to x86-64-v1.
- Temporary directories are cleaned on success unless `--save-temps`; on failure, path is reported and intermediates are retained only if explicitly requested.

## 9. CLI acceptance tests

Test every command/help/version, every option, invalid combinations, source error exit, ICE reporting, assembler/linker failure, JSON validity/schema, stable diagnostic ordering, Unicode/tab column display, unsafe-context `E0410` for every unsafe operation/declaration form, formatter comment preservation/attachment/idempotence, formatter check, test discovery/order/trap isolation, `run` execution/exit propagation and path normalization.
