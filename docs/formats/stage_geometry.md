# Stage geometry: how a stage mesh is assembled (J3)

Status: **verified on rec 998** (2026-12-03), the stage loaded in `build/pcsx2_dump/fight4.p2s`. Each fact is
marked **verified** (with how), **inferred** or **unknown**. All offsets are from the start of the named
container. The container headers and the record map are in [stage.md](stage.md). This file covers what is
inside the containers.

**Headline: there are two separate geometries.**

| Container | What it is | Primitive |
|---|---|---|
| `MAPTK4` | **Render mesh**: 780 instances that point at 743 VIF/GIF models. 15,072 triangle-strip batches carry vertex colour, UV, normal and position. | GS triangle strips, drawn through VU1 |
| `MHO` | **Collision**: a 20×20 cell grid over 400 floor quads and 59 wall objects (74 quads), with per-cell object lists. It is never drawn. | Planes and quads |

This corrects two earlier readings in stage.md:

- "MHO = the stage's mesh geometry". MHO is not the render mesh. Its "vec4 arrays with `w=0` rows" are
  plane normals.
- "207 instances, then a second array". The MAPTK4 instance array is a single array of 780 records. The
  later records only look different because their matrices are rotated or scaled.

Worked example throughout: rec 998. MAPTK4 sits at rec+0x16d530 (size 0x336c10) and is loaded at EE
0xc84970. MHO sits at rec+0x4a4140 (size 0x1c950) and is loaded at EE 0xfbb580.

---

## 1. MAPTK4 render mesh

### 1.1 Loader patches (verified: byte diff of the disc image against the loaded EE copy)

Every 32-bit word of rec 998's MAPTK4 was compared with the copy in fight4's EE RAM. Every word that
differs falls into one of the classes below. None are left unclassified (scratch `build/sg/patches.py`).

| Count | Where | Change |
|---|---|---|
| 1 | +0x10 (first byte of the date) | 0 → 1 ("loaded" flag, the same as CHRTK4) |
| 2 | header +0x80, +0x84 | += container base |
| 768 | the instance → model table (§1.3) | += container base (the 12 zero entries stay 0) |
| 743 ×3 | each model: +0x00, +0x14, +0x18 | state 0 → 1; the two offsets += model address |
| 8,279 | each model's DMA tag list (§1.4), word 1 | += model address |
| 7,536 | each batch's MSCALF | `0x15000000` (MSCALF 0) → `0x14xxxxxx` (MSCAL *addr*) |
| 7,536 ×2 | each batch's TEX0_1 (§1.5, q3) | TBP0 += 0x2360 and CBP += 0x2360 for 7,448 batches. In 88 other batches TEX0 is rewritten whole. |
| 88 ×3 | the same 88 batches: ALPHA, CLAMP and TEST values | rewritten (they point at a run-time texture, §1.6) |
| 36 | instance +0x9c | 1 → an EE pointer outside the container (a run-time object, **unknown**) |

The MSCAL addresses chosen by the loader for rec 998 are 0x295 (6,921 batches), 0x3ed (262), 0x65 (229),
0x37d (88) and 0x456 (36). These are VU1 microprogram entry points. **Unknown**: the rule that picks one.
It does not follow from the PRIM value or from the batch-header flag words alone. The instance flags at +0x50
correlate partly (scratch `patches.py`).

**Rec 1014, the `ko_match1` beach (verified 2026-12-08, scratch `build/stagecmp.cpp`):** the same classes
appear, and nothing else — comparing the *parsed* containers (instances with resolved world matrices, all
strips: vertices, normals, UVs, colours, header flags) between rec 1014 and the `ko_match1` EE RAM copies at
`0xcef9f0`/`0xd410c0` (water.md), the only differences are the MSCAL stamps (disc 0 → RAM 0x295/0x456/0x3ED/
0x37D/0x780) and the texture bases. So the MAPTK4 payload itself is never rewritten: the loader stamps
programs and texture bases and adds the base pointers/state words.

The texture base is **per container**, not per stage: container A (`0xcef9f0`) got `TBP/CBP += 0x2360` (the
rec 998 value), container B (`0xd410c0`) got `+= 0x28c7`. Inferred: each container's texture block is
uploaded to its own VRAM region and the base is that region's start — which is exactly what the disc DBPs
plus the record's packet window already encode (§1.5), so a disc-driven renderer never needs the base: it
samples the packet window at the disc DBPs.

