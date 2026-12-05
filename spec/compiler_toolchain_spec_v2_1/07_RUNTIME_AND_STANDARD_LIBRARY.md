# Runtime and Core Standard Library Contract v2.1

**Purpose:** Define the minimum runtime boundary and standard-library API that makes the compiler useful without turning the project into a general-purpose ecosystem.

## 1. Runtime architecture

The compiler and hosted Linux runtime shim are implemented in C++20. The shim exports a stable `extern "C"` ABI and is compiled without C++ exceptions crossing that boundary. Language-level library modules are written in the new language wherever practical. The shim must not contain language semantics that belong in the compiler (type checking, ownership, generic specialization or drop elaboration).

Runtime responsibilities:

- Allocation/deallocation for the language allocator interface.
- Low-level stdout/stderr and basic file operations.
- Abort/panic reporting and process termination.
- Hosted `main` wrapper support.
- Test-harness dispatch support for `langc test`.

The runtime is single-threaded in v1. No thread-local state, locks, atomics or signal-safe allocator guarantees are claimed.

## 2. Required C-linkage runtime ABI

The C++20 shim exports the following exact C-linkage signatures (using `<cstddef>` and `<cstdint>`; declarations are enclosed in `extern "C"`):

```cpp
#include <cstddef>
#include <cstdint>

extern "C" {
void* lang_alloc(std::size_t size, std::size_t align);
void* lang_realloc(void* ptr, std::size_t old_size, std::size_t new_size,
                   std::size_t align);
void lang_dealloc(void* ptr, std::size_t size, std::size_t align);
std::int64_t lang_write_stdout(const std::uint8_t* data, std::size_t len);
std::int64_t lang_write_stderr(const std::uint8_t* data, std::size_t len);
std::intptr_t lang_file_open(const std::uint8_t* nul_terminated_path,
                             std::uint32_t flags);
std::int64_t lang_file_read(std::intptr_t handle, std::uint8_t* dst,
                            std::size_t len);
std::int64_t lang_file_write(std::intptr_t handle, const std::uint8_t* src,
                             std::size_t len);
std::int32_t lang_file_close(std::intptr_t handle);
[[noreturn]] void lang_panic(const std::uint8_t* message,
                             std::size_t message_len,
                             std::uint32_t source_id, std::uint32_t line,
                             std::uint32_t column);
}
```

Compile the shim with the C++20 compiler and `-fno-exceptions -fno-rtti`. It must not depend on C++ exceptions, RTTI or static-destructor ordering. It may call POSIX/libc allocation and I/O primitives; it must catch no exceptions because none may be enabled or cross the boundary.

I/O functions return a nonnegative byte count/success value or a negative errno value; short reads/writes are permitted. File-open flags are the documented bitset `READ=1`, `WRITE=2`, `CREATE=4`, `TRUNCATE=8`; invalid combinations return `-EINVAL`. `lang_file_open` requires at least one of READ/WRITE; CREATE/TRUNCATE require WRITE. The opaque handle is a nonnegative POSIX file descriptor stored in `intptr_t`; closed sentinel is `-1`. `lang_file_close` returns zero or negative errno and is never retried after the handle is marked closed.

The shim is not directly exposed to safe source code; the core library wraps it. Allocation sizes are checked for overflow before calls. `lang_alloc(0, align)` returns null and performs no allocation. `align` must be a nonzero power of two no greater than 8. `lang_realloc(NULL, 0, n, align)` acts as allocation. `lang_realloc(ptr, old_size, 0, align)` deallocates and returns null. For nonzero-size reallocation failure, null is returned and the original allocation remains valid and unchanged. `lang_dealloc(NULL, size, align)` is a no-op; non-null pointers require matching size/alignment metadata. Debug runtime builds maintain an allocation registry containing the original size/alignment and abort on metadata mismatch or double free. Release builds treat mismatched metadata as caller contract violation; allocator behavior is not defined for misuse. All zero-sized language values are handled without allocator calls.

`lang_file_open` receives a NUL-terminated UTF-8 path; the language wrapper rejects embedded NUL and creates a temporary terminated buffer. Read/write operations may be partial and report negative errno on failure. The `File` wrapper marks its handle closed before invoking `lang_file_close`, so it never retries a potentially ambiguous failed close. `lang_panic` prints the supplied message/source location and aborts; it never returns. Implement it as a C++20 function with C linkage and `[[noreturn]]`; no C++ exception may cross the ABI boundary.

## 3. Core language library

`Result<(), E>` is valid: `Ok(())` stores the discriminant but no payload bytes. The unit payload is evaluated and matched as a zero-sized value, with no payload pointer, copy, move, or drop operation. This is the only aggregate-payload exception to the prohibition on `unit` struct/tuple/array fields.

