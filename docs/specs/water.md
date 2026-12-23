# Beach stage: the "sea band", the floor layers and their animation (J5)

Status (2026-12-08): **the band is not a water mesh.** The question was what draws the wet-sand strip, the
white foam line and the sea between the dry sand and the horizon in `saves/ko_match1` (rows ~170–255 of the
448-line frame). The answer, from a full replay of that frame's VIF1 DMA chain:

- That band is a **backdrop wall** made of four flat textured panels: MAPTK4 `0xd410c0` instances 191 and 192.
- Its light top edge (the "foam line" / "railing") is a 2–4 px cap strip of the same instance 191.
- `t4r_fightshot` lost it because its depth normaliser (`--far`, default 20000) clips anything farther away,
  and the wall is about 22,000 units deep.
- The only per-frame geometry in the stage is the **floor**:
  - large flat polygons from the containers, clipped on the EE against the wide view volume;
  - drawn as stacked layers whose UVs scroll every tick;
  - plus one view-clipped ground polygon drawn with the projective-texture program `0x37D`.
- There is no generated wave mesh, and no VU1 program deforms geometry.

Each statement is marked **verified** (with the command), **inferred** or **unknown**. No microcode or EE
disassembly here. Scratch probes are in `build/water_*.py` (gitignored); §6 has the commands.

Related: [stage_vertex_pipeline.md](stage_vertex_pipeline.md) (programs, the transform block, `q0x0F` UV
scroll), [../formats/stage_geometry.md](../formats/stage_geometry.md) (the MAPTK4 instance and batch layout),
[camera.md](camera.md) §3 (the view-volume block and its planes).

## 1. Method: replay the frame (verified)

- **Chain start:** the frame's VIF1 chain starts at tag `0x1000A0` in `ko_match1`'s EE RAM and has 1,546 tags.
  - Found by a brute-force search for the earliest tag whose walk reaches the first per-instance packet
    (`CNT` qwc 0x17 with `FLUSH; MSCAL 0x2B`).
  - The save's `D1_TADR` (`eeHwRegs+0x9030` = `0x1243A0`) points at a small unrelated chain, so it cannot be
    used as the start.
- **Replay:** the chain goes through `tools/vu/vu1.py` (VIF1 + VU1) with the save's micro memory, data memory
  and VU1 registers (`PCSX2 Internal Structures.dat`+0x3CA0, the same offset as before).
- **Source tags:** every XGKICKed strip is tagged with the DMA tag and the source address of the `MSCAL` that
  produced it.

Kicks per program: 0x654 ×2146 (characters), 0x37B ×573, 0x3ED ×274, 0x295 ×211, 0x456 ×199, 0x37D ×2.
No 0x3B9 or 0x780 kick in this frame.

**Check against the screenshot (verified):**
- Flat vertex-colour rasterisation of the GS output (`build/water_replay.png`) reproduces the screenshot's
  layout: palm trunk, fighters, the wall band, the floor.
- Wall rows at screen column 560 (`build/water_shotcol.py`, edge = colour step > 30):

  | Source | Top row | Bottom row |
  | --- | --- | --- |
  | replay | 173 | 254 |
  | screenshot (480 lines × 448/480) | 173.6 | 254.8 |
  | `t4r_fightshot --far 200000` | 172 | 255 |

**Who draws where (verified, `build/water_raster.py` row ownership):**

| Screen rows | Drawn by |
| --- | --- |
| < 165 | container A/B scenery and sky (0x295) |
| 165–255 | the wall, §2 |
| 255–448 | the floor layers (§3, §4) and the characters |

## 2. The backdrop wall (verified)

| Item | Value |
| --- | --- |
| Instance 191 of `0xd410c0` | model `0xd97af0`, flags 0x102, no parent |
| Instance 191 world matrix | diag-ish (12.961, 2.104, 12.961) with a ±0.123 xz shear; translation (−2434.4, 1891.4, −32500) |
| Instance 192 | model `0xd98090`, flags 0x102; scale (12.962, 1.5, 12.962); translation (17841.6, 1400, −32500) |
| Batches drawn | `0xd97b20` (panel), `0xd97c40` + `0xd97e80` (the 2–4 px cap = the light top edge), `0xd98300` (inst 192 panel) |
| Program | 0x295 for all; PRIM 0x5C (strip, Gouraud, textured, alpha blend); header `q0.w` = 0 (not background), `q3.w` = 1 (vertex colour used) |
| Vertex colour | (56, 62, 79, 128) on every vertex: a dark blue-grey tint of the texture |
| Model-space panel | x 391..782, y ±714.7, z ≈ −3.7..−7.4. Scaled by the instance, about 5,000 wide and 3,000 tall, between world y ≈ 388 and 3394. |
| Depth | view-space depth ≈ 22,000 (GS Z 481..561) |

