# Stage records (J3, in progress)

Status: **early** — record grouping, block inventory and the stage record table are **verified**
(`build/scratch_survey.py`, `build/scratch_stage2.py`, `build/scratch_stage3.py`,
`build/scratch_tagged2.py`); the MAPTK4 and tagged-container payloads are **not** decoded.

## Record groups (verified, recs 992–1058)

Stage asset sets occupy consecutive groups of four records (996–999, 1000–1003, …):

| Slot | Example | Content |
|---|---|---|
| A | 996 | small blockdir: `03000000` + `07000000` blocks (3.6–9.6 KB) |
| B | 997 | `05000000` blocks (55–230 KB) |
| C | 998 | the stage record (1.5–5.1 MB) — below |
| D | 999 | raw stream, ~170–210 KB (inferred audio; not decoded) |

The stage record (rec 998, verified): version-stamped containers `LIGHT  \0  0.002\0` (~1 KB),
`POS    \0  0.005\0` ×3, `MHO    \0  0.005\0` (~30–230 KB), `UNDNEW \0  0.001\0` — same stamp style
as CHRTK4; two `03000000` sub-blockdirs — one holds a **MAPTK4** container at +0x20 (3.3 MB), the
other a **tagged container** (1.4 MB, format below); small `01000000` (16 B) + `01000100` (~13 KB)
blocks. Rec 998 contains **no TIM2** (searched) — stage textures are not TIM2. The `CLT` bytes at
0x13dd79 are a false positive (ASCII text, not a container).

## Stage record table (verified)

25 u32 record numbers at vaddr `0x0032d910` (values 1001–1034, five groups of five), read by
`fn @ 0x0027D8B0` (a UI screen requesting each via `fn @ 0x0027FC10` → `fn @ 0x00236EB8`). The main
fight-stage load path is not yet identified. No `MAPTK4`/`LIGHT`/`POS`/`MHO`/`UNDNEW`/`CLT` literal
exists in the program — these containers are addressed by block index, not tag comparison (unlike
CHRTK4, whose tag the loader compares at `0x00356990`).

## MAPTK4 container (header verified, payload open)

Magic `"MAPTK4 \0"` + version `"  0.015\0"` + build date (e.g. `Feb 01 20:59:42 2002`) — CHRTK4's
stamp style but a different header. Verified header (rec 998, MAPTK4 at rec+0x16d530):

| Off | Value (rec 998) | Note |
|---|---|---|
| +0x00 | `"MAPTK4 \0"` | magic |
| +0x08 | `"  0.015\0"` | version |
| +0x10 | build date string | 0x14 bytes |
| +0x64 | 1 | |
| +0x68 | 0x7830 | |
| +0x6c | 0x00e3c298 | |
| +0x70 | 0xa00b1cfb | |
| +0x74 | 0x336c00 | **not a trailer** — points to an adjacent `MHO 0.005` container stamp (verified) |
| +0x78 | 15 | |
| +0x7c | 0x30c | |
| +0x80 | 0x90 | data region start |
| +0x84 | 0x335fd0 | data region end (size 0x335f40) |
| +0x88,+0x8c | 0 | CHRTK4's pointer table is absent here |

### Data region (rec 998, +0x90..+0x335fd0, size 0x335f40)

**Verified**: the region opens with an **array of stage-object instances at stride 0xa0** (160 B).
The first 207 records (0x0..0x8160) each pass an orthonormality test on their matrix (103/103 in a
sampled scan). Record layout (offsets within the 0xa0 record):

| Off | Field |
|---|---|
| +0x00 | float3 world position (e.g. −15712.1, 1708.6, −14279.1) |
| +0x0c | float — bounding radius / scale (large, e.g. 20384.3) |
| +0x10 | 4×4 row-major transform matrix (16 floats; identity for axis-aligned props) |
| +0x50…+0x84 | per-instance floats (bbox / params), often 0 or 1.0 |
| +0x88 | u32 (often 0xffffffff) |
| +0x90 | u32 (e.g. 0x0000b400) |
| +0x9c | u32 0xffffffff |

A **second 0xa0-stride array** follows at +0x8160 (position + quaternion-like components 0.707/0.707
+ a scaled transform) — a different object class (inferred: colliders / spawn / camera points).
Beyond ~+0x18000 the region is **float-heavy interleaved per-mesh geometry** (vertices + attributes),
not a single flat vertex/index split; a block classification scan shows FLOAT/mix bands throughout.

**Open**: exact vertex attribute format, index/strip encoding, and texture/material references —
a milestone-level decode (needs the MAPTK4 loader). Loader route: the request-kind switch in
`fn @ 0x00202D78`.

## LIGHT container (rec 1014 @ +0x79820 — partial, 2026-12-08)

**Verified** (scratch `build/lightcmp.cpp`, `build/lightdump.cpp`): rec 1014 (the `ko_match1` beach) holds
one `LIGHT  \0  0.002\0` container at +0x79820, and it contains the fight's main light rig as read from
RAM (`stage_vertex_pipeline.md` §1.1): the record at +0x79ae0 carries the main light direction
(0.8418, 0.2578, −0.4743) = RAM `0x2C67B0` L0 and colour (0.8, 0.8, 0.8) = RAM `0x2C6770`. The container
is a run of ~0x30-byte records of shape {pos vec3-ish, dir vec3, colour vec3} (many are point/area lights
with positions like (1189.6, 13022.7) and dirs like (−0.999, −0.0061, 0)).

