# Scaffold Authoring Validation

**Date:** 2026-11-12  
**Status:** Scaffold checks passed; this is not project M1 acceptance.

## Environment

- OS: Debian GNU/Linux 13 (trixie)
- CMake: 3.31.6
- Ninja: 1.12.1
- GCC: 14.2.0
- Clang: 17.0.0

This is the scaffold authoring environment, not the owner's Debian WSL installation.
The owner/implementer must repeat the setup checks in the project environment.

## Executed checks

| Compiler | Configuration | Build | CTest |
|---|---|---:|---:|
| GCC | Debug | PASS | 2/2 |
| GCC | Release | PASS | 2/2 |
| GCC | ASan | PASS | 2/2 |
| GCC | UBSan | PASS | 2/2 |
| GCC | ASan + UBSan | PASS | 2/2 |
| Clang | Debug | PASS | 2/2 |
| Clang | Release | PASS | 2/2 |
| Clang | ASan + UBSan | PASS | 2/2 |

Additional checks:

- `CMakePresets.json` parsed successfully and all used presets configured.
- The `langc`, `langc_core`, `langc_runtime` and `langc_support_tests` targets built.
- `langc version` printed version, build ID, target triple and LLVM availability.
- ZIP integrity check passed.
- Strongly typed IDs, monotonic ID generation, typed errors, `Result<T>` and
  `Result<void>` were exercised by the unit test executable.

## Not executed here

- `clang-format` and `clang-tidy` were not installed in the authoring environment.
  Their checks are configured in `.github/workflows/ci.yml` but still require CI execution.
- The GitHub Actions workflow has not been run by GitHub.
- The owner's Debian WSL environment has not been tested.
- The runtime target is an M1 build anchor only; the v2.1 C ABI is not implemented here.

**Conclusion:** The scaffold builds and its local test configurations pass in the
recorded environment. Do not mark M1 complete or accept the MVP on this evidence alone.
