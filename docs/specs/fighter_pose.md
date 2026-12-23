# A fighter's pose for the frame (J8.5)

`0x25ABA0(f, still)`, called for every fighter after the walls. Facts from Ghidra and the listing. **Verified** by
`mode4_frames`: 0 mismatches over 20,000 frames (four runs). Port: `core/fight/fighter_pose.{h,cpp}`.
The pose block is at fighter +0xF0C; it holds the current quads (+0x2C), the quads blended from (+0x30), the local matrices
(+0x20), the world matrices (+0x24), the parents (+0x1C) and the bone count (+0x18). `still` keeps the head and the floor.

## 1. Order

1. A member of a Tekken Force row (kind 5, five to a row) repeats its leader's sample and only places its own root.
2. The blend's step `0x255E78`.
3. The motion at frame (+0xA4) − 1: 23 quads (`0x259AA0`), then `0x182CC8`. Quads 0 and 1 are the root's two offsets.
4. Yaw (+0x20) = the fighter's turn + the yaw of quad 2.
5. Flags +0x198 and +0x19A: the position moves so that the root stays where the previous frame had it.
6. The root, `0x25A158`. 7. The blend with the old quads. 8. 18 local matrices from the quads named by `0x2DBF08`.
9. The floor, the head, the world matrices, the lights.

## 2. The blend between two moves (+0xE74)

| Kind | From → to | Ends |
| --- | --- | --- |
| 1 | the pose the fighter had → the new move | at 0, or when the move forbids it (flag 1, or +0x173) |
| 2 | this move's end → the move asked for (+0xC4) or its follower (+0x328) | at its length, or on flag 2, an attack still active, +0x15A |
| 3 | this move's end → the follower named in the move (+0x10) | as 2, and on +0x25F |

+0xE90 is the length and +0xE98 the position, both 20.12. The share is their quotient (+0xE88). Offsets are added (+0xE7C × share);
quads 4 to 22 mix, by spherical interpolation for rotations and linearly for quad 6 and those below 3. Move flag
0x8000000 drops the vertical offset.

## 3. The root, the floor, the head

- Root matrix +0xDD0 from the 16-bit turns. Offset (x, z) turned by −(turn), as (x·c + z·s, x·s − z·c), is added to +0xE00; the first offset
  alone goes to +0x14. Kinds 1, 4 and 5 take only the height. A held fighter (+0x181) takes nothing, or the height when 2.
- `0x25A498` (demo and Force): height +0x58 follows the floor `0x189D18`: half the way up, or down with speed +0x5C growing by `0x355DDC`.
- `0x257D88`: on move flag bit 29, the head turns to the nearer fighter that has byte +0x19B: an eighth of the way each frame,
  within limits `0x355D64` to `0x355D74`; past `0x355D54` or `0x355D58` it doesn't swing over to the other side. Afterwards it returns in 4 frames by quarters.

## 4. The lights, `0x208D38(out, pose, pos)`

Directions are the columns of `out`, colours the rows of `out + 0x40`, the ambient the last row. Three cases: the stage's own list; three lights scaled by
the stage's gain (`0x2C6044 + 8 × stage`); in the demo and Force two fixed lights and a third that follows the lamp at `0x1B21920`, fading with distance.
