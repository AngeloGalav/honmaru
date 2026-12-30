# Tekken Force's own routines (J8.5)

Read from the program 2026-12-22. The capture `tekken_force` (game mode 9, stage 12, 13 enemy slots) is the test's state.
Status: §2 to §4 are **verified** by `force_targets` (random crowds, 0 mismatches), §5 and §6 as they say.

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

## 5. The start and the script

Status: **verified** by `force_setup`, `force_waves` and the `self_rel_*` tests.

- The stage's script is a file of links from its start: two chains of zones. A zone: +0 next, +4 its area (filled at the start), +8 its
  events, +0xC the area's id. An event: +0 next, +4 conditions, +8 actions, +0xC how many times, +0xE how many are left. Both are chains
  by +0. An action: +4 its place, +8 the place's id, +0xA, +0xC values, +0x40 kind.
- When it loads, `0x25BF40` adds the file's address to every link: the zones, all their events (`0x25BEA8`), and all of both chains of
  each event.
- `0x25DB70` opens the block and the results, `0x25DBE8` checks the versions (script 1.0, places 1 or 2) and links the places by id
  (`0x25D6E0`), `0x25DCA0` puts everyone in the waiting list, empties the items and notes, opens the panel (`0x262118`) and runs the first
  event.
- `0x2602C0`: the waves, items and barrels each frame.

## 6. The drawing

Status: **verified** by `force_draw` (each step of the ends, random labels, items and notes), `force_panel` (the 2D commands) and
`draw_builders` with `T4R_DRAW_ONLY=262640` (the bars, in the display list).

### 6.1 Each frame, `0x260A20` (from the fight's frame, not in main mode 6)

1. Not paused: the waiting list from its end, without the first. One in play with +0x257 set: 10 points and a note where it stands.
   One that lies still and is further than `0x355F08`, or has lain 1800 frames, leaves play. It goes to the front of the list; when 9 or
   more are out, so do the others that lie still.
   One that never counts as still (stage 15 has one) or is the list's first can stay for good. The port's `beaten_most` (0: off) makes any leave so many
   frames after it is beaten.
