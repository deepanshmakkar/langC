# M8 fixes — review round 14

- Enum proof uniqueness: payload block must have the proof/compare block as its only predecessor (or be the same block), closing bypass edges.
- `enum.make` tag operand must be an `Iconst` equal to the declared variant; dynamic tags reject.
- Later same-block `enum.make` after payload and dominating aliasing stores/mem*/calls invalidate the proof.
- Aggregate copy/move reject reinterpretted alias operands as well as identical operands.
- No-phi renaming carries the latest definition across block order and rewrites later instruction/terminator/debug uses.