The initial library modules are built into the toolchain distribution and versioned with the compiler. They are not implicitly imported; source code uses `core`, `alloc`, `io`, `fmt` and `math` paths specified in Language Spec §14. The compiler's module resolver treats these as bundled modules; importing a public item uses item paths such as `use core::Result;`, not module-only imports.

### 3.1 `core`

Public names: `core::Option`, `core::Result`, `core::Eq`, `core::Ord`, `core::panic`, `core::assert`, `core::ptr_offset` and `core::ptr_offset_mut`.

The `core` module exposes `unsafe fn ptr_offset<T>(base: *const T, count: isize) -> *const T` and `unsafe fn ptr_offset_mut<T>(base: *mut T, count: isize) -> *mut T`. Preconditions: `base` points into one live allocation (or is its one-past pointer), arithmetic remains within that allocation or one-past, and `T` is non-zero-sized. These functions are unavailable for `T = unit`; pointer arithmetic is not overloaded onto `+`/`-`. Opaque `*const unit`/`*mut unit` exist only for C `void*` interop and support no dereference/offset.

The following are API signatures, not standalone source declarations; their implementation is supplied by the core library and compiler-known intrinsics where required:

```text
pub enum Option<T> { None, Some(T) }
pub enum Result<T, E> { Ok(T), Err(E) }

pub trait Eq {
    fn eq(&self, other: &Self) -> bool;
}

pub trait Ord {
    fn compare(&self, other: &Self) -> i32;
}

pub fn panic(message: &str) -> never;
pub fn assert(condition: bool, message: &str) -> unit;
```

`Ord` is independent of `Eq` in v1; trait super-bounds are not supported. `Copy` and `Drop` are compiler-defined reserved traits: user types may implement `Drop` through the single permitted impl, while `Copy` cannot be user-implemented.

Primitive implementations of `Eq`/`Ord` are supplied for bool, integer types and char. Floating-point equality/order traits are not supplied because NaN makes total ordering nontrivial; explicit comparison operators retain the rules in the language spec.

### 3.2 `alloc`

Public names: `alloc::AllocError`, `alloc::String` and `alloc::Vec`. `Allocator` is an internal interface and is not a public/importable language item.

```text
pub enum AllocError { OutOfMemory, CapacityOverflow }
```

- `Allocator` is an internal interface around `lang_alloc`, `lang_realloc` and `lang_dealloc`.
- Alignment requests above 8 are rejected in v1 because explicit over-alignment and vector types are excluded.
- All allocation/deallocation calls must use matching size/alignment metadata.
- OOM behavior is explicit: fallible collection methods return `Result`; infallible convenience methods call `panic`.

### 3.3 `String` and `str`

`String` is an owned UTF-8 byte buffer with private pointer/length/capacity fields and a `Drop` implementation. A source string literal is a shared `&'static str` fat reference to immutable UTF-8 bytes in `.rodata`; its length is the byte length and the storage has no promised trailing NUL. The fat-reference descriptor is 16 bytes/8-byte aligned: data pointer then byte length. The compiler may pool literal backing storage; safe source code has no literal-storage identity guarantee.

Required API:

```text
pub fn new() -> String;
pub fn len(&self) -> usize;              // byte length
pub fn is_empty(&self) -> bool;
pub fn as_str(&self) -> &str;
pub fn as_bytes(&self) -> &[u8];
pub fn push_str(&mut self, value: &str);
pub fn push_char(&mut self, value: char);
pub fn try_reserve(&mut self, additional: usize) -> Result<(), AllocError>;
```

- `len` is byte length, not Unicode scalar count. String capacity grows in bytes using `max(16, 2 * old_capacity)` with checked overflow; failed fallible reserve leaves the original buffer unchanged.
- `as_str` is tied to `self` by receiver lifetime elision and returns the fat-reference pair `{data pointer, byte length}`. `as_bytes` returns `&[u8]` with the same byte pointer and byte length; it does not copy. Both methods are shared-borrow operations and cannot outlive the borrow of `self`.
- `push_char` encodes one Unicode scalar as UTF-8.
- `str` is not directly indexable in v1. Callers use `as_bytes()` for byte indexing; this does not provide Unicode-scalar indexing.
- All constructors preserve UTF-8 validity. Unsafe byte constructors must validate UTF-8 or expose an explicitly unsafe unchecked form only if justified.

### 3.4 `Vec<T>`

`Vec<T>` is restricted to non-zero-sized element types in v1 and is an owned contiguous growable buffer with private pointer/length/capacity fields and a `Drop` implementation that drops each initialized element exactly once before deallocating.

Required API:

