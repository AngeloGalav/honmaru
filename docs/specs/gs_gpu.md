# The GS on a GPU

How the engine draws the console's pictures with a graphics card: `core/gs/draw.h` (what is drawn), `ports/linux/render/gpu_painter.*` (SDL_GPU,
Vulkan) and `ports/linux/shaders/gs.*.glsl`. The parser of GIF and VIF packets, the registers, the local memory and the textures' decoding are those of the software
version (`core/gs/`); only the pixels move. The 2D layers (texts, HUD, menus) go through the same painter, by `core/scene/canvas.*`.
The software version stays, as the reference at the console's own size (`--software`), and takes over when there is no usable GPU.

## 1. What the game asks of the GS

Seen in the draw states of the fights (measured in our own runs; **verified** there, other places may ask for more):

| | |
| --- | --- |
| Buffers | colour at page 0, 640 wide, 32 bits; depth at page 0x8C, **16 bits (PSMZ16S)**; the shadows' at page 0x1DB, 256 wide, 16 bits; the arena's screen at 0x15B, 512 wide |
| Depth tests | GEQUAL nearly always, GREATER once, ALWAYS for the clears. Nearer is greater |
| Blends (A B C D) | 0101, 0201 with As; 0211 (the picture's alpha); 0221 with FIX; 1202; 2001; 2101; 2200 |
| Alpha tests | GEQUAL and EQUAL against 0x80 with FB_ONLY on failing, LESS than 0 with RGB_ONLY (never passes), GREATER than 0 |
| Not seen | destination alpha test, PABE, FBA, colour wrapping |

## 2. The pixel

The shader does everything up to the blend in whole numbers of 0 to 255: the wrap rules, the four texels, the texture functions, the fog, the alpha test. The pipeline
blends and tests the depth. The points where a GPU isn't a GS:

- **The factor of a blend goes up to nearly two** (255 / 128). The source's product is made in the shader. For the destination, factors over one are cut to one,
  except in Cd · C alone, where the part over one is drawn as a source times the destination.
- **The alpha has two uses.** As a factor it is a / 128, kept in the buffer it is a / 255. A draw whose destination's factor is As writes its colours, then its alpha in a second draw.
- **Cs · Ad + Cd** is drawn twice with the kept alpha (a / 255), each time with 255 / 256 of the source: the sum is a / 128. The additions saturate, so the order is free.
- **(Cs - Cd) · Ad + Cd**, and any other sum that takes the picture times its own alpha, has no factor in the pipeline: with a / 255 it came out at half strength (the beach's
  wet sand, whose sheet then showed a straight edge). The shader does the sum in whole numbers on a copy of the buffer. One copy serves draws in a row, so they must not overlap: the sand's tiles don't.
- **Products are cut, not rounded**, when they are added or taken away: the shader does it. In Cs · As + Cd · (1 - As) the GPU rounds, so the shader takes just under half a step from the source: without it, map 6's fog, many layers deep, came out lighter. What is left is one or two
  steps of 255 a layer.
- **The depth is a whole number.** Surfaces in the same plane (a poster on its wall) count on the later one winning a tie. The shader cuts the depth to the buffer's unit.
- **The alpha test keeps some of what fails** (FB_ONLY). Two draws: what passes, with depth; what fails, without. One when the alphas of the texture and corners leave no doubt.
- **A buffer read as a texture** is bound directly; when it is the buffer drawn into, a copy is taken first. An upload over a buffer's last rows takes only those from it.
  What the GPU drew is not written back to the local memory: a palette or a picture read from there would see the old bytes. Not met so far.

Sprites cover whole GS pixels, scaled. Their coordinates stay within those the GS reaches, so that a picture's neighbours in a sheet don't bleed in. The 2D pictures the GS
draws with the nearest texel are filtered when the picture is larger than the console's.

## 3. Textures and draws

All textures are in one atlas (2048 × 2048 × 6), with their palettes applied, found by a sum of their contents: the game sends about 1.4 MB of the same textures every frame.
Draw states are records in a buffer, chosen by a number in each corner. A fight is 7,000 to 11,000 primitives in 200 to 1,100 draws.

## 4. Checked

`T4R_BOOT_MODE=2 T4R_UNPACED=1 T4R_FRAME_DIR=… t4r … --screen front --frames 1401 --pad …`, once with `--software`, once with `--width 640 --height 448 --supersample 1`,
the pictures compared pixel by pixel (lavapipe): the menu, the select, the VS page, fights on maps 0 to 11 of Arcade, a story fight, Time Attack, Survival, Team, Practice,
Tekken Force's notice, Options. The mean difference is 0.02 to 2.2 of 255; pixels more than 8 away are under 0.4 %, but for a few frames at 0.6 to 1.1 %.
What is left: edges drawn twice by the software 2D code where two triangles meet, ties between two texels, the rounding of blends.
On an AMD Radeon 8060S (RADV) without a window, 2,000 frames of a run to a fight: 7.6 s at 2057 × 1440, 17 s with four times the pixels; the software version takes 26.8 s at 640 × 448.
In an X11 window (Xvfb, lavapipe): resizing and closing. **Not checked:** other cards, Wayland's own protocol (the build has X11 only), the console's picture beside it.
