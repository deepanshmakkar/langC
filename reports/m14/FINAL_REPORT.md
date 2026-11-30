# M14 final report

## Scope and authority

- Owner `m12851` authorized M14 only and resolved B04; D14 is recorded in `SCOPE.md` §12, `research/DECISION_LOG.md`, `PROJECT_LEDGER.md` and `reports/m14/OWNER_BLOCKER.md`.
- M13 is accepted and frozen. No M13 source/semantics/fixture was reopened and no later milestone was authorized.
- Implemented: interference-graph allocation with coalescing/simplify/freeze/spill and bounded iterative spill rewrite; deterministic reverse-postorder layout with fall-through and predicate inversion; allocator-independent post-RA verification; both allocators retained with linear-scan default via internal `LANGC_RA`; comparison metrics and tests.
- No CLI expansion, no new source semantics, and no M15 diagnostics were added.

## Evidence

- Frozen diff: `reports/m14/reviewer-round2.diff`, SHA256 `294e23d351b92575812d6e4da48ffb2c1e79be35f1c00216584a26e2b723c214`.
- Frozen status: `reports/m14/reviewer-round2.status`, SHA256 `c17f7ccd0f1fdd414efe0ee29e29f00122caac321d0c29e8c10a8b8f86efbed0`.
- `git diff --check` exit 0 at review and post-review.
- Six configurations pass 32/32: `reports/m14/fix-debug-ctest.log`, `fix-release-ctest.log`, `fix-asan-ctest.log`, `fix-ubsan-ctest.log`, `fix-asan-ubsan-ctest.log`, `fix-gcc-ctest.log`.
- Focused evidence: `reports/m14/findings-targeted.log`, `native-compare-targeted.log`, `metrics-current.log`, `reports/m14/METRICS.md`.
- Mutations: `reports/m14/mutations-round2.log`; terminator liveness, layout order, allocator selection and CFI mutations were each detected by targeted CTest. Restored tree: `reports/m14/postmutation-ctest.log`, 32/32.
- Post-review verification: `reports/m14/postreview-build.log` and `reports/m14/postreview-ctest.log` (32/32, 57.85s, SHA256 `9f806b878a6bf45aad606e0bd605d44d7353e8a6fd58d8c063290d2ad522ab44`).

## Independent review

Fresh D14 reviewer `del_mx36zldl_vyg6`, model `opencode-go/beam-free`, thinking `xhigh`, read-only new context, reviewed the exact frozen tree and returned:

```text
MILESTONE: M14
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE
```

Full result: `reports/m14/reviewer-round2.txt` (SHA256 `59cd91f69b074e9714e2d5abfbaa814b61bc642488d4960781aec4268b70e60b`). Round-1 `NEEDS_CHANGES` findings F1-F3 were fixed before the PASS round.

## Outcome

M14 is independently accepted. No in-scope findings remain. Implementation was committed as `392368eab82ada52faee59631b5526b63c84d324`. Fresh post-commit Debug configure/build/CTest passed 32/32 in 61.77s (`reports/m14/postcommit/`); no source changed after review.
