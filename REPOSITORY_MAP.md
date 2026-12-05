# langC repository map

This document describes the directory structure and historical record of the `langC`
compiler project. It is a snapshot companion to the Git repository.

## Top-level layout

- `AGENTS.md` — agent workflow rules for the compiler milestones.
- `SCOPE.md` — approved MVP boundary and milestone scope amendments (normative for project).
- `PROJECT_LEDGER.md` — milestone state, decisions, blockers, accepted commits, event history.
- `README.md` — project overview and build instructions.
- `REPOSITORY_MAP.md` — this file.
- `CMakeLists.txt`, `CMakePresets.json` — build system.
- `.clang-format`, `.clang-tidy` — formatting/static analysis configuration.
- `.github/` — GitHub workflows.
- `.opencode/` — project-level OpenCode agent configuration (safe, no secrets).
- `spec/` — normative compiler toolchain specification (read-only authority).
- `src/` — compiler implementation.
- `include/` — public headers.
- `runtime/` — runtime support library.
- `tests/` — unit, integration, golden, ABI, backend and tooling tests.
- `reports/` — milestone evidence, logs, diffs, reviewer verdicts, findings.
- `research/` — research notes, decision log, experiments.
- `docs/` — additional documentation.

## Compiler implementation (`src/`, `include/`)

- `src/frontend/` — lexer, parser, formatter, AST, package/module loading, test discovery.
- `src/sema/` — semantic analysis, HIR, evaluator.
- `src/mir/` — mid-level IR.
- `src/ssa/` — SSA construction, typed SSA, optimization, provenance verification.
- `src/analysis/` — analysis passes.
- `src/backend/` — x86-64 backend, machine IR, scheduler, regalloc (linear scan + graph coloring), layout.
- `src/llvm/` — LLVM IR emission (reference backend).
- `src/driver/` — CLI driver (`main.cpp`).
- `src/support/` — shared support.
- `include/langc/` — public headers mirroring src structure.

## Runtime

- `runtime/` — runtime C++ support library and CMake.

## Tests

- `tests/unit/` — unit tests.
- `tests/golden/` — positive/negative/sema golden fixtures.
- `tests/mN/` — milestone-specific harnesses and fixtures.
- `tests/bridge/`, `tests/frontend/`, `tests/fuzz/` — specialized test suites.
- `tests/m11/corpus/` — differential corpus.

## Evidence and history (`reports/`)

- `reports/mN/` — per-milestone reports, logs, diffs, reviewer verdicts, findings, acceptance records.
- `reports/mN/postcommit/` — post-commit verification evidence.
- `reports/bridge/` — bridge contract evidence.

## Research

- `research/DECISION_LOG.md` — owner decisions and scope amendments.
- `research/` — investigations and notes.

## Specification

- `spec/compiler_toolchain_spec_v2_1/` — normative, read-only specification.

## Historical backup directories (excluded from snapshot)

The following `*.__old/` directories and `New folder*` directories contain
Windows backup/metadata junk and are intentionally excluded via `.gitignore`:
`docs.__old`, `reports.__old`, `src.__old`, `include.__old`, `runtime.__old`,
`tests.__old`, `.github.__old`, plus `*.Zone.Identifier` files.

## Build artifacts (excluded)

`build/`, `.tmp/`, object files, etc. are ignored.

## Local harness state (excluded)

`.pi/` (machine-specific). `.opencode/` is included (project-level agent config).

## Relationship of authority

1. `spec/compiler_toolchain_spec_v2_1/` is normative.
2. `SCOPE.md` is the approved MVP boundary.
3. `AGENTS.md` defines workflow.
4. `PROJECT_LEDGER.md` records state/decisions.
5. `reports/` stores evidence.
6. `research/DECISION_LOG.md` records owner decisions.
EOF
echo "written"