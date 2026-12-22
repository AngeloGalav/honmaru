# Tekken Force's own routines (J8.5)

Read from the program 2026-12-22. The capture `tekken_force` (game mode 9, stage 12, 13 enemy slots) is the test's state.
Status: §2 to §4 are **verified** by `force_targets` (random crowds, 0 mismatches). §5 lists what has no port yet.

## 1. Where things are

- Block at `u32@0x357468`: +0x1B0 list of the wave's enemies, +0x7A8 the player, +0x7B0 the goal (vec4), +0x7E0 a stand-in fighter, "the
  marker", which only marks a place, +0x1B5C list of way points (vec4), +0x1D5C how many, +0x1D60 five found ones.
- Enemies: fighters of 0xF20 bytes from `u32@0x2A9428` on, count `u32@0x3560E0` (`0x1B9DF8`); `0x25C0F0(f)` tells the marker.
- Fighter fields used here: +0x68 whom it faces, +0x19B in play, +0x19D plays itself, +0x6BC health (16.16), +0x20C distance to the
  player, +0x27E frames down, +0x2E4 frames since it came, +0x4C kind (0 a full fighter, 6 a simple one).

## 2. Whom the player faces, `0x1B4198`

1. `0x1B3E40`: the nearest enemy to `0x3577F8`, 0 when it is dead or there is none.
2. `0x1B36C0(player)`. `picked` = `0x3577FC`, `behind` = `0x357800` (a target a wall hides).
   - Free (move flag 0x80000 off, no throw, state not 0x1800/0x1C00) and one of the pad's bits 0x800, 0x1000: `0x1B33C8`, the next one in
     either way round; the pick with the largest or the smallest turn from the present one within 6000.
   - Else, nothing picked nor hidden, and the present one is the marker or not down: `0x1B3108` when someone is around, else the marker,
     set on the goal.
   - `0x1B3108`: least turn, under a quarter, within 2000; without one `0x1B2F60`, the nearest.
   - Someone "around" is alive, of kind 0 or 6, and not dropping in: out for under 60 frames, 1000 above and within 1500.
   - The pick stands at the end of a move (+0x15C = the move's +0x10). Between 2000 and 5000 away behind a wall (`0x1B9C00`, not on stage
     14): the player faces the marker, which `0x1B2BA0` puts on the way point nearest the target that the player sees, over 1500 away.
   - Nobody left (`0x1B2DE8`): the marker on the goal (`0x1B2F20`).
3. Block +0x1DB8 set: player +0x2CA = 600. `0x357808` counts down; at 0 it clears `0x357804`.

`0x1B3D18(player)`, from the state's change: takes a waiting pick (or `0x1B3108`'s when that one isn't down).

`0x1B9C00(f, to)`: the stage's bodies around the middle of the line (`0x1952B0`, a ball); kinds 3 and 9 have quads (0x50 bytes: four
corners, normal). `0x1B96E8` tests a quad at 100 high: both ends on different sides, and the crossing inside it.

## 3. Pushes

- `0x1C0870`, in place of the two-fighter push (`body_push.md`): every ordered pair in play where both are down, or both are full
  fighters, and not both in a throw. `0x1C0348`: two of kinds 1..7 are one ball (+0x4E4, 800 apart), the one nearer the player gives way by
  `0x35509C`/`0x3550A0`, else `0x3550A4`/`0x3550A8`; the rest `0x1BFBB0`, the solver of `body_push.md` with the constants at
  `0x355088..90`, halves. Next to a throw only the other one moves, and the player keeps who stopped them (+0x250, +0x25D). x and z only.
- `0x1B90B8(a, b)`, from the fighters' frame: an enemy in a throw with the player moves by the longer of both root motions (+0x650); a kind
  6 by its own.

## 4. The camera, `0x21BFF8`

Settings: 0x48 bytes at `0x1CC9930`, index `0x356C40`.

- Target: the player's; a new one after +0x40 frames while the old one lives. −1234 in shot +0x5C starts afresh.
- The seen place follows at +0x38 (+0x3C for the marker) of the gap, times `0x35570C`; exact when shot +0xD8.
- Eye: on the line from the target through the player, +0x18 behind, +0x20 above the floor; aim +0x1C ahead, +0x28 above. The last line
  holds when they are within +0x2C (squared) or in a throw, with half the aim.
- Shot +8: a turn of more than +0xC..+0x10 degrees a frame is cut to it.
- Blend by +0x44: 0 `0x21DBA8` (distance and aim by +0x30, angles by +0x34, the short way), 1 `0x21D9E0`; percent. None when
  `0x2CA7B0` is 7.

## 5. Without a port

`0x2602C0` (the waves, items and barrels each frame), `0x260A20` (its drawing). A Tekken Force fight has no new enemies until then.
