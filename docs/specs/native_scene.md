# The scene without the PS2's drawing (decision D24)

How the stage, and later the rest, is drawn from the game's files as corners, triangles and materials. The old way (`draw_pass.md`, `vu1_programs.md`, `gs_core.md`)
stays for what is not converted and as the reference.

## The way of a stage model

1. `gs::stage_model` (`core/gs/mesh.cpp`) reads a model of a MAPTK4 container (`formats/stage_geometry.md` §1.4) as the loader left it in the RAM: one mesh of corners, an
   index list and parts, one part for each run of strips with the same material. Made once, kept by the model's address and a sum of some of its words, since another stage can be
   loaded there.
2. The ported game code still decides what is shown, where and in what order. `draw_node` hands the port of the scene a `gs::ModelAt` (matrix to the screen, texture shift, fog, how much of it
   shows, which side is the front) instead of writing the model's packets. Only a model whose node has 2 at +0xA4 is
   cut at the picture's edges; of any other, a triangle with a corner off the GS's plane (0 to 4095 across and down, 0 to 65536 deep, or behind the eye) is not drawn at all (`ModelAt::cut`; a backdrop may be
   farther than the depth goes). Cutting them all showed surfaces the game leaves out, on stages 1 and 8. Pieces the game leaves out by their sphere are drawn: they are out of sight.
3. A mark in the list keeps the order with what is still drawn from packets.
4. A painter with a graphics chip places the corners itself (`Painter::takes`). For the others `gs::place_part` does it: place, clip in front of the eye, drop the hidden side.

## What goes this way

| | State |
| --- | --- |
| Stage strips of programs 0x295 (plain) and 0x456 (shifting texture) | native |
| Lit (0x65) and mirroring (0x3ED) strips | native; always placed by `gs::place_part`, not yet by a graphics chip |
| The floor the fighters' shadows fall on: strips of 0x37D and 0x780 | native, the same; 0x780 was not met in the stages looked at |
| Bystanders, fighters, shadows, effects, 2D | packets |

**The light after the cut (verified by the pictures below).** What crosses the GS's edges or the near plane is cut near (z = -w of `0x2DB5D0`), then above and below, then at the sides, at 2,040 pixels from the
middle (less across in a wide picture), always from the strip's own first corner; the corners made there are lit and mirror like the others. Big floor triangles show it: lighting
first and cutting after, or another order of the cut, moves the reflections on the airport's floor.

## Textures and materials

`gs::Images` (`core/gs/material.{h,cpp}`) keeps the images of the texture packets (`formats/texture_packets.md`) as they are in the file: rows of pixels of 4 or 8 bits, and tables of colours. A model names
its texture by a place in the GS's memory, often inside a larger image, so every image is noted by its tiles (32 by 16 pixels of 4 bits, 16 by 16 of 8, 8 by 8 colours), each under the number of
the place it would go to. The numbers are names only: nothing is written to a memory. `Images::material` makes a `gs::Material` of a part's header once: the cut out texture with its colours, the wrap,
the blend, the test. A moving texture is an image that takes over some tiles; what is made of those is looked up again.

The stage's textures are no longer sent to the simulated memory. Left to the registers: the frame's and depth's buffers, the scissor, the fog's colour and the filter. The order is still kept by marks in the display list.

## Fighters, cloth and the people behind

- **Fighters** (`draw_rig_plain`, `core/fight/draw_fighters.cpp`): the rig's mesh lists are walked for the bones' matrices, the double buffer's setting and the blocks; `gs::bake` makes a mesh of a
  block once, and the frame's bones and lamps go along as a `gs::MeshSkin`. `place_posed` (`core/gs/mesh.cpp`) hangs every corner on up to four bones and lights it, with ordinary floats.
- **Cloth**: a model of the stage's kind whose corners are other ones each frame (`moving`), so it is read anew. The lining's header names a texture of 256 by 256 where the file has 128 by 64: there only
  what the corners use has to be there.
- **People behind the fight** (program 0x318): two bones a corner (`gs::MeshPair`, `gs::MeshJoints`). Their headers have no test; it is the one of the state sent before them (0x311A20).
- Each owner has its own `gs::Images`: a fighter, a cloth, the stage, the people (whose textures are queued at 0x1D42C70). Their places in the GS's memory overlap.
- What cannot be drawn so goes by packets as before, whole. The people's textures are still sent to the simulated memory as well.

- **Shadows' silhouettes** (program 0x3B9, `cast_shadow` in `core/fight/draw_scene.cpp`): the same with 18 bones, flat: no divide, no lamps, no test of the sides. They have no texture: the
  picture they go into is a mask, 256 by 512 with an empty edge of one pixel (`Gs::shadow_starts`, `shadow_ends`), one a fighter. The floor's strips name it by 0x3B60 and take the stage's share of the light
  where it is set (`Material::shadow`; the share is the word at 0x2DAF04, 0x40 further for the second fighter; 128 is all). The mask still stands among the simulated GS's buffers under its page, so that a
  strip that goes by packets finds it, and the registers' packet after it is still sent.

## Effects and flat things