### 1.2 Instance records: +0x90, stride 0xa0, count = header +0x7c (0x30c = 780)

**Verified**: 780 consecutive records in rec 998. The array ends at +0x90 + 780×0xa0 = +0x1e810, which
is exactly where the first model starts.

| Off | Type | Meaning |
|---|---|---|
| +0x00 | f32×4 | a point and a radius. **Unknown**: it is not a bounding sphere of the instance's transformed model (only 44/768 fit). |
| +0x10 | f32×16 | local matrix, row-vector convention: `p' = [x y z 1] · M`. Rows 0–2 are the basis (w=0); row 3 is the translation (w=1). |
| +0x50 | u32 | flags (e.g. 0x100, 0x200, 0x288, 0x202, …). **Unknown**, but they correlate with the MSCAL program choice. |
| +0x54…+0x60 | f32 | per-instance parameters, **unknown** |
| +0x64…+0x84 | 0 | always 0 on the disc |
| +0x88 | u16 lo, u16 hi | **hi = parent instance index** (0xffff = none); lo is mostly 0xffff, with small ids on some instances (**unknown**) |
| +0x8c | u32 | 0 |
| +0x90 | u32 | 0xb400 in all 780 |
| +0x94 | u32 | 0 or 0xba800000 |
| +0x98 | u32 | 0x80000000 |
| +0x9c | u32 | 0xffffffff, or 1 (patched to a run-time pointer, §1.1) |

**Hierarchy (verified):**

- The world matrix is `M_world(i) = M_local(i) · M_world(parent(i))` (row vectors), applied recursively.
- A parent's index is always lower than its child's (158/158 links), so one forward pass over the array
  resolves every world matrix.
- Depth histogram: 0: 622, 1: 128, 2: 10, 3: 8, 4: 8, 5: 4.
- Instance 0 has an identity matrix, so "parent 0" and "no parent" give the same result in rec 998.
- 12 instances (744–747, 751, 755, 762–765, 769, 773) have no model. Most are parents of other instances,
  so they act as group or animation nodes (**inferred**).

### 1.3 Instance → model binding (verified)

Header +0x84 (relocated) points at a table of `header +0x7c` u32 entries. In rec 998 the table is at
+0x335fd0 with 780 entries.

- Entry *i* is the offset of instance *i*'s model, relocated to an address on load, or 0 for no model.
- There are 768 non-zero entries and 743 distinct models; 20 models are shared by 2–4 instances.
- The 12 zero entries are the model-less instances (§1.2). All 743 models parse with the layout below.

**Proof of the binding:**

1. Each batch stores a bounding sphere (§1.4), and these spheres are baked in world space.
2. Transform every batch's vertices with the instance's world matrix (§1.2).
3. Result: 743/768 instances land inside their own batch spheres.
4. The other 25 are all extra instances of shared models. Each of the 20 shared models has exactly one
   instance that fits its spheres.

So the bounds were baked for the first user of a model; later users reuse the same mesh with their own
matrix. Using the instance's own matrix instead of the chained world matrix fits only 621/768, which
confirms the parent chain (scratch `build/sg/bind4.py`).

### 1.4 Model layout (verified on all 743 parsable models)

```
+0x00  u32 state     0 on the disc, 1 once loaded
+0x04  u32 ?         unknown (not the batch count or the total QWC)
+0x08  u32 nbatch    number of batches (743/743)
+0x0c  u32 ?         unknown
+0x10  u32 ntag      number of DMA tags = nbatch + 1 (743/743)
+0x14  u32 tag_off   offset of the DMA tag list (relocated to an address)
+0x18  u32 bnd_off   offset of the bounds block (relocated)
+0x1c  u32 0
+0x20  VIF stream    a prologue, then nbatch batches, running to tag_off
tag_off: ntag DMA tags, 16 B each: {u32 0x30000000|QWC (id REF), u32 ADDR (offset → address), 0, 0}.
         Tag 0 covers the 1-QWC prologue and each further tag covers one batch.
         The QWCs sum to (tag_off − 0x20)/16 (743/743).
bnd_off: {u32 1, 0, 0, 0}, 16 zero bytes, then per batch {u32 3, 0, 0, 0} {f32 cx, cy, cz, r}
         (the batch's world-space bounding sphere, §1.3)
```

