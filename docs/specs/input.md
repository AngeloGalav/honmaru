# Input pipeline — pad read → per-port state (J4)

All facts **verified** from the disassembly (`fn @` addresses) unless marked *inferred*. Ported in
`core/fight/input.cpp`; diff tests `input_remap`, `input_buttons`, `input_frame` (which covers
`merge`).

## Per-frame pump — `fn @ 0x00197800`

Once per frame (called from the main loop; verified: the only caller of the pad read `fn @ 0x00221540`):

1. if `countdown > 0`: `countdown -= 1` (demo/menu input freeze, see below).
2. for port `p` in 0, 1: `raw = pad_read(p)` (`fn @ 0x00221540`, the libpad read — HLE boundary);
   then `remap(raw, p)` (`fn @ 0x00197590`), then `buttons(raw, p)` (`fn @ 0x00197668`).
3. `merge()` (`fn @ 0x00197770`): the four "either player" globals below.
4. `fn @ 0x001DDF80` and `fn @ 0x001DE2C8`, ported as `quit_frame` and `start_frame` (**verified**: `start_frames`, every mode).
   - `0x1DE2C8`: Start (in the Theater's fights any button) on a pad that doesn't play. `0x1DE1E8(mode, pad)` says where it counts:
     never in modes 0, 2, 3, 9, 12, 13; in 4 not paused and in the demo (kind 1, 10) or when a side may join; in 5 once the resident
     files are loaded; in 6 and 7 on the second player's entry; in 8 for a film of kind 0 (the opening); elsewhere always. It sets
     u32 `0x357870 + 4p` and u32 `0x357868` (`0x1DDE80`); the tail's `0x1DE5B8` then goes to the main menu from modes 1, 5, 10, 11 and
     the demo, and the film player ends its film.
   - `0x1DDF80`: Start held and Select pressed on a pad that plays: u32 `0x35786C` = 1, the way out of a mode.

## Globals (gp = `0x35CB70`, verified from the loads/stores)

| address | gp offset | meaning |
| --- | --- | --- |
| `0x35600C` | −0x6b64 | button-table select: 0 = default table, else custom (user remap) |
| `0x356010` | −0x6b60 | `countdown` — demo/menu input freeze counter (s32) |
| `0x356020 + 4p` | −0x6b50 | raw pad state, per port |
| `0x356028 + 4p` | −0x6b48 | press edge `(old ^ new) & new`, per port, **masked while `countdown > 0`**: `& 0xFFFFF70F` (clears bits 4–8, 11 — *inferred*: start/select/analogs suppressed in demos) |
| `0x356030 + 4p` | −0x6b40 | "pulse" bits, per port (new press, or repeat pulse, see below) |
| `0x356038 + 4p` | −0x6b38 | "on" bits, per port (held ≥ 20 frames, or new press) |
| `0x356040 + 4p` | −0x6b30 | mapped (remapped) state, per port |
| `0x356048 + 4p` | −0x6b28 | mapped press edge `(old ^ new) & new`, per port |
| `0x356050` | −0x6b20 | raw0 \| raw1 |
| `0x356054` | −0x6b1c | edge0 \| edge1 |
| `0x356058` | −0x6b18 | pulse0 \| pulse1 |
| `0x35605C` | −0x6b14 | on0 \| on1 |
| `0x357D18 + 0x10p + j` | — | hold counter byte, port `p`, bit `j` (see below) |

Button remap tables (`fn @ 0x00197560`): `port * 0x20 + (custom ? 0x2A8FB0 : 0x2A8F70)`, sixteen
u16 entries per port — entry `i` is the mask raw bit `i` maps to.

## `remap(raw, p)` — `fn @ 0x00197590`

`mapped = OR of table[i]` over the set bits `i` of `raw` (16 iterations, LSB first), truncated to
16 bits. Opposite-direction cancel: if bits 12 **and** 14 are both set, clear both; then if bits 13
**and** 15 are both set, clear both (*inferred*: left+right and up+down on the d-pad cancel). Store
`mapped` at `0x356040 + 4p`; store `(old ^ mapped) & mapped` at `0x356048 + 4p`.

## `buttons(raw, p)` — `fn @ 0x00197668`

Store `raw` at `0x356020 + 4p`; `edge = (old ^ raw) & raw` (unmasked — the masked copy goes to
`0x356028 + 4p` only). Then walk the 16 bits **MSB first** (`j` = 0..15 ↔ raw bit `15 − j`, hold
counter `j`), building `pulse` and `on` bit-parallel (bit `15 − j` of each):

- raw bit clear → counter = 0, no bits.
- raw bit set, **new** (edge bit set) → counter = 1, `pulse |= 1`, `on |= 1`.
- raw bit set, held → `n = counter + 1` (byte); counter = `n`; if `n >= 0x14`: `on |= 1`,
  `pulse |= ((n & 3) == 0)`; if additionally `n >= 0x18`: counter = `n − 4`.

So a held button pulses every 4 frames after 20 frames of hold, and the counter wraps at 24 so the
pulse keeps coming (*inferred*: charge moves and menu repeat). Store `pulse` at `0x356030 + 4p`,
`on` at `0x356038 + 4p`.

## Raw bit layout — verified 2026-12-09

The pad driver (`fn @ 0x00221110`) stores `~((byte2 << 8) | byte3)` of the button struct at
`0x1CC9C80 + 0x14p + 0x10` — the two DS2 button bytes byte-swapped — and the pad read
`fn @ 0x00221540` returns that u16. So the raw word is (verified, four independent checks):

(The rest of the port's record, with a DualShock 2 in: +0 = 0x30, +4 = 0x73, +8 = 6, +0xC = 2; all 0 on an empty port. Verified in
the 13 captures of 2026-12-22. `0x221580(p)`, the "is there a pad" of the prompts, the menus and the pause page, answers −1 unless +0
is 0x30; `0x221560(p)` answers +0xC, 2 for a pad that rumbles.)

| bit | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | - | - | - | - | - | - | - | - |
| | L1 | L2 | R1 | R2 | Triangle | Circle | Cross | Square |

| bit | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
| --- | - | - | -- | -- | -- | -- | -- | -- |
| | Select | L3 | R3 | Start | Up | Right | Down | Left |

The checks: the title's PRESS START is `edge & 0x800` (`fn @ 0x001ABBD8`, 0x1ABE8C) and its
second check `& 0x100` = Select; the countdown mask `& 0xFFFFF70F` clears exactly the four face
bits + Select + Start; the remap cancel pairs (12&14, 13&15) are up+down and right+left; the
command tables at `0x30A090` flip only the 13/15 pair across the two side entries (a side flip
swaps left↔right and keeps up/down). Engine conversion: `pad_game_raw()` (`ports/linux/input/pad.cpp`);
the left stick folds into the direction bits (port choice, dead zone 8000).

## Consumers — verified 2026-12-09

The pump `fn @ 0x00197800` is unconditional for both ports; the fighters consume the **mapped
word** `0x356040 + 4p` through their per-frame tick, in the frame spine's hit phase
(`fn @ 0x0019AA48` → `fn @ 0x00197E18` → `fn @ 0x00197DD0` per fighter):

- `+0x6D0 == 0` — reacquire: `fn @ 0x0019E700` sets `+0x6D4 = kMapped[port & 1]`, `+0x6CC = 0x20`,
  `+0x6CA = +0x6CE = 0` and clears the input rings (ported: `input_reacquire`, diff test
  `input_reacquire`; the rings are `fn @ 0x0019D838`: the u16 rings at
  `+0x6EA`/`+0x8EA`/`+0xAEA`, 0x100 entries, and the change logs `+0xCEA`/`+0xD1C`/`+0xD4E`,
  0x19 entries; ported: `input_rings_clear`, diff test `input_rings_clear`).
- `+0x6D0 ∈ {1, 2}` — the live tick `fn @ 0x0019F200`. Its command matcher
  `fn @ 0x0019DA48(obj, side, mapped, edge)` writes `+0x6D4 = mapped` (0x19DCFC), matches the
  direction nibble against the tables at `0x30A090` (stride 0x12, entry 0/1 = the two sides) and
  latches the attack/direction state at `+0x268..+0x26A`. The high word `0x7FFFFFFF` in `+0x6D4`
  is the AI-takeover sentinel (written at 0x19F2EC/0x19F3F8).
- `+0x6D0 >= 3` — the fighter's input code does not run at all.
- CPU fighters get `+0x6D4` written directly by the AI decider `fn @ 0x00253FF0` (called from
  `fn @ 0x0019F200`); the pad word for their port is irrelevant in the live phase.
- `+0x6D0` setters: `fn @ 0x00199C78(state)` (all fighters; state 0 also zeroes `+0x6D4`),
  `fn @ 0x00199D08` (the two main fighters; ported: `fighters_set_6d0`, diff test
`fighters_set_6d0`), `fn @ 0x00199D28` (the `u32@0x3560E0` extra fighters, stride `0xF20`;
  ported: `fighter_extra_set_6d0`, diff test `fighter_extra_set_6d0`). The ported round flow sets 1 then
  2 on the way into the live phase (`core/fight/round.cpp`, the `0x199D08(1)` comment).
- `fn @ 0x0019B0D8` (round reset only, from `fn @ 0x00199E08`): for a CPU fighter it writes the AI
  word from the array at `*(0x3577C0)` (stride 8, `+0x20`/`+0x24`/`+0x30`) into `kMapped[port]`;
  for a human it stashes the current pad word there instead.

## The command matcher `fn @ 0x0019DA48(obj, side, mapped, edge)` — verified 2026-12-16 (code read; ported `input_command_match`, diff test `input_command_match`)

`mapped` is the fighter's input word this frame, `edge` its new presses. The direction nibble
is bits 12..15. Directions are numbered 1..9 like a keypad (5 = neutral), through the nine
u16s of the side's table `0x30A090 + 0x12·side` (entry k−1 holds direction k's nibble).
1. `held = 5`, `fresh = 5`. Only when `side < 2`:
   - `cur = mapped & 0xF000`;
   - `new = (edge | mapped) & 0xF000` when `edge & 0xF000`, else `cur` when it differs from
     `u16 obj+0x6D4 & 0xF000` (last frame's word), else 0;
   - for k = 1..9, the last table entry equal to `new` gives `fresh = k`, and the last one equal
     to `cur` gives `held = k`.
2. When `fresh == 5`, it becomes 0 if last frame's `u16 obj+0x6CC` has bit 0x20 (it was neutral),
   or if `held != 5`.
3. The attack latch (bytes `obj+0x268` / `0x269` / `0x26A`) runs when `u8 obj+0x179 == 0` or the
   three bytes are all 0:
   - `mapped & 0x90 == 0x90` and `edge & 0x90` → `0x26A = 1`;
   - else `edge & 0x80` → `0x268 = 1`;
   - else `edge & 0x10` → `0x269 = 1`;
   - else all three = 0.
4. Buttons `u16 obj+0x6CA`:
   - 0x10 if `mapped & 0x80`, else 0x100;
   - plus 0x20 or 0x200 for `mapped & 0x10`, 0x40 or 0x400 for `& 0x40`, 0x80 or 0x800 for `& 0x20`;
   - plus 1, 2, 4, 8 for the edges 0x80, 0x10, 0x40, 0x20.
5. `u16 obj+0x6CC = 1 << held` and `u16 obj+0x6CE = 1 << fresh`. Both get 0x2000 when
   `mapped & 4`, 0x4000 when `mapped & 8`, 0x800 when `edge & 4`, and 0x1000 when `edge & 8`.
6. `u32 obj+0x6D4 = mapped`.

## The live tick `fn @ 0x0019F200(f)` — verified 2026-12-16 (code read; ported `input_live_tick`, diff test `input_live_tick`)

A 0x80-byte frame with three locals: `M` = sp+4 (the input word) and `E` = sp+8 (its edges), plus
the halfwords at sp+0 and sp+2, which one AI call fills. `side` (passed to the matcher) starts
at 0. `G = u32@0x2A8BF8` (the game kind), `R = u32@0x3577C8` (replay = 2, record = 1).
`other(f) = u32@(0x2A9420 + 4·((s16 f+0x3C + 1) & 1))`, and `face = 0x2164F0(f, other(f))`.
`pad(f)` sets `M = u32@(0x356040 + 4·u16 f+0x3E)` and `E = (M ^ u32 f+0x6D4) & M`.

Switch on the controller type `u8 f+0x19D` (jump table `0x30A000`; ≥ 5 goes straight to the tail
with M and E unset):
- **0 (pad).** When `R == 2` and not (`G == 7` and `0x1AA100() != 0`): `s1 = 0x19C028(f)` (a
  replay record), then `face`.
  - `0x1AA0E0() != 0` and `0x1AA308() == 0`: `f+0x19E = 0`.
  - Otherwise: when `u8 s1+3 & 0x80`, `f+0x6D4 = 0x7FFFFFFF`; `side = u8 s1+3 & 0x7F`, stored at
    `f+0x19E` too.
  - Then `M = u16 s1+0`, `E = (M ^ f+0x6D4) & M`, and on to the tail.

  Otherwise, when `G == 9`:
  - `0x1BB590() == 0x15`: `face`, then `0x1C3A08(f, &M, &E)`, then the tail.
  - `0x197A28()` is 0x13, 0xE or 0xF: `M = E = 0`. When `f+0xC8 & 4` and `u16 f+0x15C ==
    u16 (f+0xC0)+0x10`, `M = 0x1000`. Then the tail.

  Otherwise (the usual path):
  1. `0x1A90A0() != 0` → `f+0x6D4 = 0x7FFFFFFF`. Then `face`, `pad(f)`, `side = u8 f+0x19E`.
  2. `keep = 1`, `hold = 0`. When `0x25C028() != 0`: if `0x25C570() != 0`, `keep = 0`,
     `hold = (0x1B2B30() == 0)` and `0x1B2B38(1)`; else `0x1B2B38(0)`.
  3. `G == 7`, `0x1AC398() != 0` and `0x1AC3A8(M) == 0` → `M = E = 0`, skip to 5.
  4. When `keep == 0`:
     - if `f+0xC8 & 4` and `u16 f+0x15C == u16 (f+0xC0)+0x10`, `M = 0x1000`;
     - else if `hold == 0` or `0x1A0308(f, 0x8001) == u32 f+0xC0`, `M = E = 0`;
     - else `M = 0x8000`.
  5. When `R == 1`: `0x19BF80(f, u8 f+0x19E | (0x1A90A0() != 0 ? 0x80 : 0), M)` (recording).
     Then the tail.
- **1 (scripted).**
  1. When (`0x1AA0E0() != 0` and `0x1AA100() == 0`) or `0x1AD4B0() != 0`: `M = E = 0` and
     `k = 0x1AA150()` picks the script: 1→4, 3→5, 7→0x16, 8→0x17, 9→0x18, 10→0x19, 11→0x1A,
     12→0x16, anything else → 1. Then `0x19E7C8(f, script, &M, &E)` and the tail.
  2. Otherwise, `G == 8`: `M = E = 0`, `0x19E7C8(f, 4, &M, &E)`, the tail.
  3. Otherwise, `G == 7` and `0x1AA100() == 0`: `M = E = 0`, `k = 0x1AC2E8()` (table
     `0x30A050`):
     - 0→4, 1→5, 2→2, 3→3, 4→6, 5→4, 6→0x13, 7→0x12, 8→0x14, 9→0x15, 12→0xC, 13→8, 14→9,
       ≥ 15 → 1, each as the script of `0x19E7C8`;
     - 10 → `face`, `pad(f)`, `side = u8 f+0x19E`;
     - 11 → `0x1C3A08(f, &M, &E)`.
  4. Otherwise, `R == 2`: `s1 = 0x19C028(f)`, `0x1C3A08(f, sp+0, sp+2)`.
     - `0x1AA0E0() != 0` and `G == 7`: `f+0x19E = 0`.
     - Otherwise `f+0x19E = u8 s1+3`.
     - `M = u16 s1+0`, `E = (M ^ f+0x6D4) & M`.
  5. Otherwise: `face`. `ai = 1`, except when `0x25C028() != 0` and (`0x25C560() != 0` or
     `u8 f+0x19B == 0`). `ai` → `0x1C3A08(f, &M, &E)`, else `M = E = 0`. When `R == 1`:
     `0x19BF80(f, u8 f+0x19E, M)`.
- **2 (CPU).** `0x253FF0(0x253FD0(u16 f+0x3E), &M, &E)`.
- **3.** `M = E = 0`.
- **4.** `M = E = 0`.
  - When `0x25C028() != 0` and `0x25C560() == 0`:
    - if `0x1B3F80(f) == 0` and `u16 f+0x2E4 ≥ 0x5A`, the random step below;
    - else if `u8 f+0x19B != 0`, `0x1C3A08(f, &M, &E)`;
    - else the random step.
  - The random step: when `s32 f+0x6BC > 0` and `0x2A2538() % 6 == 0` (signed remainder),
    `0x1C3A08(f, &M, &E)`.

**Tail:** when `f+0x6BC == 0`, `M = E = 0`. Then `0x19DA48(f, side, M, E)` (the command matcher)
and `0x19D8D8(f)`.

## The per-frame input step `fn @ 0x00197E18()` and `fn @ 0x00197DD0(f)` — verified 2026-12-16 (code read; ported `input_fighters_tick` / `input_fighter_tick`, diff tests of the same names)

- `0x197DD0(f)`: on `u32 f+0x6D0`, 0 → `0x19E700(f)` (reacquire); 1 or 2 → `0x19F200(f)` (the
  live tick); ≥ 3 → nothing.
- `0x197E18()`: `n = 0x1B9DF8()`, `x = 0x1B9E08(0)`. Unless `u32@0x2DFBBC` is `0x2DFC44` or
  `0x2DFC84`, runs `0x197DD0` for the two fighters `u32@0x2A9420` and `u32@0x2A9424`. Then, in
  every case, it runs it for the `n` extra fighters `x + 0xF20·i`.

## Live wiring (engine) — 2026-12-09

`FightState::tick` now calls `fight::input_frame(ram_, raw0, raw1)` every frame (the ported pump,
diff-tested) with the SDL pad converted by `pad_game_raw`; the frame spine
(`fight::fight_frame`) is called in the live state as the integration point for the fighter tick.

**Blocker for playable fights:** the live engine stubs every original callee
(`FightState::hook` default → 0), so the spine's fighter code — the matcher above included —
does not execute; `+0x6D4` stays 0 while `0x356040` tracks the pad (verified:
`T4R_FIGHT_DEBUG=1 t4r … --screen fight --pad "400:right,…" 2>&1` shows `mp=2000 in=0`).
Playable fights need the J4 live wiring: run the original per-frame code in the interpreter
(the `tools/diffharness` `Ee` + the `fight_frame_spine` leaves) over the engine image, and set the
fighters up through the original's own init instead of the synthetic stand-ins. That is the
deferred item "wiring the live J4 fight state to drive the fighters" (HANDOFF 2026-12-08).
