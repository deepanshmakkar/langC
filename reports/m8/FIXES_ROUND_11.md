# M8 fixes — review round 11

- R8-01: fixed-point descriptor transfer now clears on raw Store as well as mem*/calls; cross-block store→load rejects.
- R8-02: enum proofs are excluded from bounds-proof validation; `enum.payload` checks proof range before access, requires an enum-variant proof with an in-range guard, a dominating matching `enum.make`, and a tag comparison whose result is the proof guard and which drives the dominating block condition. Missing/forged proofs reject without crashing.
- R8-03: aggregate copy/move reject identical source/destination; freshness/ownership remains partial.
- R8-06: renaming skips definition blocks (preserving post-definition uses), rewrites phi incoming values and all other instruction/terminator uses, then runs the verifier. Edge-specific per-definition stacks remain partial.
- R8-07: hidden-sret aggregate/FatRef calls and FatRef no-value returns accepted.
