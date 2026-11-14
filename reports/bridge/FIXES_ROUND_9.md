# Bridge fixes — round 9

Three round-9 findings fixed.

- **F9-1 MINOR** CTFE now checks the unselected `if` branch structurally. `evalConst` still evaluates only the selected branch; the other branch is typed by `constExprType` (names, casts, operators, blocks, nested `if`) without evaluating values. Mismatched arms emit exactly one `E0301`; an unknown name emits `E0201`; dead calls are rejected as non-constant `E0305`; dead traps such as `1/0` are not evaluated.
- **F9-2 MINOR** A known function used as a constant now emits `E0305` (`function item \`f\` is not allowed in a constant`) instead of `E0201 unknown constant`. Function names are collected before constant evaluation so forward-declared functions resolve correctly. Genuinely unknown names still emit `E0201`.
- **F9-3 MINOR** Module loader failure paths now erase the `visiting` key before returning: the bundled-module rejection and duplicate-identity rejection no longer leave the set populated and fabricate a later `E0204 module cycle`.

## Regressions

Bridge contract now has 89 checks, adding:

- const `if` with `else { true }` rejected with exactly one `E0301`;
- const `if` with `else { missing }` rejected with exactly one `E0201`;
- const `if` with matching arms runs and returns the selected value;
- const `if` dead function call rejected with exactly one `E0305`;
- function item used as a constant rejected with exactly one `E0305` mentioning `f`;
- unknown constant still rejected with exactly one `E0201`;
- two importers of a module whose header declares a bundled module produce the real bundled-module `E0204` and no spurious `module cycle`.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: 0 failures.
Bridge contract: 89/89, 0 failures.
