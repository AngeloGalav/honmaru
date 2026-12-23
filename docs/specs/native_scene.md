# The scene without the PS2's drawing (decision D24)

How the stage, and later the rest, is drawn from the game's files as corners, triangles and materials. The old way (`draw_pass.md`, `vu1_programs.md`, `gs_core.md`)
stays for what is not converted and as the reference.

## The way of a stage model

1. `gs::stage_model` (`core/gs/mesh.cpp`) reads a model of a MAPTK4 container (`formats/stage_geometry.md` §1.4) as the loader left it in the RAM: one mesh of corners, an
   index list and parts, one part for each run of strips with the same material. Made once, kept by the model's address and a sum of some of its words, since another stage can be
   loaded there.
2. The ported game code still decides what is shown, where and in what order. `draw_node` hands the port of the scene a `gs::ModelAt` (matrix to the screen, texture shift, fog, how much of it
   shows, which side is the front) instead of writing the model's packets. The EE's own clipper is not needed: nothing is left out by piece.
3. A mark in the list keeps the order with what is still drawn from packets.
4. A painter with a graphics chip places the corners itself (`Painter::takes`). For the others `gs::place_part` does it: place, clip in front of the eye, drop the hidden side.

## What goes this way

| | State |
| --- | --- |
| Stage strips of programs 0x295 (plain) and 0x456 (shifting texture) | native |
| A model with any lit (0x65), mirroring (0x3ED) or projected (0x37D, 0x780) strip | packets, whole |
| A node the fighter's shadow falls on (node+0xA5 = 1) | packets |
| Bystanders, fighters, shadows, effects, 2D | packets |

**Still the PS2's in the native part:** a material is the four registers of the strip's header (ALPHA, CLAMP, TEX0, TEST), the texture is found through the GS's memory, and the order is kept by a mark
in the display list. These go next.

## Checked (2026-12-24)

- Pictures at frames 1000 to 1300 of three fights, old way against new, both placed by the processor: at most 110 of 522,240 pixels differ by more than 24 of 255, seven of the twelve pictures
  by 5 or fewer. Up to 35,911 differ at all.
- The game's RAM without the list's room (0x100000 to 0x17FFFF) and the sound: the same sums at 150 points of each of the three fights (1,500 frames each).
- Not checked: stages other than the ones those fights load, the story's scenes, Tekken Force, speed.
