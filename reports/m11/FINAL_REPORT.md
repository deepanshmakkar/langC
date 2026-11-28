# M11 final report

Base: `b542756adbdac5b17e70e6ef660e31f7873dc2fd`.
Independent verdict: **PASS**, round 5, 0 critical / 0 major / 0 minor, FINDINGS NONE.
Reviewer: owner-approved `opencode-go/beam-free` route, fresh read-only context, accepted `xhigh` reasoning.

## Delivered

- Closed Machine IR representation, descriptor table, verifier, typed-SSA integer selection/legalization and x86-64-v1 GNU Intel assembly emitter.
- Conservative frame homes and fixed scratch registers; logical two-GPR fat-reference bundles with make/load/store/copy/projection/phi coverage.
- Checked arithmetic, division, shifts, normalized Booleans, branch lowering, hosted mangled entry, explicit trap call and GNU non-executable stack note.
- Native backend CLI assembly/Machine IR/executable paths with deterministic unsupported-M12 and verifier diagnostics; LLVM remains the reference backend.
- Native binaries containing no LLVM code or libraries. Hosted binaries still legitimately depend on libc.
- Exhaustive descriptor-form tests and generated inventory: **36 opcodes, 100 accepted forms, 238 rejected forms**.

## Evidence

- Exact reviewed packet: `reports/m11/current.diff`, 470742 bytes, SHA256 `ae8c31ac6c979d4204a26d3f8acbf2cdeb68232cec080d8d0e92dfd82b94d21b`; 146 manifest rows, SHA256 `7a8a0d961144134f899355d7988bdfaa06f72ecf7e948288eb38b2657e102454`.
- Exact-tree verification at verdict: `reports/m11/review-round-5-tree.log` — all 146 post-images matched; `git diff --check` exit 0.
- Verdict: `reports/m11/review-round-5.md`.
- Automated gate: `reports/m11/GATE_RESULTS.tsv` and `reports/m11/GATE_RESULTS.tsv.commands` — `failed_checks 0`; **24/24 CTest tests** in Debug, Release, ASan, UBSan, ASan+UBSan and GCC Debug.
- Native acceptance: `reports/m11/native-final.log` — **42 checks**.
- No-LLVM acceptance: `reports/m11/no-llvm.log` — **8 checks**.
- Assembly/Machine IR/object/ELF evidence: `reports/m11/evidence-*.log`, `*.mir`, `*.asm`, `*.o`.
- Quality: `reports/m11/tidy.log`, format check and `git diff --check` passed.
- Cumulative register: `reports/m11/IMPLEMENTATION_PLAN.md` — M11-001 through M11-018 implemented, automated and independently closed.
- Audit: `reports/m11/PRE_REVIEW_AUDIT.md`.

## Review history

- Rounds 1–3 could not deliver a verdict: approved DeepSeek reviewer provider returned HTTP 402 `insufficient_balance_error` before tool use. These are not passes.
- Owner decision `m04022` approved the equivalent Beam route for M11 without changing acceptance criteria.
- Round 4 returned NEEDS_CHANGES: unsigned RDX initialization, unsigned add/sub validity polarity, and narrow unsigned multiply width/truncation. All were fixed, related narrow division was corrected, and regressions were added.
- Round 5 independently closed those findings and rechecked prior closures and adjacent code; PASS with no findings.

## Limits

- M12 SSE2, calls/parameters/returns, aggregate ABI, FFI and runtime/core library are not claimed; unsupported native constructs fail explicitly.
- M13 scheduling, liveness, allocation and spills are not claimed; M11 uses conservative stack homes and fixed scratch registers.
- M14 graph coloring, hardening and performance acceptance are deferred.
- Source-reachable typed integer widths do not include U16; B16 truncation is covered at the Machine IR boundary without expanding source semantics.
- No scope or normative specification changes were made.

## Closeout

Implementation commit: `98bb11cab8d7856ae92e848f35608c6f2ab56f61` (`feat(m11): add verified x86-64 native backend`).
Post-commit verification: **PASS** — clean Debug configure/build, 24/24 CTest, native 42 checks, no-LLVM 8 checks, version contract and clean build ID `98bb11cab8d7`; see `reports/m11/postcommit/summary.md` and colocated logs.