2. The labels are shown when: the player is in play, block +0x1DB4 is 0, `0x197A78`, the state isn't 17, not paused, and the partner
   (block +0x1758) isn't in the move that ends stages 13 to 15 (move ids 0x8769, 0x876A, 0x8548; 0xAB81, 0xAB82; 0x9FFD, which also
   starts music 12 once).
   - Block +0x1DD0, whom they tell about: the player's opponent, else `0x357800`, else `0x3577FC` when set (the last one wins).
   - Each enemy of the wave whose +0x12 is 1: its number +0x16 over it. The one told about: its name (its kind's +0x1A), and the number
     when the kind's +0x10 is 1. Alpha: body +0x4C · 128 · `0x260968` (1; on stage 14 from 1 to 0 over 4000 before depth `0x355F04`).
   - Block +0x1DD8 over 180: a blinking word, 16 frames on and off.
   - `0x261250`: a text at a place of the world, moved in the camera's space, nothing outside the picture; left, right or centred. It
     leaves x, y, z and alpha at `0x2DD7C8`.
3. The items in block +0x764 (`0x25D3D8`): +0x80 0 turning (blinks in the last 120 frames, on stage 14 a smaller one), 1 taken: its word.
   The model is drawn as debris that doesn't move (`0x23F4A8`, `0x23F1F8`; each frame `0x23A118`).
4. The notes in block +0x1B50 (`0x25C810`): +0x20 0 points at a place, 1 and 2 seconds, which come from the right and the left in 13
   frames and leave after frame 55, 20 px a frame.
5. A round shadow under the player and the partner (`0x261460`), the end of a stage (§6.3), the names (§6.4).

### 6.2 The panel, `0x262640` (from `0x27FDE8`, main mode 4, state 13, not paused, not during the names)

Nodes at `0x2DCDD8`: 0 and 3 the bars' frames; 1, 2 and 4, 5 what was lost and what is left; 6, 7 the same over the heads; 8, 9 ten and one
beaten in a row; 10 SCORE; 11..20 the digits; 21..23 the chain's word and digits.

- Six digits of block +0x1780; block +0x79C beaten: tens 16 apart, ones 12 apart.
- A bar (`0x261BF0`): both left corners at −life · width / whole, the picture likewise. The life just lost stays 30 frames and fades:
  four of them for each fighter at `0x2DD32C`, the next one's index at `0x2DD52C`, the last known life at `0x2DD2F0`.
- The side with +0x19D set shows whom block +0x1DD0 tells about.
- Over the heads (`0x260F88`, `0x261E88`): half as strong for the one told about, a quarter for those with +0x176 set; the whole is
  200.0 of 16.16 for everyone, so a longer bar is a stronger enemy.
- The chain: block +0x1DE0 > 0, number +0x1DE2 (at most 99), slide +0x1DE4, colour by +0x1DE6 / 128.

### 6.3 A stage cleared, `0x263EE8`

Step `0x2DDF20`, time `+4`. Left to count `0x2DDF38`, counted `0x2DDF54`, worth `0x2DDF88` (7 each: seconds, life, five items); the scores
after each stage `0x2DDF70`; the code is shown `0x2DDF80`.

`0x263DE8` starts it, from round state 0x12 when the last enemy (block +0x1754) has no life left: step 1, time 0, left to count = time / 60,
life · 100 / whole, the five halfwords at block +0x1DC6; nothing counted; the life shown `0x261A38`, `0x24CA18`, and the shot `0x2CA540`
(12) on the player. Before that `0x263098` keeps the names for the end, in the block at `0x3574F8`: `0x262F50` the last enemy's (12 bytes a
stage at +0x8430: the title, copied to +0x8460 + 64 · stage when there is one and its kind's +0x30 isn't 0, and the full name), then on
stages 1 to 3 the texts of this stage's entries (12 bytes at +0x7350, second word first; the stages' ends are counted at +0x8564) are
copied to the free place +0x8560 points at, which must stay below +0x7350: what doesn't fit is 0. A missing second text is `0x357520`.

1, 2 the panel goes up; 3 to 11 the lines, one unit a frame with a tick every second one; 12 waits 300 frames or for Start; 13 fades to the
next stage (25 is the end); 14 (Start) counts all at once; 15 to 20 after the last stage: the four scores; 21 the total, the place in the
records (`0x36ED30`, 20 of 12 bytes) and with 0x3090 held together the code (`0x20C018`, as the other modes' with kind 2); 22, 24 leave.

### 6.4 The names, `0x263490`

`0x263338` starts them: state 1, count 0, `0x25CED8`, `0x25FE80`, `0x222EF0(18)`. `0x25FE80` places who stands behind them: the last
enemy (block +0x1754, first made active, +0x1758 = 1) at `0x2DC430` and the player (+0x7A8) at `0x2DC420` (x, z, s16 angle at +0xE), facing
`0x1B9E08(0)` in round state 21 or else the other side; the angle in radians is 2 · n · `0x355EA8` / `0x355EAC`, brought back into a turn by
`0x355EB0`..`B8` (the player's five numbers at `0x355EBC`). Six soldiers follow, if block +0x1AC has any waiting: records at `0x1D83C90` +
0x44 · i, place `0x2DC440` + 16 · i, kind 3 or 4 at random (`0x355ED0`), +0x16 a random 0 to 4. In the end the player and the last enemy are
shown (+0x19B) only when the computer has them (+0x19D = 0).

State `0x1D83E28`: 1 to 5 black with two lines of text (180 frames), 6 the names from below, as fast as they fit (`0x264BB0`): twelve-byte
records from `0x32AB20` (place, text, colour, gap; 5 = the enemies beaten in each stage, 6 = the end), 7 waits 7200 frames, 8 leaves.
The black (`0x2D8790`) clears in 900 frames.