The game sets a texture, its edges, a blend and a test, then draws corners that are on the screen already. `fight/draw_pen.{h,cpp}` remembers the first and gives both to the sink (`ModelSink::add_flat`)
as triangles or sprites with a material; `Gs::flat` draws them. It stands behind the shared helpers: `draw_strip`, `draw_polygon`, the scene's sprites and the layout engine's shapes when they
go to the display list. Their textures are an owner of their own (`kFlat`), noted when `draw_texture`, `draw_texture_whole` and `draw_picture` send them.

- The sword's trail has the picture behind it for a texture (the frame's buffer, tex0 0x2A8128000: `Material::screen`). All pieces of a trail see the picture as it was before the first (`Gs::drawn_part`).
- The low fog of stages 6 and 11 (`draw_blur`; programs 0x4D5 and 0x560) is computed from the game's records (`fog_puffs` in `fight/draw_scene.cpp`, facts in `specks.md` and `vu1_programs.md` §5) and given as
  sprites through `pen_draw_as`: once for the puffs nearer than the fighters, once for the others.
- `draw_glow` (stages 9 and 11) keeps the picture, 640 by 448 shrunk into 512 by 512 at page 0x15B, at the end of the frame. Stage 9's screens show it in the next one: their tex0 is 0x264122B60, 24-bit, without
  alpha of its own. `ModelSink::add_keep`, `Gs::keep` and `Material::kept` do the same without registers. In the first frame, with nothing kept yet, the screens are black. On stage 11 the picture is kept
  but nothing was seen to read it.
- For what still goes by packets, the registers and textures are still sent as well.


## Checked (2026-12-24)

- Pictures at frames 1000 to 1300 of three fights, old way against new, both placed by the processor: at most 110 of 522,240 pixels differ by more than 24 of 255, ten of the twelve
  pictures by 18 or fewer. Up to 37,036 differ at all.
- Nodes in frames 1 to 1,200 of six fights (three or four stages): none goes through packets, of 48,159 in the airport and 10,407 or 12,097 in the others.
- With the textures from `gs::Images` the twelve pictures are the same bytes as with those from the simulated memory. 1,013 of 1,017 parts of the airport and 277 of 279 on the beach have a material; the others are the shadow strips.
- The game's RAM without the list's room (0x100000 to 0x17FFFF) and the sound: the same sums at 150 points of each of the three fights (1,500 frames each).
- Fighters, cloth and people against the packets' way (same frames and limit): the three fights at most 114 pixels, a fourth with cloth at most 86. By packets: none of 2,058 rigs in the three
  fights, of 2,971 people, and of 352 sides of the cloth. Cloth has been seen in one fight only.
- Silhouettes: none of 1,029 in the three fights by packets; the numbers of differing pixels are those from before that step.
- The core's own rasteriser, without a painter (640 by 448): the same twelve frames, at most 19 of 286,720 pixels differ by more than 24. It keeps 16-bit buffers raw, unlike a painter: check both.
- Flat things of the three fights: all 37,581 native, 29,054 of them the sword's trail in the first. The fog and the kept picture are not on their stages.
- Every stage of a normal fight, 0 to 11 and 16 (`view --stage`, frames 1000, 1100 and 1200 of the same story fight): at most 66 of 522,240 pixels differ by more than 24, but for 289 on stage 9
  (thin lines of the far floor). The game's RAM without the list's room and the sound: the same at 120 points of each. For this the packets' way had to be mended: its key of decoded textures took two
  cut-outs of 8 by 8 in one picture for the same one (stage 4's shop).
- The fog and the kept picture (stages 6, 9 and 11, frames 1000, 1100 and 1200): the same numbers of strongly different pixels as with their packets, at most 66 and the 289 of stage 9. In 225 frames each the fog
  never went by packets, and all 199 reads of the kept picture on stage 9 were native. That the comparison sees them was tried by leaving both out: up to 199,177 pixels on stage 6, 23,143 on stage 9 and
  1,759 on stage 11. The fight's first frames (974 to 984) differ by at most 4 pixels, the core's own rasteriser (1000 and 1100) by at most 22; RAM and sound are the same at 120 points of each.
- What is still drawn by registers, on every stage of a normal fight (the last 200 pictures of 1,200 frames, one pair of fighters): the screen's clear, ten black sprites of 64 by 448, and the shadows'
  silhouettes, which are native shapes with the registers' state. Nothing comes from VU1. Other fighters, moves and modes may still show something that falls back.
- All 45 playable character files (23 demo fights, the computer on both sides, `view --kind 1 --files a,b`, ten pictures each from frame 500 to 1400): at most 281 pixels differ by more than 24, but for 882 in one
  picture on the street, where two surfaces lie in one place (**inferred** from looking at it) and the packets' picture is the streaked one. By registers: only pieces of the beach with no material in the scene's first picture.
- Every kind of game (0, 2 to 9; made-up buttons, frames 250 to 1500): at most 125 pixels. One start of each: Tekken Force's first area only. By registers: 1,202 pieces in Practice (prim 0x25C, tex0 0x20076D059940BB60 and
  neighbours).
- The game's RAM without the list's room and the sound: the same at 140 points of each of these 32 games.
- Found by these and mended: the floor's copy that takes a fighter's shadow kept the corners' own depth shift (-40), which the VU1 program leaves out, so the shadow sank into the floor from some camera places.
- Not checked: the later areas of Tekken Force, the endings, speed.
