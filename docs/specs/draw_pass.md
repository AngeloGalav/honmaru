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
| `0x1FF888(0, 1)`, then `(1, 1)`, `(2, 1)` | parts bit 2; layer 0 only without parts bit 8 (with the stage they are among the sorted pieces) | the fighters' second pass |
| `0x23A778`, `0x246DC8` and `0x247F80` a fighter, `0x248498` | a fighter's two, as `0x244648` above: only if `0x215E60(0x40, i)` and `0x215600(i)` say it is there and shown (test `draw_order`) | the 3D effects: sparks, trails, lines |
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

## 5. The stage's nodes

**Verified** by `draw_builders` on the eight captures. A node is 0xC0 bytes: matrix +0x00, centre +0x50, instance +0x84, next +0x8C
(+0x88 in the sorted list), draw routine +0x90, its subject +0x94, visible byte +0xA4 (1 inside, 2 across a side), shown byte +0xA6.

- **`0x181EF0(view, pass, fighter)`**: the stage's lists, the moving textures (`0x2344D8`) and, in pass 0, the drifting things
  (`0x2096B0`). Pass 1 draws again, with the shadow's texture, only what `0x257C20` leaves in.
- **Matrices `0x180EF0`**: world, world times camera, lamps (the transpose of the lamps at `0x2C67B0` times the inverse of the world
  without its move), lights.
- **Meshes `0x1808E8`**: a 24-qword packet (UNPACK of 21 at 0xB), then the meshes' DMA tags as they are. When the node's byte +0xA4 is
  2, the triangles go through the EE's clipper (`0x18D1D8` does the VIF codes, `0x18D528` the triangles): a vertex is tested against
  the guard band `0x2DB610` and the GS's plane; a strip with nothing outside is sent whole, a triangle that crosses is cut by five
  sides (`0x259360`) and sent as a fan. The cut's weights are t = |da / (db + da)| and 1.0-and-a-bit (`0x2DB53C`) - t.
- **Textures** `0x233B60(texture)` / `0x233AE8(texture)`: the pixels' chain to the GS and the TEX0 to draw with.

## 6. The main pass, `0x196940`

**Verified** by `draw_builders` on the eight captures; not reached there: `0x209EE0` (since verified by `stage_again`; the centre's fourth word, a radius, is kept), `0x209E88` and `0x23E400` (**inferred** from the
code). Order, when parts bit 8 is on: fog `0x2529E0`, stage scripts `0x20CEA8`, things `0x2064D8`, props `0x20E218` (parts bit
0x800), ground light `0x1FF030`, stage pass 0, shadows `0x182040`, the list at `0x1CDF5B0` (emptied after), the sorted pieces
`0x1823E0`, blur `0x240350(1)`.

- **Fog**: row `0x2D8BD0 + 0x18 * stage`: s16 r, g, b; s32 near +8 and far +0x10 (times 10); s16 thickness +0xC and +0x14. The factors
  `0x35741C` = d / r and `0x357420` = near value - near * d / r.
- **Shadow `0x257A60(fighter)`**: a map 256 dots wide centred on the fighter and looking along the lamp (`0x209110`), size
  256 / f32 `0x357438`. It sends the environment `0x2DAE30`, 18 bones times the shadow's matrix (`0x1D436D0`), the shadow mesh
  (skeleton +0x1D4), for fighter 0 the other's mesh too when it is within reach, then the screen's environment again and the darkness
  (`0x2DAEF0 + 0x40 * i`; table s16 `0x2DAF70` by stage, fading past an edge on stages 3 and 5).
  `0x257C20(centre, radius)` tells what the map cannot reach: beside it, or 300 above the highest bone.
- **Sorted pieces** (`0x182128`, `0x22CA30`, `0x182370`): the stage's translucent nodes, the two fighters' second pass, the bystanders and the
  sprites with a depth, in a pool of 0x180 nodes at `0x1B21930`; by view depth (+0x48), farthest first; equal depths keep the reverse
  of the list's order. When 0x180 are waiting the 0xC0 farthest are let go.
