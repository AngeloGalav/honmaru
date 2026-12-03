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

## Open

- Which raw bit is which button (*inferred* only: bits 12–15 are the direction pairs from the
  cancel rule; the countdown mask hints bits 4–8, 11 are start/select/analog).
- The consumers: the fighter's command recognition reads these globals (gp-relative −0x6b48/−0x6b40
  region) — not yet mapped; the menu code uses the merged globals.