- **Matrix match:** the per-instance packets (`0x11C010` for inst 191, `0x11C1E0` for inst 192) carry, in
  their 21-qword VU1 block, exactly the container's resolved world matrix (`build/water_inst.py`,
  `build/water_owner.py`). Nothing transforms the wall at run time.
- **Instance 203** (model `0xd9b2e0`, flags 0x2, translation (0, −211.3, 0)) also draws two panels at the left
  edge (rows 178–244, x 8–56) with the same tint.
- **Why `t4r_fightshot` missed it:**
  - Verified: with the default `--far` (20000) the wall is absent; with `--far 200000` it appears at rows
    172–255 (`build/water_fs_far.png`).
  - Inferred mechanism: fightshot writes `depth = view z / far_clip`, and the GPU clips depth > 1.
  - Inferred: the earlier handoff note "fence band ~80 px below the screenshot's railing" compared
    fightshot's floor-level strips with this wall cap, which fightshot did not draw. The fix (a far value ≥ the scene depth, or reverse-Z)
    is for whoever owns `tools/t4r_fightshot/main.cpp`; that file was not touched here.

## 3. Floor polygons are clipped on the EE (verified)

Some per-instance packets carry **inline** batches (DMA `CNT` with the VIF data in the packet buffer
`0x106000..0x11F000`) instead of `REF`s to the model's stored batches. Each such packet still begins with a
1-qword `REF` to its model's VIF prologue (model + 0x20), which identifies the instance.

- **They are clipped copies.** Model `0xd71c80` (container B, instance 64) has one 6-vertex strip in the
  y = 0 plane, spanning x ±7854, z ±5245 around its instance origin (−4575.7, 400, −8293.0). The packet
  `0x10E030` replaces it with two inline batches:
  - a 6-vertex fan: the two original far vertices plus four new vertices;
  - a 3-vertex strip.

  The new vertices' `(s, t, zbias)` are interpolated linearly along the cut edges: `s` goes 0.013, 0.033,
  0.045, …, `t` and `zbias` (−25) stay constant (`build/water_clipcmp.py build/ko1/eeMemory.bin d71c80 10e030`).