**VIF prologue (1 QWC):** `STCYCL 4/4`, `FLUSH`, `BASE 0x10`, `OFFSET 0x1f8`. These are VU1 double-buffer
settings.

**One batch (verified on 15,072/15,072 batches in rec 998, scratch `build/sg/models.py`):**

| VIF code | Unpacks to (VU1 qword) | Content |
|---|---|---|
| `STCYCL 4/4`, `UNPACK V4-32 ×6 @0` (FLG) | 0–5 | the GS state header (below) |
| `STCYCL CL=4 WL=1`, `UNPACK V4-8 ×n @6` | 6, 10, 14, … | per-vertex RGBA8 colour (0x80 = 1.0) |
| `STCYCL CL=4 WL=3`, `UNPACK V3-32 ×3n @7` | 7–9, 11–13, … | per vertex: (s, t, 0), (nx, ny, nz), (x, y, z) |
| `MSCALF 0` (on the disc) | | patched to `MSCAL addr` on load (§1.1) |

In other words, each vertex owns 4 VU qwords: colour, ST, normal, position.

- The colour count equals the vertex count, and the strip GIFtag's NLOOP equals *n* (15,072/15,072).
- *n* ranges from 3 to about 14 vertices. The common sizes are 4 (8,572 batches), 3 (1,844) and
  6 (1,228).
- ST values are normalised floats (0..1); the VU program presumably multiplies them by Q (**inferred**).
- Positions are in the model's local frame (§1.2).
- Normals are unit length and are used for lighting (**inferred**).

**The state header (6 qwords, GIF PACKED):**

| q | Content | Notes |
|---|---|---|
| 0 | GIFtag: NLOOP=1, NREG=4, REGS=`0xe68e` (A+D, CLAMP_1, TEX0_1, A+D in the order sent), w3 = 0 or 1 | w3 is in bits the GIF ignores; its use by VU1 is **unknown** |
| 1 | A+D **ALPHA_1** (0x42): 0x44 (Cs−Cd)·As+Cd in 6,844 batches; also 0x48 and 0x58 | w3 = 0, 1 or 0x20: a flag, **unknown** |
| 2 | **CLAMP_1** (packed): REGION_CLAMP in U and V with MIN/MAX | limits sampling to an atlas sub-rectangle |
| 3 | **TEX0_1** (packed) | relocated by the loader (§1.5) |
| 4 | A+D **TEST_1** (0x47): 0x51809 = alpha test GEQUAL 0x80 with FB_ONLY on fail, Z test GEQUAL (7,262 batches); also 0x51808 and 0x51801 | |
| 5 | GIFtag for the strip: NLOOP=*n*, EOP=1, PRE=1, **PRIM=0x5c** (TRISTRIP, Gouraud, textured, alpha blend; 7,245 batches) or **0x1c** (no blend; 291), NREG=3, REGS=`0x412` (ST, RGBAQ, XYZF2) | **one batch is one triangle strip** (verified from PRIM) |

So the decoded output of a batch is the GIF primitive the VU program emits: an *n*-vertex triangle strip
with per-vertex ST, RGBAQ and XYZF2. There is no index buffer. Batches are separate strips with no
degenerate links between them. The VU program does transform, lighting and perspective (**inferred**);
its exact maths is **unknown** and needs the microprograms, which this note does not cover.

### 1.5 Texture and CLUT binding (verified)

- TEX0_1 in the batch header is final apart from one rule. On the disc, TBP0 and CBP are relative to the
  stage's VRAM texture base. The loader adds **0x2360** (in 256-byte blocks) to both. This is the same
  `DBP` relocation as the character texture packets ([texture_packets.md](texture_packets.md)).
- Stage textures are uploaded as GIF texture packets to DBP 0x2360 and up.
- In rec 998, 7,448/7,448 relocated batches point inside a resident stage upload with the same PSM and
  DBW = TBW. Their CBP equals the DBP of a resident CT32 CLUT upload (scratch `build/sg/tex.py`, packets
  collected from the fight4 and attract EE dumps).
