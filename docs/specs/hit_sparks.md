# The sparks of a hit (J8.5)

Facts from Ghidra and the listing. **Verified** by `mode4_frames` (0 mismatches). Port: `core/fight/hit_sparks.{h,cpp}`.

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

## 6. What a piece does each frame

The node list (`main_loop.md`, `0x233768`) calls the routine at +8 of each node. **Verified** by `effect_nodes` (0 mismatches over 21 captures, every branch
fed with random nodes). Port: `core/fight/effect_nodes.{h,cpp}`. The node: +0x18 flags (0x10000 finished), +0x1C 0 on the first call, +0x20 the place, +0x30 the turn,
+0x40 the size, +0x50 where it is now, +0x60 its scale, +0x64 how clear, +0x68 sheet, +0x6C joint, +0x70 light, +0x7C colour, +0x80 motion, +0x84 the frame, +0x86 the
last one, +0x88 the picture, +0x8A the last one, +0x90 its own. Everything but the drawing stops while the film stands still.

- `0x2372A8`, `0x2374D8`: follows a joint of the sheet's motion; +0x18 bit 0x1000000 a file with every frame, else `0x1861B0`, read once per motion and frame
  (`0x3572B8`, `0x3572BC`). The pictures stop at the last (`0x2372A8`) or go round (`0x2374D8`).
- `0x237708` drifts along a random angle with a swing, `0x237A40` a puff outwards from a box of 64: both shrink to nothing over their life.
- `0x237D48`, `0x2383A8`, `0x238D10`: thrown from a box (or a ball, flag bit 31) in a cone, turned about x and y, falling by +0xB0 a frame, ending under the ground with
  flag 0x20000000. The last two fade near the camera and are sorted by depth; `0x238D10` takes its colour from how far it is above a cone (`0x3572C0`, `0x3572C8`).
- `0x238AA0` throws spark +0xBA now and then, +0x8E times; kind 0x1C not next to a fighter.
- `0x2409F0` the sun's flare: the stage's light of kind 2 (`0x2408D0`), nine rings (`0x240928`) through the middle of the screen, dimmer when a fighter's in front.
- Drawing lists: `0x23A6B8` chains the node to its sheet's picture (`0x1CDAFA0 + 16 × sheet`, 64 bytes a picture, +0x38); `0x22CAB8` adds {node, depth} to
  `0x357A58` (room left in `0x357A5C`).
- `0x1861B0(to, motion, part, frame)`: u16 parts +2, tracks +4, tracks needed +6; offsets +8, then a kind per track: 5 to 8 a turn (three halfwords of
  1/32768 of a half turn, made a quaternion), else a place. Between two frames: a straight line, or the quaternions' arc. `0x357BAC` how far the frames start.

## The skid of map 8

`0x241938`, armed for map 8 only (juggle_wall_tick.md): the last part of the trail (`0x241640`) alone. The limb's bit comes from the table `0x2D35A0`; a new spark comes
when the task starts or when the limb touches the floor and has moved by more than `0x355988` (squared, x and z) since the last one. The spark is kind 0x30, at the limb's x and z and the
floor's height + 30, without speed, turned by a random number times `0x35598C`. **Verified**: test `skid_effect`, 0 mismatches.
