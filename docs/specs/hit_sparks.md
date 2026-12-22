# The sparks of a hit (J8.5)

Facts from Ghidra and the listing. **Verified** by `mode4_frames` (0 mismatches). Port: `src/fight/hit_sparks.{h,cpp}`.

- `0x23C178(kind, at)`, kinds 0 to 0x42; `0x23BFF8(kind, at)`, kinds 0 and 1, three sheets from `3 * kind + 0x21`. `at`: three integers of place, a direction in
  halfwords (+0x10), a turn (+0x18) used by records with bit 0x40. Kinds 5 and 6 point backwards. The sound (`0x226D98`, table `0x31CB4C`) is skipped in the replay's slow steps.
- `0x23BA70(record, place, turn, side)` allocates the nodes (`0x239508`, `0x233620`): nothing unless the sheet is loaded (`0x1CDAFAC + 16 × sheet`). Record: +0 list, +8 sheet, +0xB bits (1 has a motion, 2 moves,
  4, 8, 0x10 twice the speed on a one-frame sheet, 0x20, 0x40, 0x80), +0xC to +0x10 size, +0x14 speed, +0x1C count, +0x1E frames, +0x20 on colour and movement, +0x30 how much each one's life varies.
- `0x269180`, `0x269AC8`: remembered for the replay, six per frame, 0x28 bytes each; a big one takes a lesser one's place.
- `0x241AD8(_, place)`: six splashes around a place on the floor, each at a random turn within its sixth: kind 0x27, 0x29 on stage 9, and on stage 6 0x28 near the middle, 0x29 outside.
- The limb effects, objects of `0x2D3630` that run until they clear their +0x20 (+0x22 fighter, +0x24 age, +0x2C limb, +0x34 the limb's place, +0x38 the last
  distance squared, +0x40 where the last mark was, +0x64 the hit's time): `0x241640` a limb on the ground: kind 0x2E each time it has moved more than
  `f32[0x355980]` (squared), and on stage 5 kind 0x2F, the faster the likelier; `0x241448` and `0x241278` kinds 0x1D and 0x1B away from a blow; `0x240F30` a
  ring of 3 to 11 of kind 0x1B under a landing (always 3 on stage 2; fewer when many nodes are in use, `0x233510`). The ring's step is read before the
  first ring sets it (`0x357AB0`, `0x357358`), so the first ring after start-up is a point.
- **Bytes nobody writes.** The records these build on the stack, `0x269180`'s five unused places and byte +0x2B of a moving spark's block keep what the
  stack held. The port writes zeros; the tests zero the original's frame on entry.