- **Sprites** (`0x23C328` sorted, `0x23A778` in front of everything): projected centre, half width size * scale * (z / 4) / divisor,
  strips of 1, 4, 8 or 16 by width; blend 0 to 3 = ALPHA 0x44, 0x68 with FIX, 0x62 with FIX, 0x89. Out of sight, a sprite with a life
  ages one more a frame.
- **Blur** `0x240350(when)`: once a frame at most, before the first fighter or at the end.

## 7. The effects over the scene

**Verified** by `draw_builders`: trails and rings on the captures that show them; the sword, the grid, the ground light and the
glow with their flags forced in RAM (`T4R_POKE`). The layout engine's shapes 4 to 8 are **inferred** (same emitters, no data seen).

- **Trails `0x246DC8(fighter)`**: blocks of 0x54 at `0x2D5530`: count, histories (+8, 16 points each) and last four poses (+0xC),
  on +0x14, showing +0x18, start afresh +0x1C, wanted +0x20, looks +0x24 (0x40 each at `0x2D4F30`: offset, r g b, size, depth
  offset, bank, alphas from +0x2C to +0x30), bones +0x3C. They show while s16 fighter +0x2C8 is set, always for characters 0x10, 0x11,
  0x1C, 0x1D, 0x2D, 0x48, 0x49 (the last two have 4 trails while hitting, else 2). Four points a frame from a curve through the last
  four poses (weights at `0x357360`); points less than 10 apart are dropped; ribbons across the bend, squares where they are too close.
- **Sword `0x247F80(fighter)`**: blocks of 0xF20 at `0x1CE3220`: 75 rows of three points, five new a frame; drawn as strips of the
  picture behind them (the frame buffer as texture, offsets 1.6875 and 1.78125), then the blade's shine on each side that faces the camera.
- **Rings `0x248498`**: the list at `0x357384` (emptied): each up to three layouts (layout2d.md) in the scene's camera, with their own
  turn, size and fade.
- **Layouts**: shapes 3 to 10 are triangles (3, 4, 7, 8) or four corners (5, 6, 9, 10); even ones have a colour a corner; from 7 on a
  picture with float coordinates. A triangle with a corner off the GS's plane is left out; of four corners the first or the last can be.
- **Grid `0x20DB98`** (u32 `0x3579AC`): 30 by 30 squares of 1000 around the fighters, fading with the distance.
- **Glow `0x1FEFE0`** (u32 `0x356C10`): the 512 by 512 copy of the picture over it, the packet at `0x2D7E50`.

## 8. Made ready before the drawing

**Verified** by `draw_ready` (whole RAM after `0x1FFA70`, 40 cases on each of eight captures, kind 10's lamps and the end's states
forced; the close-up of an ending with lamps of its own is **inferred**, no capture has it).

- **`0x1FFA70`**, in the loop's tail after `0x20A1E0`: the rigs of the fighters that run (`0x215E60(0x40, i)`) and are shown
  (`0x215600(i)` = u32 `0x1CC9600 + 8 i`) go to the list `0x357958`, its end to `0x357960`. For each fighter that runs: the lamps
  `0x208458(rig +0x174, rig + 0xE0)`, the matrices `0x182BB8`, the costume to show (+0x1F0 to +0x1EC, then -1), the constants
  `0x1FF930` when the costume's layer is 0 or 1, and the head's place on the screen (`0x182A80`, integers at fighter +0xDA8, +0xDAC).
- **Matrices**: inverse(bind * inverse(bind 0)) * world * camera; rig +0x160 is bone 13's place in the camera.
- **Lamps**: the set `0x1B21790 + 0x50 n` {ambient, lamps}, a lamp 0x30 bytes (colour, way). `0x208388` picks the set `0x2C61C0` in
  states 1, 2, 9 to 13, 22 to 26, 28 to 30 and in the winner's close-up; its ways turn with the camera (`0x2082C0`).
  In kind 10 two lamps flicker: two waves each at `0x1B21750` and `0x1B21730`, constants from `0x3553E0` and `0x355408`; they draw from the
  game's random numbers.
- **The stage's textures** are sent once: the loader queues their packets at `0x1D42C70` and sets u32 `0x357434`; `0x256B40` sends them
  in the next frame's list. A GS that keeps its memory needs nothing else but the button pictures (`0x1DC508`).
