# Backend feature support matrix

Legend:
- Both: supported and comparable on LLVM and native.
- LLVM only: supported on LLVM, not native.
- Native only: supported on native, not LLVM.
- Neither: not implemented.
- Excluded: documented exclusion.

## Scalars and expressions

| Feature | LLVM | Native | Status |
|---|---|---|---|
| i8..i64, u8..u64, isize/usize | Both | Both | Both |
| f32/f64 | Both | Both | Both |
| bool, unit | Both | Both | Both |
| arithmetic, comparisons, casts | Both | Both | Both |
| while loops | Both | Both | Both |
| mutable bindings / assignment | Both | Both | Both |
| for loops | Neither | Neither | Neither (deferred) |
| structs/enums/arrays/slices/strings | Neither | Neither | Neither (deferred) |
| traits/generics/closures | Neither | Neither | Neither (deferred) |

## Functions and ABI

| Feature | Status |
|---|---|
| fn definitions, calls, recursion | Both |
| extern "C" declarations | Both |
| unsafe FFI blocks | Both |

## Tooling and backends

| Item | Status |
|---|---|
| --backend=llvm | supported |
| --backend=native | supported |
| --emit=llvm-ir | LLVM only |
| --emit=asm / machine-ir | Native only |

## Cross-backend differential corpus

- tests/m4/corpus/*.lang (9 fixtures) all pass with identical stdout/stderr/exit code.