- The resident uploads are:

  | DBP | Format | DBW | Size |
  |---|---|---|---|
  | 0x2360 | PSMT4 | 4 | 256×2048 |
  | 0x2760 | PSMT4 | 2 | 128×1952 |
  | 0x2960 | PSMT4 | 2 | 128×656 |
  | 0x2a20 | PSMT8 | 8 | 512×1008 |
  | 0x3220 | PSMT4 | 4 | 256×256 |
  | 0x32a0 | PSMT8 | 8 | 512×896 |

- The texture coordinate is (s, t) from the vertex, scaled by TW and TH from TEX0, and limited by
  CLAMP_1's region.
- There are 149 distinct TEX0 values in rec 998. They are atlas pages; CLAMP picks the sub-rectangle.
- A reimplementation that keeps its own texture atlas can bind a batch's texture by `(TBP0 − 0x2360, CBP −
  0x2360)` on the disc, matched against the stage's texture-packet DBPs on the disc.

### 1.6 The 88 run-time-texture batches (verified, purpose inferred)

88 batches in 3 models have TEX0 rewritten to TBP0 0x3b60, PSMCT16, TBW 4, 256×512, CBP 0. Their ALPHA,
CLAMP and TEST values are rewritten too, and they use MSCAL 0x37d.

- 0x3b60 is the shared streaming / scratch slot (texture_packets.md).
- **Inferred**: these batches show a texture rendered at run time (a reflection, screen or similar
  effect). Their contents are **unknown**.


### 1.7 Texture slots and container slots (verified 2026-12-17)

A stage record holds a **texture block** and a **container block** with the same header:
`u32 3, {u32 offset, u32 size} × 3` (offsets from the block start; a slot of size 0 is empty). Container slot
*k* is a MAPTK4 container, and texture slot *k* holds the GIF texture packets (texture_packets.md) that
this container's batches sample.

| Record | Texture slots (size) | Container slots (size) |
|---|---|---|
| 994 (airport) | –, 0x11c5c0, – | –, 0x2ba4c0, – |
| 1002 | 0x11bd00, –, 0x2100 | 0x2c1c00, –, 0xa40 |
| 1010 | 0x2c920, 0x11a980, – | 0x5170, 0x2eff10, – |
| 1014 (beach) | 0x55a60, –, 0xf1200 | 0x516d0, –, 0xca2b0 |

The pairing is verified on 1014 and 994 by finding each packet's payload in the captures' EE RAM and
reading the DBP the game patched into its BITBLTBUF (scratch `pktbase.py`): beach texture slot 0 got base
0x2360 (13 packets) and slot 2 got 0x28c7 (88 packets), the bases of containers A and B (§1.1); the airport's
slot 1 got 0x2360 (114 packets). The two beach slots reuse the same disc DBPs, so loading both into one
window makes B's packets overwrite A's. A disc-driven renderer keeps one window per slot.

The background batches (sky, far scenery) sample their slot like any other batch. Drawn this way, the beach
and airport skies match the original (gs_blend.md §5).

### 1.7 Verification render

Procedure (scratch `build/sg/render2.py`):

1. Resolve the world matrices (§1.2).
2. Transform every model's strips for every instance: 37,535 triangles.
3. Draw them top-down (XZ) and from the side (XY), with the MHO wall quads overlaid in red.

The top view (`build/sg/map998w_near.png`) shows a coherent stage:

- a long rectangular hangar floor with lattice skylight panels;
- an aircraft in the middle and figures around it;
- a building block with columns to the west.

**Engine export (2026-12-03):** `core/disc/maptk4.{h,cpp}` parses this spec (instances with resolved
world matrices, deduplicated models, strips) and `t4tool model <iso> 998` writes a glTF with
POSITION/COLOR_0/TEXCOORD_0 — verified to reproduce exactly the numbers above (743 models, 780
instances, 37,535 triangles) and the same top-down shape from the exported file.

The MHO collision outline runs along the edges of the render footprint. The side view shows level floors
and vertical walls.

With the models drawn untransformed instead (`build/sg/map998_top.png`), most local-space models collapse
onto the origin into an unreadable star. That shows the instance transform is required.

**Note:** the collision walls are a simplified hull, not render edges. MHO wall vertices are 4.5k units
(median) from the nearest render vertex, but they follow the same outline. **Unknown**: whether +Y or −Y is
up (the collision floor is at y = −1588 with normal +Y).

---

## 2. MHO collision structure

### 2.1 Header (verified; loader adds base to the offsets)

Pairs of {count, offset} (rec 998):

| Field | Value | Section |
|---|---|---|
| +0x30, +0x34 | 0x11cd0, 460 | object array (§2.2) |
| +0x50 | 0x7f0 | grid (§2.4) |
| +0x54, +0x58 | 400, 0x33c0 | floor records (§2.3) |
| +0x64, +0x68 | 59, 0xfbc0 | wall records (§2.3) |
| +0x74, +0x78 | 400, 0x11690 | per-cell offsets into the grid (stride 0x1c) |
| +0x7c | 0x98 | the cell object lists (§2.4) |

On load the date's first byte goes 0 → 1, and the offsets above get the container base (EE 0xfbb580)
added (verified, fight4 EE dump).

### 2.2 Objects (0x60 each, 460 in rec 998)

| Off | Content |
|---|---|
| +0x00 | 3 basis rows (vec4, w=0) |
| +0x30 | translation (vec4, w=1) |
| +0x40 | u32 type, u32 offset of the type's record, u32 0xffff, u32 0 |
| +0x50 | u32 (a stale pointer on the disc), u32, u32 0xffffffff or a small id (0x72/0x73/0x79), u32 1 |

| Type | Objects | Meaning |
|---|---|---|
| 5 | obj 0 | the grid. Its matrix is a 45° Y rotation; its origin (−3598, −1588, 6224) is the grid centre. |
| 6 | objs 1–400 | floor records |
| 9 | objs 401–459 | wall records |

### 2.3 Records (verified)

**Floor record (0x80 bytes, 8 vec4 rows):**

- Rows 0–1 are plane A (normal w=0, point w=1). Rows 2–3 are plane B.
- Rows 4–7 are a 4-vertex triangle strip.
- Plane A fits triangle (r4, r5, r6) and plane B fits triangle (r5, r6, r7): 400/400.
- In rec 998 every floor is at y = −1588 with normal (0, 1, 0). The quads tile the 3000-unit diamond grid.

**Wall record:**

- A 16-byte header {u32 nquads, u32 −1, u32, u32}, then for each quad: 4 vertices (w=1) and a unit
  normal (w=0), 0x50 bytes per quad.
- Rec 998 has 74 quads across 59 objects. The normals are unit length and perpendicular to their quads
  (74/74).

### 2.4 Grid and cell lists (verified)

**Grid header** at +0x7f0: {u32 20, u32 20, f32 3000.0}, followed by 400 cells of 0x1c bytes. The cells are
zero on the disc; the game fills them at run time (**inferred**).

**Cell lists** at +0x98: 401 lists, each `{u16 count, u16 ids[count]}`, ending exactly at +0x7f0. The ids
are 1-based object indices (1..459).

**Cell index:**

1. Take the position in the grid's frame (obj 0's matrix): u along basis row 0, w along row 2.
2. Divide by 3000 and add 10.
3. The cell index is `w·20 + u`.

Checks:

- Every floor object is in its own cell: 400/400.
- 138/139 wall entries overlap their cell, and all 59 walls are referenced.

---

## 3. Open items

- How the loader picks the VU1 microprogram (the MSCAL address), and the maths of each microprogram
  (transform, lighting, fog, clipping).
- The meanings of model header words +0x04 and +0x0c, instance +0x00…+0x0c, +0x50…+0x60, the low u16 of
  +0x88, and the w3 flags in batch-header q0 and q1.
- The post-load contents of the 88 run-time-texture batches (§1.6), and what instance +0x9c points to.
- Which way is up (+Y or −Y) in the engine's world frame.
- Other stages: the byte diff was done on rec 998; rec 1014 (beach) was verified at the parsed level (§1.1).
  The texture base is per container (rec 1014: 0x2360 and 0x28c7) — a disc-driven renderer samples the
  record's packet window at the disc DBPs instead (§1.5).