```text
pub fn new() -> Vec<T>;
pub fn len(&self) -> usize;
pub fn capacity(&self) -> usize;
pub fn is_empty(&self) -> bool;
pub fn push(&mut self, value: T);
pub fn try_push(&mut self, value: T) -> Result<(), (AllocError, T)>;
pub fn pop(&mut self) -> Option<T>;
pub fn as_slice(&self) -> &[T];
pub fn as_mut_slice(&mut self) -> &mut [T];
pub fn get(&self, index: usize) -> &T;       // bounds-trapping
pub fn get_mut(&mut self, index: usize) -> &mut T; // bounds-trapping
```

- `Vec<T>` requires `T` to have nonzero size in v1. A vector owns exactly its first `len` initialized elements.
- `as_slice`/`as_mut_slice` return a 16-byte fat-reference descriptor `{data pointer, element count}` with a borrow region tied to `self`; the descriptor does not own or copy the elements. `as_slice` creates a shared loan; `as_mut_slice` creates an exclusive loan and suspends conflicting access to the vector until that loan ends. Direct `Vec<T>` indexing syntax is not supported; use `get`/`get_mut` or the returned slice.
- Capacity growth is overflow-checked and uses `max(4, 2 * old_capacity)` elements (with checked multiplication and byte-size conversion); if doubling would overflow, the operation returns `CapacityOverflow`.
- `pop` reduces length before transferring the element out so the vector destructor cannot drop it again. `try_push` returns `Err((AllocError, value))` on allocation failure and leaves the vector unchanged, preserving caller ownership; on success it returns `Ok(())` and consumes the value. `push` delegates to `try_push` and panics on failure (the process aborts, so no unwinding is promised).
- `as_slice`/`as_mut_slice` borrow the vector for the returned reference lifetime.
- `get`/`get_mut` trap on out-of-bounds in v1; an `Option<&T>` API is unavailable because references are deliberately excluded as generic arguments.
- `Vec<T>` must support non-Copy and Drop types and be tested with destructor counters.

### 3.5 `io`

Public names: `io::IoError`, `io::File`, `io::stdout_write` and `io::stderr_write`.

```text
pub enum IoError { NotFound, PermissionDenied, InvalidInput, Other(i32) }
```

Required API:

- `stdout_write(bytes: &[u8]) -> Result<usize, IoError>`
- `stderr_write(bytes: &[u8]) -> Result<usize, IoError>`
- `File::open_read(path: &str) -> Result<File, IoError>`
- `File::create(path: &str) -> Result<File, IoError>` (write-only, create/truncate)
- `File::read(&mut self, out: &mut [u8]) -> Result<usize, IoError>`
- `File::write(&mut self, input: &[u8]) -> Result<usize, IoError>`
- `File::close(&mut self) -> Result<(), IoError>`

`File` owns its descriptor/handle and implements `Drop`. Path conversion rejects embedded NUL bytes with `IoError::InvalidInput` before calling the C shim. `close(&mut self)` first replaces the stored handle with the closed sentinel, then invokes the OS close operation. The object remains valid but closed regardless of syscall result, so `Drop` will not retry or close a reused descriptor. Normal scope exit closes an open handle exactly once. Error codes are wrapped as follows: `ENOENT` maps to `NotFound`; `EACCES`/`EPERM` map to `PermissionDenied`; `EINVAL`/embedded-NUL path maps to `InvalidInput`; all other errno values map to `Other(errno)`. No async or buffered I/O framework is required.

### 3.6 `math` and formatting

Public modules: `math` for scalar math wrappers and `fmt` for formatting primitives.

- Basic wrappers for `sqrt`, `sin`, `cos`, `floor`, `ceil`, `abs` where target/libm support exists; exact function availability is tested and documented.
- Formatting primitives for integer, float, bool and string output. A general user-implementable formatting trait is deferred unless trait resolution and string builder APIs are stable.

## 4. Runtime ownership invariants

- Every successful allocation has exactly one owner or an explicitly documented borrowed view.
- `String`/`Vec` are non-Copy and implement Drop.
- A moved value is not freed by its former owner.
- Reallocation preserves data and element initialization; failure leaves the old allocation intact for fallible APIs.
- `Vec<T>` destructor drops only `[0, len)` in reverse index order; moved-out elements are removed from this range before return.
- Panic aborts the process; runtime destructors do not run after abort.
- File descriptors/handles close exactly once.

## 5. Runtime/standard-library acceptance tests

- Allocation boundary sizes (0, 1, growth, overflow, OOM injection).
- Vec with scalar, non-Copy and Drop element types; push/pop/grow/drop counts.
- String UTF-8, multibyte characters, capacity growth, byte length and invalid input; verify literal `&'static str`, `String::as_str`/`as_bytes`, `Vec::as_slice`/`as_mut_slice`, fat-reference descriptor layout, byte/element lengths, lifetime retention and mutation exclusivity.
- File open/read/write/close, error propagation and Drop close.
- Panic emits deterministic output and exits by abort in a subprocess.
- C runtime ABI symbols and link integration work in both Debug and Release builds.
