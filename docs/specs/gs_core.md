# The GS core: display lists drawn as the machine draws them (J8.6)

Status (2026-12-22): **verified by picture** on six save states: the chain each one holds, replayed through
`core/gs` and the developer VU1 interpreter, gives the original's frame (clothes, projected shadows, sparks,
smoke, bystanders, reflections and sky). The beach's wet sand differs from the captures' screenshots, which are wrong there (§5).

## 1. Why

The game describes every 3D frame as one VIF1 DMA chain. The first renderer (`core/scene`, `ports/linux/render`) rebuilt
the picture from the disc's meshes, and lost what only the chain holds: draw order, GS state per batch, exact
integer depth, streamed textures, destination alpha, the shadow texture, the effects. The engine now draws the
chain itself.

## 2. Pieces

| File | What it does |
| --- | --- |
| `core/gs/vram.*` | 4 MB local memory; page, block and pixel order of every format |
| `core/gs/gs.*` | GIF packets, registers, transfers, CLUT buffer, vertex kick, rasteriser |
| `core/gs/vif.*` | DMA chain walk (CNT, NEXT, REF, REFS, CALL, RET, END, TTE), VIF1 codes, UNPACK, double buffering |
| `core/gs/geometry.*` | the engine's versions of the VU1 programs ([vu1_programs.md](vu1_programs.md)) |
| `tools/gsreplay/vu1.*` | VU1 interpreter: the reference for the engine's own versions of the programs; tools only |

- Colour and depth buffers are kept in raster order and written back to local memory when something else reads
  or writes their pages (the shadow texture is drawn, then sampled).
- Textures are decoded once and kept until a page they use changes. A primitive keeps a pointer to the decoded
  copy and to its palette, so a transfer does not force the queue to be drawn.
- The queue is rasterised in bands of 16 rows, each in the primitives' order, on several threads. The result does
  not depend on the number of threads.
- Coverage is exact: 1/16 pixel positions, integer edges, top-left rule. Colour, fog and texture coordinates
  are truncated after interpolation. Bilinear weights have 4 bits.

## 3. The chain (verified, eight save states)

- The packet memory is a ring at 0x100000 (0x80000 bytes). In all eight mode 4 captures the frame's chain starts
  at **0x1000A0**. The `END` tag it stops at is VIF1's TADR in `eeHwRegs.bin` (0x10009030).
- 0x100000..0x10009F holds an earlier, short chain.
- The scratchpad's packet state is at 0x70000020 (`0x1801F8` rotates two or three buffers; `0x1803B0` sends one
  with the DMAC's channel 8 and waits for ring space against +0x30, +0x34).

## 4. GS state of a fight frame (verified, GS.bin of the captures)

FRAME 0xA0000 (base 0, width 640, CT32), ZBUF 0x3A00008C (Z16S at page 0x8C), XYOFFSET 0x7200_00006C00, SCISSOR
640 x 448, TEX1_1 0x61 (bilinear), TEX1_2 1, TEST_2 0x50000, ALPHA_2 0x48.

## 5. Open

- **The beach's wet sand** is darker than in the captures' screenshots, and their sheet of water ends in a straight edge. Those screenshots are an emulator's
  hardware renderer's. Replaying the same lists with Ad / 255 in place of the GS's Ad / 128 brings the edge back and halves the difference (mean of the floor's rows, blurred: 0.041 to
  0.031, 0.049 to 0.026, 0.041 to 0.023 on three captures): **inferred** that the emulator does that. The core keeps Ad / 128. No picture of a console was compared.
- Mipmaps, AA1 and dithering are not modelled; no capture uses them so far (**inferred** from the pictures).

## 6. Reproducing

```sh
# unzip a save state into build/sv/<name> (Python's zipfile reads it), then
docker/dev.sh build/dev/t4r_gsreplay build/sv/survival --tag 1000a0 --out build/scratch/survival.png
```
