# What a painter may rely on

What the core promises whoever draws (`core/gs/draw.h`, `gs::Painter`), as the Vita renderer needs it. From its agent, 2026-12-24, passed on by Angelo; not checked against the renderer's code here.
The core's drawing, stages first, is worked on in `speed/core` from that day (Angelo). **Changes come one at a time, and the old way stays until the Vita side has switched.**

## Calls

| | What must stay true |
| --- | --- |
| `paint` | Gets all that is no mesh: 2D, text, effects, film pictures, parts cut near the eye. |
| `takes` | Asked right before `mesh`, for the same mesh, which uses its answer. Null: "any mesh at all?". On a no the core draws the mesh itself. |
| `mesh` | The triangles are not clipped, and those turned away are still there. |
| `shades` | Yes to thrown shadows, parts that only mirror, and looks 0, 1, 2, 3 and 7 with light 0 or 2. The core places the rest. |
| `silhouettes` | The Vita draws the shadow's outlines itself. |
| `blocks` | Textures in blocks go only to a painter that says yes; their memory is never freed. |
| `later`, `direct` | The picture is recorded and played on another thread, up to a frame late: all it points to lives that long, the game's RAM included. |
| `strip` | A fallback; no stage used it on 2026-12-24. |

## Data

- `MeshCorner`, `MeshHold` and `MeshPair` go to the chip byte for byte: sizes and order are fixed. `MeshCorner::spare` is the renderer's, for normals.
- The ids of meshes and textures are never used again, and what they name never changes. `MeshPlace::id` differs for every instance.
- The parts of one batch of a fighter follow each other, the first first.
- `MeshPlace::clip` gives the PS2's screen coordinates times w, the same bits for every layer of a model: the renderer tells layers by it.
- A layer on the same surface keeps the first corner and the count of triangles: so the flicker's cure knows it.
- `DrawState::noted` is the renderer's.
- Since 2026-12-24 `MeshPlace::lit`'s `world`, `view`, `lamps` and `lights` are filled only when the mesh has shades, and `MeshSkin::bone` only up to `Mesh::bones`: what is after that is anything. (`recorder.cpp` reads no more than
  that, read in its source.) Meshes and textures not drawn for half a minute go, and come back with new ids.

## Order, depth, fog, buffers

- Draws come in the game's order; nobody sorts after.
- Lit or mirroring parts that are cut near the eye stay with the core (`cut_before_shade`).
- The clip area is in the PS2's pixels, edges included, with `narrow` and `aside` for a wide screen.
- Depth: larger is nearer; `ztst`, `zwrite`, `zmax` are read, and `ztst` 3 means a thrown shadow. Fog: 0 to 255, `fog` and `fog_by_w`, its colour in `DrawState`. Blending and the alpha test are the PS2's, 128 for one.
- Buffers go by their page, `Canvas::kScreen` too; textures made of one use `drawn`, `page` and `copy`.

## A helper thread (new, 2026-12-24)

`Platform::helper()` gives a `Reader` (one job at a time on a thread of its own). With one, the stage's own objects are tested and placed there while the game's thread prepares the rest; `draw_frame` waits for it before it returns.
Null, as it is unless a port says otherwise: all as before, on the game's thread. In a fight there is a second job, earlier in the frame: the fighters' cloth, from the motion step in `Game::step` to the end of `draw_frame` in `Game::draw` (`fight/rig_frame.h`). So a helper may be at work
between the two: whoever looks at the memory there takes it from `Game::ram()`, which waits. `Platform::second_helper()` gives another one, for a core of its own: with it the stage's objects need not wait for the cloth. One helper does both, one after the other. Each job
sets its thread's float mode and puts it back, and none goes on into the next `Game::step`.
The game never waits for a job the helper has not begun: it does the work itself (`platform/side.h`), so a helper below another thread of its core costs next to nothing when that one is busy. It does wait for a part the helper is in the middle of, so the helper
should not be held up for long once it runs. `start` may be called with a job whose work is already done; `done()` must answer without waiting. The painter sees the same calls in the same
order either way. `ports/common/threads.h` has one for the C++ library's threads (`OneThread`).

Used besides: `Platform` with `reader()`; `Game::frame`, `film`, `sound`, `spent`; `BackdropVideo::know` and `last`; `waves_beforehand`; `Disc`, `ByteSource`; the `T4R_PROBES` timers.

## Solid parts of blended models (`Painter::solids`, 2026-12-26)

