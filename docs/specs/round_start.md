# A round's start (J8.5)

What a round's first state runs: places, skeletons, trails, the crowd's poses, the camera, the computer players.
Facts from Ghidra and the listing. **Verified** by `mode4_frames` (whole frames from the end of state 9, 0
mismatches; the branches marked † were not reached by it). Port: `core/fight/round_start.{h,cpp}`.
Stage lists come from `0x20CAB8(layer)`; a place is 0x70 bytes: position +0x30, rotation in radians +0x40, id +0x60.

## 1. The places, `0x1A74C0(act)`

`0x3577E0` picks the area. A position is stored at fighter +0, +0x14 and +0xE00; the turn at +0xE and +0x7E, 16 bits.
Radians are folded into 0..2π, then × 65535 / 2π, truncated.

| act | Places |
| --- | --- |
| 0, 1 † | one player at x = −1000 or 1000, z = 500, turn 0 |
| 2, 3, 7, 0xE | both at place `pick % count` of the list at layer 0 +0x3C (count +0x38) |
| 8, 0x15 | the same from +0x44 (count +0x40), the count being the places with id below 100 |
| 0xB † | from the replay's record: `0x26A198` for both |
| 0xF, 0x21 † | the player at x = −`0x1AA110()`, the other at the origin |
| 0x12 † | both at the demo's player (`0x25C490`), else x = −1000 and 1000 |
| others | pair `pick % n` of the 0xD0-byte pairs at +0x34 (count +0x30), the second place 0x60 further |

Height, pitch and roll are then 0. Outside mode 6, the extra fighters take the places at layer 1 +0x4C in order.
`0x1A8320` puts the crowd (kinds 1 and 2) on the layer 1 places whose id is in `pick * 50 + 200 .. + 49`, facing
the middle of the fighters.

`0x1A7F58(f)` centres the first move: the root offsets of its first and last frame (`0x1A1570`) are summed and taken away
from the three positions, unless bit 0x2000 of the move's flags (+0x28) is set.

## 2. The first state, `0x1BB3A0(act)`

Words `0x357830` and `0x357834` get the state of the act: 0 and 1 → 0xC, 2 → 1, 3 → 2, 9 → 0, 0xB to 0xD → 5,
0xF → 0x10, 0x11 → 0x11, 0x12 → 0x12, 0x14 → 0x15, 0x16 → 0xD, 0x17 → 0xE, 0x18, 0x19 and 0x21 → 0x10, 0x1A → 3,
0x1B to 0x20 → 0x16 to 0x1B, every other act 4. The round's counters are cleared, `0x357838` only when the act isn't 7, 8 or 0x15.

## 3. The fighters

- `0x182430`: every bone's local matrix from the rest pose (rotations at rig +0x1A0, offsets +0x1A4, 12 bytes each), its world matrix
  from the parent at bone +0x80, its inverse at rig +0x194. Bone 0x6F has parts further on for character 0x12 (6) and body 0x25
  (27 to 30). Then the feet, the head, the extra parts and the skins.
- `0x258260`: finds a character's extra parts by name among the bones after 0x6F.
- `0x186810`: the feet: the floor under the fighter, five bone lengths, and the foot's size as shares of a bone's length; characters 3,
  4 and 0xB have shares of their own (`0x355B14` to `0x355B30`).
- `0x1AE5F8`: the eight push radii (+0x4C0, step 0x10) from the character's table (`0x2AFCB0`), changed by the low 4 bits of the move's
  halfword +0x32, and zero for the parts an attack, a throw or an airborne state takes out.
- `0x246CD8`, `0x245CB0`: the trails of hands or feet, by body number.
- `0x2598F8`: the crowd's motions, each sampled once per frame into heap 2: a table of (motion, record), a record holding its frame
  count, then 23 quads per frame; at most 64 motions. Here a pose is only marked and sampled when it is first read (`first_pose`; its readers are `0x259AA0` and `0x259C88`):
  it hangs on nothing but the motion, the frame and the mode of the record that brought it in. Test: `first_poses`.

## 4. The camera, the stage's sounds, the computer players

- `0x216880`, `0x217088`: the camera stands 4,000 from the middle, square to the fighters' line, field of view 50; on the other side when the
  player is on the right in kind 8 (and kind 7 with `0x1AA0B0`).
- `0x221700`, `0x221A08`, `0x221A58`, `0x221778`: a stage's sources get louder between a far and a near distance, panned by the camera's side.
- `0x1C3478`: each record (0x480 bytes at `0x361060`) is reset, then takes 0x78 bytes of behaviour for a level 0 to 4 and a rank 0 to 7
  (`0x2B2698`, or `0x2B3958` in the demo).
