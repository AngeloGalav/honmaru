# The stage's moving objects (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `stage_scene` (all captures; the objects themselves in
`tekken_force`, the only capture that has any: five).

`0x201908(which)` runs each pass of the loop while live part 0x200 is on (`docs/specs/main_loop.md`). It takes the scene
holder `0x209E58(which)`: `+0x3C` objects, `+0x40` the first, `0x80` bytes each.

An object: matrix `+0x00`; shape `+0x40`; its collision copy `+0x44`; s16 `+0x48` (negative: not there); hung parts `+0x58`;
flags `+0x5C` (bit 0: hidden from the time it starts opening until it closes again); **`+0x5D` the state asked for, `+0x5E` the
one last seen** (when they differ the motion takes `+0x5D`; otherwise both follow the motion); place `+0x60`; model `+0x70`,
which is also where its motion record starts.

A motion: step of the way `+0x00`, of the turn `+0x10` (a frame's worth); script entry `+0x20`; set `+0x24` (hinge place
`+0x00`, one byte per state `+0x14 + 4·state`: the way it moves); frames left s16 `+0x28`; state now `+0x2A`, before `+0x2B`;
way `+0x2C`.

- `0x2012F8`: may state `+0x2B` go to `+0x2A`? A byte table at `0x2C1020`, `[now + 4·before]`; no: `+0x2A` goes back. Result 1/0.
- `0x2013E0`: a new state. Ways other than 0 and 0x13 take the script entry `0x310B30 + 0x20·way`: six floats and the frame
  count s16 `+0x1C`; each float is divided by the count.
- `0x201500(object, motion)`: new state if asked; then, while frames are left, the frame's matrix (`0x1D6740`: Z, then Y, then X)
  times the object's (`0x1D57C0`). Ways 0xD–0x10 turn about the set's hinge place, with the frame's matrix on the other side.
  The place `+0x60` is the model's `+0x50` through the matrix. Shape 3 moves its walls (count at model `+0xB0`), shape 9 its
  floors (`+0xA0`), five vectors of 16 bytes in each 0x50 record. The hung parts (model `+0x40` list, `+0x4C` count) get the
  same. At the last frame state 0 becomes 2 and state 1 becomes 3.
