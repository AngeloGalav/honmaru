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

## 4. The frame's start and the fighters

**Verified** by `draw_builders` (every call of each builder in a frame of eight captures: 504 calls, the list and all RAM equal).

- **Environment `0x22A490`**: entries of the table `0x2CDCC0` (16 bytes a tag, sent as REF): 0, then entry 2's data inside the list
  with its last two registers replaced by u64 `0x31E480 + 8 * u8[0x1CCAFB6]` and `0x31E4C8 + 8 * u32[0x1CCAFA4]`, then 3, 0x10 and
  0x11. The last two's data in RAM get FRAME 0xA0000, XYOFFSET 0x7200_00006C00 and SCISSOR 640 by 448 at +0x10, +0x20, +0x30.
  `0x2325F8` closes with a REF of 17 qwords at `0x31E740` and an END.
- **Model state** `0x2041E8(1)`: REFs `0x311980` (8) and `0x311A00` (2); any other argument, and `0x2042E8`: `0x311A20` and `0x311AA0`.
- **Fighters `0x1FF888(layer, pass)`**: layer 0 sends the model state first. For each rig in the list u32 `0x357958` up to the
  pointer at `0x357960`: the costume's slot is rig + 0xB0 * u32[rig + 0x1EC]; when slot +0x208 is `layer`, the textures' tag at
  slot +0x210, then `0x1FF4D8(rig, pass)`: 17 qwords (UNPACK of 14 at 0: the rig's first two rows, the matrices at +0x20 and +0x60,
  the light at +0xA0 with x, y, z of three rows over 128), then the model's (slot +0x200) meshes at +0x88 + 0x28 * pass, 2 halves
  of 5 pointers to {count, list}; `0x356988` 1 leaves out the second half.
- **Mesh list `0x200338(count, list)`**: DMA tags sent as they are; one whose third word's low 24 bits are 0 says in its second
  word how many of the next are matrices: each of those is sent followed by the 4 qwords at its address.
- **Cloth `0x244648(rig)`** (parts bit 0x200000 and rig +0x1BC; the node of fighter i is `0x1CDFAF0 + 0xC0 * i`, drawn when its +0x84
  is not 0): twice, outside and inside: the texture's tag at `0x1CDFDB0 + 0x140 * i + 0x50 * (2 * costume + side)` and its TEX0 written
  at every address of the list `0x1CE0030 + 0x200 * i` (the side 1 only when u32 `0x357AD8 + 4 * i`), 24 qwords (UNPACK of 21 at
  0xB, programs 0x2B then 0x53), and the mesh's (+0x98) pieces. The 21: the node's matrix; (0,0,0,1) - rig +0x160, w an integer 1 for
  the inside; node times camera +0x40; the transpose of (transposed rig +0xE0 times the node's inverse), rows scaled by the
  vector `0x329250` for the inside; the light at rig +0x120, its w's the fog's factors `0x35741C` and `0x357420`, 0 and node +0x74;
  node times camera.