- **Clip planes = the wide plane set at `0x2C66A0+0x190..+0x1C0`** (camera.md §3, the "second, wider plane
  pair set"). Every new vertex lies on one of those planes, within 1–6 units at distances of thousands; the
  corner vertex lies on two (`build/water_planes.py`). The narrow screen planes (+0x150..+0x180) are not used.
  The residual is consistent with the view block being one camera update newer than the drawn packet
  (**inferred**).
- **Output primitives:** clipped polygons are emitted as a fan (PRIM 0x5D) plus strips (0x5C), and keep the
  source batch's header and `MSCAL` (0x295 / 0x456 / 0x3ED).
- **Which instances (inferred):** clipping only happened on instances with flag bit **0x2**:
  - 0x2: 9 clipped, 15 not;
  - 0x402: 5 clipped, 11 not;
  - 0x602: 16 clipped, 8 not;
  - none of the 0x0 / 0x102 / 0xA00 / 0x800 instances.

  The one exception is instance 348 (flags 0x290, 216 inline batches, translation (−3764.1, 415, −25551.2)),
  **unknown**. Inferred rule: bit 0x2 allows the EE clip, and a batch is clipped when it crosses a wide plane.
- **Who clips: unknown.** The packet builder `fn 0x001808E8` calls `0x0018D1D8` (→ `0x0018CEB8`),
  `0x0018D440` and `0x0018D510`. The clipper is probably among them (**inferred**, not read).
- **Projective ground pass (verified):**
  - The packet at `0x11E4B0` (instance 181 of `0xd410c0`) draws, with program **0x37D**, one 5-vertex fan at
    world y = 400. Its corners are (15532.9, −32500), (−44611.9, −32500), (−2789.5, −11111.5),
    (−1008.5, −10845.5) and (6356.3, −12157.4) in (x, z).
  - That is the ground plane clipped to the wide view volume and to the wall's z = −32500, with world-space
    positions in the packet.
  - Program 0x37D textures it projectively (stage_vertex_pipeline.md §2.4), colour 128, alpha blend.
    **Inferred:** the fighters' ground shadow layer.
  - Note: this packet holds floor-level world vec3s in RAM (at `0x11E550`). That corrects the handoff note
    "no floor-level vec3 runs anywhere in RAM".

## 4. Floor layers and their animation

### 4.1 Layer layout (verified from the replayed chain, `build/water_proto.py`)

Container B instances 63..121 are the floor's layers, all at world y = 400. Each layer is one flat model
repeated on **three tiles**: instance origins at z ≈ −8293 (near), −18989 (middle) and −29272 (far), each tile
about 15,700 × 10,500. The layers are drawn in this order over the same area. "GS Z" is the window depth for
the near-tile batch.

| Instances (near/mid/far tile) | Flags | Program | Vertex colour | UV speed (s, t) per tick | GS Z of the near tile |
| --- | --- | --- | --- | --- | --- |
| 64/65/66 | 0x402 | 0x456 | (0,0,0,128) | (≈0, 1/8192) | 3554.. |
| 69/70/71 | 0x2 | 0x295 | (128,128,128,128) | none | 3554.. |
| 74/75/76 | 0x402 | 0x456 | (0,0,0,128) | (≈0, 1/8192) | 3559.. |
| 79/80/81 | 0x2 | 0x3ED (reflective) | (51,51,51,128) | none | 3559.. |
| 84–86, 94–96, 104–106, 114–116 | 0x602 | 0x456 | (0,0,0,128) | (≈0, 1/8192) | |
| 89–91 | 0x602 | 0x456 | (38,38,38,128) | (−0.000634, 3/8192) | |
| 99–101 | 0x602 | 0x456 | (38,38,38,128) | (−0.000423, 2/8192) | |
| 109–111, 119–121 | 0x602 | 0x456 | (38,38,38,128) | own speeds (scroll values differ per group) | |

- The instances come in groups of five consecutive indices with identical scroll state; only three per group
  were drawn in this frame. Instance origins step slightly between layer groups (x −4575.7, −2742.3, −2744.5,
  −2864.5 on the near tile), so the layers are offset copies rather than one stack.
- The vertex `zbias` is −25 for these batches. Layers sharing an origin differ by +5 in GS Z (64→74, 69→79,
  84→94), so later layers win ZTST GEQUAL over earlier ones. **Inferred:** the +5 comes from the layer's own
  `zbias`; not checked per batch.
- The 0x602 instances have record +0x5C/+0x60 = (25000, 30000); the 0x402 and 0x2 ones have 0.
  **Inferred:** fade or LOD distances for bit 0x200. **Unknown:** how they are used.

### 4.2 The animation is the UV scroll (verified)

The only per-frame change to these layers is the UV scroll that `MSCAL 0x456` adds to every vertex's ST
(stage_vertex_pipeline.md §2.4: `ST += q0x0F.xy`, with `q0x0F.xy` = node + 0x78 / + 0x7C).

**Render node** (the "ctx" of stage_vertex_pipeline.md §1; one per instance, stride 0xC0, e.g. `0x12C9AC0`,
`0x12CAD80`; verified by pointer and value match):

| Node offset | Content |
| --- | --- |
| +0x30 | the instance's world translation (= instance record row 3) |
| +0x40 | (+0x30) · View (the view block at `0x2C66A0`) |
| +0x50 / +0x60 | a second point and its view-space copy |
| +0x70 .x | the instance record +0x0C radius (e.g. 7875.94) |
| +0x74 | 1.0 on the 0x402 node checked (`0x12C9AC0`), 0.0 on the 0x602 one (`0x12CAD80`). stage_vertex_pipeline.md §1.1 calls it the alpha scale, but the 0x602 layers still kick alpha 128: **unknown**. |
| +0x78, +0x7C | UV scroll s, t |
| +0x84 | pointer to the instance record (flags at +0x50) |
| +0x8C | the next node |
| +0x98 | the model |
| +0xA4..+0xA6 | byte flags |

The ±15-unit mismatch between +0x40 and the recomputed product is the one-update view lag (**inferred**).

**Update rule** (verified by reading `fn 0x00181108`; its callers are the walker `fn 0x00181E08` and
`fn 0x00182128`):
1. If the instance flags have bit **0x400**, node +0xA6 ≠ 0, node +0x98 (model) ≠ 0 and node +0xA5 equals the
   pass argument:
   - `s += rec+0x94 · dt`, then `t += rec+0x98 · dt`, where `dt` = the float at `0x2C6884` (view block
     +0x1E4; 1.0 in `ko_match1`);
   - then wrap: if `s < 0`, `s += 1`; if `t < 0`, `t += 1`; if `s > 1`, `s −= 1`; if `t > 1`, `t −= 1`.
2. The same function then transforms node +0x30 and +0x50 by the view matrix into +0x40 and +0x60, and culls
   with radius +0x70.x against the near value at view block +0x1D0 and the plane sets (the visibility test of
   [view_probe.md](view_probe.md)).

So the speeds are the instance record's +0x94 / +0x98. stage_geometry.md §1.2 had +0x94 as "0 or 0xba800000"
on rec 998; on the beach they are, for example:
- `0x2CBBBD2E`, `0x39000000` = (5.3e−12, 1/8192);
- `0xBA2646E1`, `0x39C00000` = (−0.000634, 3/8192).

**Cross-save check (verified, `build/water_proto.py` + the node dump in §6):** the five match-1 saves are
round-1 transition, round-2 transition, `ko_match1`, replay and you-win. The `t·8192` values of the 1/8192
layer are 375, 1773, 2703, 2912 and 3030.79:
- the first four are integers, i.e. whole ticks at `dt = 1`;
- the last (the you-win screen) is fractional: `dt` was not 1 for some ticks there (**inferred**: slow motion).

The other groups advance consistently with their own speeds, wrapping in [0, 1).

## 5. What was ruled out (verified)

- **No runtime-generated or deformed mesh:** every one of the 3,405 kicked strips comes from one of:
  - a MAPTK4 batch (`0xcef9f0`: 174, `0xd410c0`: 378);
  - a character (0x654 / 0x37B at `0x7xxxxx..0xAxxxxx`);
  - an inline batch in the packet buffer (134).

  Every inline batch is either a clipped copy of its instance's stored polygon (§3) or the 0x37D ground fan.
  Nothing comes from MHO or UNDNEW (`build/water_classify.py`).
- **The layer matrices are static:** the packet W equals the container's resolved world matrix for every floor
  layer (§4.1 table, `build/water_proto.py`). Only the UV scroll changes.
- **Not checked here:** whether the RAM copy of the container differs from the disc copy for the beach stage
  record (its DATA.BIN record number is **unknown**).

## 6. Reproducing

```sh
# Extract the save (host python3, zipfile only)
python3 -I -c "import zipfile; z=zipfile.ZipFile('saves/ko_match1'); [open('build/ko1/'+n,'wb').write(z.read(n)) for n in ('eeMemory.bin','vu1Memory.bin','vu1MicroMem.bin','eeHwRegs.bin','PCSX2 Internal Structures.dat','Screenshot.png')]"
# Find the chain start, replay it with sources, rasterise and attribute rows
docker/dev.sh python3 -I build/water_findchain.py build/ko1/eeMemory.bin 106270 0f0000 106270
docker/dev.sh python3 -I build/water_replay.py build/ko1/eeMemory.bin build/ko1/vu1MicroMem.bin \
  build/ko1/vu1Memory.bin 1000a0 "build/ko1/PCSX2 Internal Structures.dat:3ca0" build/water_kicks.pkl
docker/dev.sh python3 -I build/water_raster.py build/water_kicks.pkl build/water_replay.png build/water_idm.pkl
docker/dev.sh python3 -I build/water_classify.py
# Wall instances, clipped floor batches, clip planes, layer table + node scroll
docker/dev.sh python3 -I build/water_owner.py build/ko1/eeMemory.bin d410c0 d97b20,d98300,d97e80,d9b8b0
docker/dev.sh python3 -I build/water_clipcmp.py build/ko1/eeMemory.bin d71c80 10e030
docker/dev.sh python3 -I build/water_planes.py -4575.685,400,-8292.963 -829.4,-4156.4 1759.9,-2832.2
docker/dev.sh python3 -I build/water_proto.py build/ko1/eeMemory.bin
# fightshot with the far plane past the wall
docker/dev.sh env VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json SDL_VIDEODRIVER=offscreen \
  ./build/dev/t4r_fightshot build/ko1/eeMemory.bin build/water_fs_far.png --slot 0 \
  --stage 0xcef9f0 --stage 0xd410c0 --nofog --far 200000
```

## 7. Open

- The masks (64 x 64, one row a moment of the wave, the scroll moves 1/8 row a tick) are what the shoreline's shape comes from; the captures' screenshots
  don't show it right ([gs_core.md](gs_core.md) §5).

- The EE clipper's address and exact rule (§3): which flag bit, a per-batch sphere test against the wide
  planes, and the vertex order of the fan/strip split.
- Instance 348 (flags 0x290, 216 inline batches): what it is.
- Instance record +0x5C/+0x60 (25000/30000) on the 0x602 layers; node +0x50 (the second point) and +0x74.
- How fightshot should draw the layers: the order, the alpha blend (`ALPHA` register per batch) and the scroll
  (`--far` must also cover ≈ 45,000 for the far tile).

## 8. Blend state and per-frame updates of the floor layers (2026-12-08, later)

This follows a stage-agent update. The ground "mosaic" that renders dark in `t4r_fightshot --tex` is these
floor layers. fightshot's instance indices are merged across both containers (container A has 83 instances),
so:
- **fightshot inst 169 = container B inst 86**, the mid tile of a mask layer, verified with
  `t4r_fightshot … --only 169`;
- **fightshot inst 130 = B:47.**

### 8.1 Draw order and GS state (verified)

Method: the replay now also records the A+D register writes kicked by VU1 (`build/water_replay.py` →
`build/water_kicks2.pkl`, listed in chain order by `build/water_order.py order 100000 130000`).

TEST values used:
- `0x51809` = ATE on, ATST EQUAL (bits 1–3 = 4; this line first said GEQUAL, corrected in gs_blend.md §3), AREF 0x80, AFAIL FB_ONLY, ZTE on, ZTST GEQUAL;
- `0x51801` = the same with **ATST NEVER**.

| Order | Instances | Program | TBP0 (PSM) / CBP | Vertex RGBA | ALPHA | TEST | Role (inferred from the equations) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | A:11 | 0x295, background (Z=0) | 0x2360 (T4) | sand tones, a 128 | `(Cs−Cd)·As+Cd` | 0x51809 | dry sand far plane |
| 2 | A:73 | 0x456 | 0x23E0 | 128 | `(Cd−0)·As+0` | 0x51809 | darkens the destination by As |
| 3 | B:64–66 | 0x456 | 0x2FC7 (T8) / 0x381D | **(0,0,0,128)** | `(Cs−0)·As+Cd` | **0x51801** | **mask writer** |
| 4 | B:69–71 | 0x295 | 0x2B47 (T4) / 0x374B | 128 | `(Cs−Cd)·Ad+Cd` | 0x51809 | wet-sand texture, lerped by the mask |
| 5 | B:74–76 | 0x456 | 0x2FC7 / 0x381D | (0,0,0,128) | `(Cs−0)·As+Cd` | 0x51801 | mask writer |
| 6 | B:79–81 | 0x3ED | 0x2EC7 (T8) / 0x37E9 | 51 | `(Cs−0)·Ad+Cd` | 0x51809 | sky reflection, added through the mask |
| 7, 9, 11, 13 | B:84–86, 94–96 (0x3007); 104–106, 114–116 (0x3047) | 0x456 | T8 / 0x381D | (0,0,0,128) | `(Cs−0)·As+Cd` | 0x51801 | mask writer |
| 8, 10, 12, 14 | B:89–91, 99–101, 109–111, 119–121 | 0x456 | 0x28C7 (T4) / 0x3747 | 38 | `(Cs−0)·Ad+Cd` | 0x51809 | foam, added through the mask |
| last | B:181 (`0x11D8B0`, `0x11E4C0`) | 0x37D | 0x3B60 (CT16) | 128 | `(0−Cd)·As+Cd` | 0x7100D | the projected ground layer (§3) |

**The mechanism (verified):**
- With ATST NEVER and AFAIL FB_ONLY, every pixel of a mask writer fails the alpha test and is written to the
  frame buffer only (no Z).
- Its blend adds `Cs = texel·(0,0,0)/128 = 0`, so the RGB stays as it was.
- The GS writes the source alpha `As = texel α · 128/128` into the frame buffer's alpha.
- The next layer then blends with `Ad`. So each mask (a scrolling alpha texture) gates where the following
  wet-sand, reflection or foam layer shows.
- The mask CLUT 0x381D is a pure ramp: entry *i* = (i, i, i, i), alpha 0..128 (CLUT upload at `0xCEF580`).
  The colour layers' CLUTs (0x374B, 0x3747, 0x37E9) all have alpha 128.

**Not checked:** `FRAME_1.FBMSK`, which must leave alpha writable for this to work (**inferred**); `FBA_1` and
`PABE` (no writes in the VU1 path this frame); `TEXA` (not used by T8/T4 with a CT32 CLUT).

### 8.2 What changes per frame (verified)

- **Only the UV scroll** (§4.2). The batch headers (TEX0, CLAMP, ALPHA, TEST, PRIM) and the vertex colours of
  B:47, 64, 69, 74, 79, 84, 89 and 99 are byte-identical in the round-1-transition, `ko_match1` and you-win
  saves (`build/water_hdr.py`, `build/water_vcol.py`).
- **No VU1 program updates them:** 0x3B9 and 0x780 are not called in this frame. 0x312 runs 3 times and 0x37B
  77 times, and both draw only from character data (sources `0x8Axxxx` / `0xA4xxxx`;
  `build/water_order.py prog 318,37b`).
- **No texture re-upload:**
  - All 1,500+ GS image transfers in the frame's VIF1 chain (DIRECT/DIRECTHL, `build/water_direct.py`) target
    DBP ≥ 0x3B60 (characters, the streaming slot, HUD). None hits the stage range 0x2360..0x3B5F.
  - The end-of-frame GIF channel chain (`D2_TADR` 0x180010) holds only a 17-qword register packet at
    `0x31E740`.
- **The layer textures are resident stage uploads** in EE RAM (`build/water_upl2.py`):

  | Packet | Format | Blocks | Holds |
  | --- | --- | --- | --- |
  | `0xBFE7E0` | PSMT4 256×1952 | 0x28C7..0x2C97 | 0x28C7, 0x2B47 and 0x2C07 |
  | `0xC3B840` | PSMT8 256×2024 | 0x2CC7..0x34AF | 0x2EC7, 0x2FC7, 0x3007 and 0x3047 |

  CLUTs are at `0xCE2100` (0x3747), `0xCE2380` (0x374B), `0xCE3640` (0x3769), `0xCEBCA0` (0x37E9) and
  `0xCEF580` (0x381D).
  - A prebuilt path-2 upload (a REF plus DIRECTHL 0xF120 → `0xBFE7D0`) hangs off a texture descriptor at
    `0x12DC1F0`; it is not called in this frame.
  - **Inferred:** these are uploaded at stage load. If the save's VRAM differs there, the likely cause is the
    PCSX2 hardware renderer, not the game.
- **So the "re-uploaded every frame" reading is not supported.** fightshot's dark tiles are what MODULATE
  gives for vertex colour (0,0,0); those layers never contribute colour, only destination alpha.

### 8.3 Consequences for the renderer

To reproduce the shore look, draw the floor layers in chain order with an alpha channel in the colour target:
1. mask writers: write `As` to the destination alpha only, leave RGB unchanged, no depth write;
2. colour layers: blend `Cs·Ad (+ Cd or lerp)` as in the table, with the §4.2 scroll applied to ST.

Textures come from the resident packets above, not from the frame's upload list.
