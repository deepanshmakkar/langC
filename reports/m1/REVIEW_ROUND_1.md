MILESTONE: M1
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 5
FINDINGS: F1 README.md:29-32; F2 CMakeLists.txt:101-105; F3 reports/m1/checks.tsv:41; F4 CMakeLists.txt:22-23; F5 include/langc/support/id.h:39-50
EVIDENCE: reports/m1/M1.diff; reports/m1/checks.tsv; reports/m1/test_counts.tsv; reports/m1/logs/; reports/m1/environment.txt; reports/m1/REVIEW_REQUEST.md; PROJECT_LEDGER.md; SCOPE.md

### F1 — MINOR — README’s documented CTest invocation fails in the owner environment
- **File:line:** `README.md:29-32`; `tests/version/version_contract_test.sh:7`
- **Spec:** `SCOPE.md:314-317` (documented Linux toolchain; clean test runs); `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:26`
- **Evidence:** `/tmp` is mounted read-only (`reports/m1/environment.txt`; `findmnt /tmp`). `tests/version/version_contract_test.sh:7` calls `mktemp -d`, which uses `/tmp`; `env -u TMPDIR mktemp -d` returns rc 1 with `Read-only file system`. Only `reports/m1/run_checks.sh:8` exports `TMPDIR="$ROOT/.tmp"`; the README command sequence does not. A fresh owner shell running `ctest --preset debug` therefore fails `langc_version_contract`, despite the saved evidence passing.
- **Correction:** make the test self-contained, e.g. `tmp_root="${TMPDIR:-${PWD}/.tmp}"; mkdir -p "$tmp_root"; tmpdir="$(mktemp -d "$tmp_root/langc-version.XXXXXX")"`, or set a CTest `ENVIRONMENT "TMPDIR=..."` property; document it in `README.md`.
- **Acceptance:** from a clean shell with `TMPDIR` unset, `ctest --preset debug` passes 4/4 in the owner environment without writing to `/tmp`.

### F2 — MINOR — runtime link test escapes warnings and sanitizer instrumentation
- **File:line:** `CMakeLists.txt:101-105`; `tests/unit/runtime_link_test.cpp:9-12`; `build/asan/build.ninja:334`; `build/ubsan/build.ninja:334`; `reports/m1/checks.tsv:38-40`
- **Spec:** `SCOPE.md:306-308, 314-316`; `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:24-26, 126-127, 137`
- **Evidence:** `langc_runtime_tests` links only `langc::runtime`; `runtime/CMakeLists.txt:9` attaches `langc_options` as `PRIVATE`, so compile options do not propagate. The runtime test object has `FLAGS = -g -std=c++20`, while `langc_support_tests` (`build/asan/build.ninja:296`) and `langc_runtime` (`build/asan/build.ninja:635`) carry `-Wall ... -Werror -fsanitize=...`. The test executable links with `-fsanitize=address`/`undefined`, but its own translation unit is not instrumented. `checks.tsv:38-40` only inspects the `langc` driver binary, so this gap is not caught by the evidence.
- **Correction:** add `langc_options` to `langc_runtime_tests` (for example `target_link_libraries(langc_runtime_tests PRIVATE langc::runtime langc_options)`), or apply the warning/sanitizer options directly; extend the instrumentation checks to the runtime test or runtime library.
- **Acceptance:** `build/asan/build.ninja` and `build/ubsan/build.ninja` runtime-test `FLAGS` include warnings and sanitizer flags; `nm build/asan/langc_runtime_tests | grep __asan_report` and the UBSan equivalent succeed; `ctest --preset asan` and `--preset ubsan` remain 4/4.

### F3 — MINOR — `diff-check` is claimed but not produced by the reproducible gate script
- **File:line:** `reports/m1/checks.tsv:41`; `reports/m1/run_checks.sh:13, 64-79`
- **Spec:** `AGENTS.md:19` (save commands, exit codes, counts and logs); `SCOPE.md:316`
- **Evidence:** `checks.tsv:41` records `diff-check 0 0 PASS git diff --check`, but `run_checks.sh` rewrites `checks.tsv` at line 13 and never invokes `diff-check`. The log mtime is `06:00:08`, after `checks.tsv` (`06:00:02`), indicating a manual append. Rerunning the documented script drops the row, so the claimed evidence set is not reproducible.
- **Correction:** add `run diff-check 0 git diff --check` before the summary and regenerate `checks.tsv`/logs.
- **Acceptance:** rerun `reports/m1/run_checks.sh`; every `checks.tsv` row is emitted by the script, `diff-check` has a matching log, and no manual edits are required.

