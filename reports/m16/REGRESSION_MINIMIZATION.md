# Regression minimization workflow

1. Capture a failing input or IR under `reports/m16/regressions/`.
2. Reduce by deleting unrelated declarations, statements and expressions while preserving failure.
3. Re-run the relevant CTest or native harness after each reduction.
4. Store the minimal reproducer and the original failure log together.
5. Add a regression test or golden fixture when the minimized case is stable.