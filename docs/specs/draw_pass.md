# The drawing of a frame (J8.6)

How the game builds the display list `gs_core.md` draws. Addresses NTSC-U.

## 1. The packets' ring and the scratchpad

**Verified** by `draw_trial` (the original's own drawing code, run from a capture with the transfers modelled, gives a list
that `t4r_gsreplay` draws as the console did: practice_mode, survival, story_battle, tekken_force).

- Every builder writes a piece in the scratchpad and sends it with `0x1803B0(from, qwords)`: DMAC channel 8 copies it at the
  channel's own MADR, the end of the list. The list is a ring of 0x80000 bytes at `0x100000`; the MADR starts there each frame
  (`0x2324C8`). Nothing else keeps the list's end.
- `0x180368(to, from, qwords)` and `0x180320(to, tag)` fetch from RAM into the scratchpad (channel 9; the second one a source
  chain whose tags travel too, so the data follow the first tag), `0x180470` waits, `0x1801F8` turns the two or three buffers
  `0x2320E0(kind, reserved)` set up. None of it reaches the list: only what `0x1803B0` sends counts.
- A frame has two lists: the drawing environment (`0x22A578`: 8 tags and an END, 0x100000 to 0x10009F) and, from `0x1000A0`,
  everything else.

## 2. The steps

**Verified** (the main loop's own order from `0x196A58`, qwords per step as `draw_trial` prints them):

| Step | When | What |
| --- | --- | --- |
| `0x2324C8(0)`, `0x22A578`, `0x2325F8(1)` | always | the list's start, the environment, its END |
| `0x256B40` | `0x35742C`'s flag | pieces queued by others |
| `0x1FF888(0, 0)`, `0x244648` a fighter, `0x1FF888(1, 0)`, `0x1FF888(2, 0)` | parts bit 2 | the fighters' textures and first pass |
| `0x196940` | always | fog and clear, the stage, the reflections and shadows, the sorted translucent pieces |
| `0x20DB98` | | the floor's grid |
| `0x1FF888(0..2, 1)` | parts bits 2 and 8 | the fighters' second pass |
| `0x23A778`, `0x246DC8` and `0x247F80` a fighter, `0x248498` | | the 3D effects: sparks, trails, lines |
| `0x249A68`, `0x1FEFE0`, `0x22B6A0`, `0x250988`, `0x27FDE8`, `0x251290`, `0x2512B8`, `0x1DCA28`, `0x2512E0` | by mode | the 2D |

## 3. VU0's programs

The chain at `0x3094F0` (`0x18D4E8`) uploads the clipper's two programs; `0x18D528` runs them by VCALLMS at 0, 0x13 and 0xF
(instruction pairs). **Verified**: the uploads match the captures' VU0 micro memory.