**Open**: the exact record framing and which record the loader copies to `0x2C67B0`; the fog base/slope
(289.2857 / −0.00571) and the ambient (10.9, 13.3, 19.2) were **not** found in this container (the fog
`.w` fields here are 0) — they are computed or stored elsewhere (**unknown**).

## MHO container (mesh geometry) — rec 998 @ +0x4a4140, v0.005, size 0x1c950
**Verified**: the stage's actual mesh geometry lives in an `MHO` container that MAPTK4 references via
its `+0x74` field (0x336c00 → rec+0x4a4130, 0x10 before the MHO stamp). The block earlier logged as
the "MAPTK4 trailer" **is** this MHO header. Header (rec 998):

| Off | Value | Note |
|---|---|---|
| +0x00 | `"MHO    \0"` | magic |
| +0x08 | `"  0.005\0"` | version |
| +0x10 | build date string | 0x14 bytes |
| +0x30 | 0x11cd0 | |
| +0x34 | 0x1cc | |
| +0x38 | 0x11cd0 | |
| +0x50 | 0x7f0 | |
| +0x54 | 0x190 | |
| +0x58 | 0x33c0 | |
| +0x64 | 0x3b | |
| +0x68 | 0xfbc0 | |
| +0x74 | 0x190 | |
| +0x78 | 0x11690 | |
| +0x7c | 0x98 | data region start |

Data region (from +0x98):
- **+0x90..~+0x104**: a **u16-pair group table** — pairs like `(1,1),(1,21),(1,41),(1,61),…` where the
  second u16 steps by 20, then a new group restarts at `(1,2),(1,22),…`; later pairs grow into the
  hundreds (`(4,142),(455,458),(459,1),…`). **Inferred**: per-primitive-group `(count, vertex-offset)`
  or strip descriptors indexing the vertex arrays below. Exact semantics open.
- **~+0x6090 onward**: **vec4 `(x, y, z, w)` vertex arrays at stride 16** — positions in world-space
  thousands with `w = 1.0` (verified: e.g. `−7841.0, −1588.0, 1981.1, 1.0`), with occasional `w = 0`
  vec4s interleaved (inferred: normals or per-vertex attributes). Vertex arrays appear as per-mesh
  blocks (a block map shows VERT bands from +0x6090 to ~+0x11090).

**Open**: the exact per-mesh record framing (how the group table indexes each vertex block), the
`w = 0` attribute meaning, UV/CLUT/material references, and how MAPTK4 instances bind to MHO meshes.
Full stage-mesh decode remains milestone-level.

**Verified negative**: extracting every `w = 1` vec4 across MHO (2361 hits, bbox ~60000×13000×60000)
and plotting a global XZ scatter yields an **incoherent point cloud**, not a stage shape. So the
vertices are framed **per-mesh in local space** (and the naive `w=1` filter also catches false
positives such as transform-matrix 1.0s) — there is no single global vertex array. Coherent mesh
extraction requires the per-mesh framing (group table + mesh headers), i.e. the loader.

## Tagged container (`01 00 00 00` family) — char blk0, stage blk7

Header (verified on char blk0 and stage blk7):

| Off | Field |
|---|---|
| +0x00 | u32 1 |
| +0x04 | u32 0x40000000 |
| +0x08 | u32 `0x0000eeee` marker |
| +0x0c, +0x10 | 0 |
| +0x14 | u32 `0x14020000` (char) / `0x14040000` (stage) |
| +0x18…+0x58 | four 16-byte tag entries `{u32 tag, u32 0, u32 off, u32 size/val}`, tags 0x50–0x53 |

char blk0: `0x51`→(0x80, 0x248), `0x53`→(0x920, 0x08000000); stage blk7: `0x51`→(0x100, 0x800),
`0x53`→(0x4000, 0x08000000). Payloads are high-entropy byte data (not float matrices, not TIM2);
semantics open — needs the loader. The blk16 texture pages carry the same tag family in their page
headers.

## Open (next)

1. MAPTK4 loader + geometry decode (vertex format, texture refs). Candidate route: the request-kind
   switch in `fn @ 0x00202D78` (request struct: +2 kind u16, +4 record u16, +0x24 flag).
2. Tagged-container payload semantics (skeleton? motions? textures?).
3. Stage texture location + CLUT pairing (likely the tagged container or the `05` blocks) — resumes
   with the PCSX2 GS capture together with the character CLUT thread (`docs/HANDOFF.md`).
4. What the `05`/`07` blocks and the raw record D are.

## Block internals (verified, recs 996/997)

- `05000000` blocks: sub-block directory `{u32 count=5, u32 header size 0x30, then count pairs
  {u32 size, u32 end}}` — one large payload (e.g. 0x24cc B) + four 8-byte entries ending exactly at
  the block end.
- `07000000` / small `03000000` blocks: small tables `{u32 count, 0, 0xc, 0x14/0x15, 0x1f/0x20,
  then per-entry u32s}` — semantics open.
- `2DL` (62 records, each paired with one multi-section TIM2 atlas, e.g. rec 17: 23 images):
  stamped container `"2DL    \0  0.010\0"` + build date + u32 offset table (stride 0x100).
  Inferred: 2D-layer display list referencing the paired TIM2 atlas (UI/loading art).
- Whole-disc TIM2 verification (`t4r_disc_tests`): **339 containers, 1982 images decode, 0 bad** —
  every TIM2 block in every record, not just the 33 FF archives.
