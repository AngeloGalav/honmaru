# Input pipeline — pad read → per-port state (J4)

All facts **verified** from the disassembly (`fn @` addresses) unless marked *inferred*. Ported in
`src/fight/input.cpp`; diff tests `input_remap`, `input_buttons`, `input_frame` (which covers
`merge`).

## Per-frame pump — `fn @ 0x00197800`

Once per frame (called from the main loop; verified: the only caller of the pad read `fn @ 0x00221540`):

1. if `countdown > 0`: `countdown -= 1` (demo/menu input freeze, see below).
2. for port `p` in 0, 1: `raw = pad_read(p)` (`fn @ 0x00221540`, the libpad read — HLE boundary);
   then `remap(raw, p)` (`fn @ 0x00197590`), then `buttons(raw, p)` (`fn @ 0x00197668`).
3. `merge()` (`fn @ 0x00197770`): the four "either player" globals below.
4. `fn @ 0x001DDF80` / `fn @ 0x001DE2C8` — demo-skip and start-button menu handlers (not ported;
   they fire pad rumble `fn @ 0x2248A0(10, 0, 0x100)` and mode switches).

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
swaps left↔right and keeps up/down). Engine conversion: `pad_game_raw()` (`src/input/pad.cpp`);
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
  2 on the way into the live phase (`src/fight/round.cpp`, the `0x199D08(1)` comment).
- `fn @ 0x0019B0D8` (round reset only, from `fn @ 0x00199E08`): for a CPU fighter it writes the AI
  word from the array at `*(0x3577C0)` (stride 8, `+0x20`/`+0x24`/`+0x30`) into `kMapped[port]`;
  for a human it stashes the current pad word there instead.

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