A painter that answers yes to `solids()` gets a stage's models with the triangles taken out that hide all behind them (`core/gs/solid.h`): every texel they can touch and every corner has the whole alpha, and the material is
"this over what is there". They come first, as a draw without blend or test, and the rest of the part after them as before. A model that fades comes as it was. `DrawState::layer` marks such a draw. **It has to be treated as a
blended one wherever the painter tells two surfaces of nearly the same depth apart** (the Vita's recorder: `d.abe || d.layer` in the three places of its depth step); without that, stage 9's lamps shine through the plates on its floor.
The default is no: nothing changes for a painter that does not ask.

## Fighters in few meshes (`Painter::joins`, 2026-12-27)

A fighter's thirty batches come as some ten meshes, their parts of one look as one part (`core/gs/join.h`): the same corners and triangles, still at most 20 bones a mesh, so a painter has nothing to change. The parts of one mesh follow each other, the first first, as those of a
A person of the crowd (`Mesh::pairs` 1) that shows whole comes with its parts of one look as one, too, the solid ones without a blend (`DrawState::layer`) if the painter says yes to `solids()`.
batch did. The order is another one: what hides all behind it first, then what lies on the very same triangles (a shine, a second solid layer), then the rest in the game's order. `joins()` answering no brings the batches back.

A stage's model that shows whole and is not turned comes with its parts of one look joined too (`join_parts`), where no view can show which was drawn first (but for single pixels at seams in the far background): it is another mesh with another id, the same corners, and fewer parts. The Vita's recorder steps the depth by how many blended
layers a model had so far; with fewer of them, edges where two far surfaces are nearly as deep move by two or three pixels.

A painter that answers yes to `joins()` and `leaves_out()` also gets neighbouring models of a stage as one mesh (`core/gs/runs.h`). **Of such a mesh each frame draws another stretch**: same id, same corners and order, same place of the part in `Mesh::parts`, but another `first` and `count`. So go by the part you are given, and keep nothing that
Such a mesh may have parts with a shade (`MeshPart::shade`), the gloss on some of its models. They come after the solid parts they lie on, and `MeshPlace::lit` is the row's own then: its matrices go with the mesh's places and normals.

hangs on a part's `first` or `count` from when the mesh came. A mesh that grows comes anew with a new id, one in four frames at the most.

A painter that answers yes to `sheets()` (the default) also gets parts of one model that differ only in their texture as one part, theirs on one texture (`core/gs/sheet.h`). To it that is a texture like any other: 8 bits a texel, up to 256 by 256, both sides powers of two, clamped. `prepare()` tells of the sheet in place of the textures on it.

With `rows()` (the default is yes) some of these meshes are made on the VS screen, of a stage's neighbours of different looks, see-through ones too. They come the same way, and here too a part can have nothing to draw in a frame (then it does not come at all). Their looks are among those told before the fight. Answering no leaves only the ones learned in the fight.

A painter that also answers yes to `packs()` (the default is no) gets such textures in full colour where 256 colours are too few. Then `Texture::idx` and `rgba` are empty, the palette is null, and `Texture::packed` has BC3 (DXT5) blocks:

- rows of blocks from the top left, two words a block, not swizzled; `levels` of them one after another, each half as wide and high, down to a short side of 8;
- the alphas are the GS's, 128 is one, as in every other texture; `low` and `high` are the least and the most, for a painter that would look through the texels;
- `Texture::cut` is 1 where the textures on it are cut out, 0 where they are not (`Texture::cut_out`), -1 where they differ or it is no such texture: count. On a sheet that is better than counting its texels, for some of it is empty. It is set on sheets of 256 colours too.

## Parts beside the picture (`Painter::leaves_out`, 2026-12-28)

A painter that answers yes to `leaves_out()` does not get the parts of a stage's models that lie wholly beside the picture or behind the eye (`PartSight`, `core/gs/mesh.h`). The default is no: all of them come, as before. Fighters, silhouettes and
meshes of one frame always come.

Such a part has no pixel, but a painter that counts the layers of a place to lift them apart has to count it all the same, or what comes after lies at another depth. `left_out()` tells those that count, blended or solid of a blended model and
leaving a depth, in their place in the order, with the `DrawState`, mesh, part and `MeshPlace` that `mesh()` would have had. Nothing is to be drawn. Whatever else goes by the number or order of the draws (a budget a frame, an index) changes too.

## Asked for

To go: (1) `strip` and its packet data; (2) `MeshPart::head` and `prim`, `Mesh::calls`, `last_pc`, `base`, `offset`; (3) `DrawState`'s `date`, `datm`, `pabe`, `fba`, `colclamp`, which the Vita never reads.

To change:

1. One call for `takes` and `mesh`.
2. A layer's number from the core for each part (guessed now, which made the flicker).
3. Kinds of draw by name: solid, cut out, seen through, thrown shadow, sky, fog.
4. Buffers by name: screen, shadow, blur.
5. Plain camera and model matrices, depth from 0 to 1.
6. One fixed material for a part, the alpha test only where it changes the picture.
7. Copies in place of pointers into the game's RAM.

Why it matters, by the same agent's counts: stage 6 draws each pixel 15.5 times, 12.6 of them seen through, 0.36 with an alpha test (fog layers marked as a group could be cheaper); stage 3 has 6.15 draws a pixel with an alpha test.

## A fight's textures beforehand

While the VS screen is up, the core makes the coming fight's meshes and materials, on a helper if the port has one and else for some 4 ms a picture, and calls `Painter::prepare(tex, pal)` once for each new material that has a texture, eight a picture at the most. They are the objects that `DrawState::tex` and `pal` hold later. The default
does nothing. The call comes on the thread that plays the picture (`gs::Later` keeps it in its place among the picture's steps), and a painter behind another queue has to pass it on. What was told may never be drawn, and what was not told may still come: the flat things (the panels, the
effects, the screen's images), the cloth's texture, moving textures' later images, and all that is left if the fight's first picture comes too soon (the VS screen waits for it, up to 600 pictures: `fight::vs_held`).
