# M8 fixes — review round 9

- R8-01: manifest/descriptor stores erase all carriers for the same slot in both fixed point and block walk; entry block does not join backedge descriptor state; memcpy/memmove/memset/calls invalidate descriptors; load result element/mutability must match carrier. Remaining: arbitrary aliasing/byte-copy detection, 8-byte alignment/16-byte layout, copy-transfer mode.
- R8-02: `BoundsProof` gains `enum_variant`/`variant`; enum payload requires a matching enum proof, not a bounds guard; bounds-proof loop skips enum proofs. Remaining: enum.tag/payload variant agreement proof generation.
- R8-03: exact operand counts for extract/tag/payload/insert; unit payload produces no result; enum.make requires a tag and unit/non-unit payload arity/type. Remaining: copy/move destination freshness, ownership, overlap.
- R8-06: renaming skips all definition blocks; explicit definition values supported. Remaining: edge-specific phi inputs and in-place `renameValues`.
- R8-07: aggregate/FatRef sret calls are representable; hidden-sret FatRef return accepted; scalar sret rejected; environment type/capability remains partial.
- R8-08: positive family coverage remains incomplete.
- R8-09: review files saved; ledger pending PASS.