### F4 — MINOR — version build ID is configure-time HEAD; the test accepts `unversioned` and any LLVM string
- **File:line:** `CMakeLists.txt:22-38`; `tests/version/version_contract_test.sh:18-20`
- **Spec:** `SCOPE.md:310-312` (deterministic version with git/build ID and LLVM version/marker); `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:26`
- **Evidence:** `LANGC_BUILD_ID` is captured at configure time from `git rev-parse --short=12 HEAD`; a dirty tree reports the base commit, and the current M1 evidence reports `d8e98929366f` while the tree contains M1 changes. The comment at `CMakeLists.txt:22-23` says “exact commit being built, never … working-tree status,” which is false. The contract test accepts `^build: ([0-9a-f]{7,40}|unversioned)$`, so a Git checkout can pass with no git ID, and `^LLVM: .+$` accepts any non-empty string rather than requiring a version or the explicit unavailable marker.
- **Correction:** mark dirty builds (for example append `-dirty` when `git diff-index --quiet HEAD --` fails) or reject dirty configure; update the comment; tighten the test to require a hex build ID in a Git checkout, optionally compare to `git rev-parse --short=12 HEAD`, and require either an LLVM version or the exact unavailable marker.
- **Acceptance:** a dirty build reports `<hash>-dirty`; a clean build matches HEAD; the version contract fails if `unversioned` appears in a Git checkout; after the M1 commit the regenerated version evidence matches the M1 commit and `ctest --preset debug` remains 4/4.

### F5 — MINOR — `IdGenerator` is implicitly copyable/movable and can issue duplicate IDs
- **File:line:** `include/langc/support/id.h:39-50`
- **Spec:** `SCOPE.md:308` (stable typed IDs); `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:122`
- **Evidence:** `IdGenerator` declares no copy/move operations, so `auto copy = generator;` copies `next_value_`; both generators then return the same first ID. `tests/unit/support_test.cpp:41-51` only uses separate generators and does not cover copy/move. This is pre-existing scaffold code, but it is part of the M1 stable-ID infrastructure.
- **Correction:** delete the copy constructor/assignment and either delete move or define move to invalidate the source; add a `static_assert` and a duplicate-ID regression test.
- **Acceptance:** `static_assert(!std::is_copy_constructible_v<IdGenerator<SymbolId>>)` holds; attempting a copy fails to compile; a move test cannot produce two generators that issue the same ID.

### Assessment notes
- The exact diff is verified: `git apply --check --reverse reports/m1/M1.diff` succeeds and the working tree matches. The 61-file diff contains no M2+ implementation; the driver only supports `version`/`help`, and the runtime target is a link anchor.
- All nine saved configurations report 4/4 tests, and the `langc` driver is genuinely ASan/UBSan instrumented. The runtime library and support tests are also instrumented; only the runtime link test escapes the flags (F2).
- Stable typed IDs, distinct ID domains, and `ErrorKind::source` versus `internal` are present and tested. Version output contains all four required fields. The current base-commit build ID is acknowledged and should be regenerated after the M1 commit; F4 covers the dirty-build behavior.
- **SCOPE status edit:** acceptable documentation consistency fix, not an unauthorized scope change. Only the status line changed; D04 approval was already recorded in the baseline ledger. The edit was made by the implementer rather than the owner, so owner countersignature would be cleaner, but it does not change scope or semantics.
- **CI:** the workflow YAML parses and the job matrix is valid, but GitHub-hosted CI was not executed. The ledger states this explicitly and does not claim a hosted CI pass; the local owner-environment matrix is the available acceptance evidence. Literal hosted-CI execution remains an environment limitation, not an implementer-fixable code defect.