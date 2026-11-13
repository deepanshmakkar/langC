# Orchestration and Reviewer Isolation Verification

**Date:** 2026-11-13
**Scope:** setup records for D06, D08–D10; not a compiler milestone acceptance.

## Owner-verified session status

The owner reported the following checks as completed before M1 started:

- Implementer: `deepseek/deepseek-flash`, thinking `high`.
- Reviewer: `deepseek/deepseek-flash`, thinking `max`, fresh `reviewer` context per round.
- ACP delegation: verified.
- Reviewer filesystem write isolation: tested PASS.
- Bubblewrap: operational.
- Billion Context: connected, lean prompt packing enabled.
- Implementer session-only repository write permission: granted.

This file records the owner-provided status. The implementer did not independently
re-run the full Pi/Bili agent-routing test; that remains an external harness check.

## Local bubblewrap read-only probe

The project sandbox is configured with `filesystem.allowWrite: []` in
`.pi/sandbox.json`. A direct bubblewrap probe was executed in the owner environment:

```bash
bwrap --ro-bind / / --dev /dev --proc /proc --unshare-pid --die-with-parent \
  bash -c 'echo probe > /home/debianuser/projects/compiler/.bwrap_write_probe'
```

Result: exit code 1, stderr `Read-only file system`, and the probe file was not
created. This confirms bubblewrap can enforce a read-only repository view.

## Isolation boundary

- Reviewer tools are a soft allowlist: `read`, `bash`, `grep`, `find`, `ls` plus ACP.
- Bash can read files and execute commands; write isolation is the enforced property,
  not confidentiality of repository contents.
- Reviewer must not edit repository files and must not be asked to do so.
- Reviewer cannot waive failed checks, change scope or override the normative spec.

## Evidence

- `.pi/sandbox.json`
- `reports/m1/environment.txt` (bubblewrap 0.12.0)
- This probe result
