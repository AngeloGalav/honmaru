# CHRTK4 chunk container (J3, in progress)

Status: **good** — batch → texture binding and the batch VIF stream **solved 2026-12-03** (§Batch VIF
stream, §Texture binding; textured render of rec 321 and 417). Container header, pointer table, node walk and the full type-2 batch framing are
**verified** against the game's loaders (`fn @ 0x001FFEC8` fixups, `fn @ 0x002006D8` node walk,
`fn @ 0x0022B120` tag compare, called from `fn @ 0x00200530` with the tag string at `0x00356990` =
`"CHRTK4 \0  0.003\0"`) **and by running the real loader**: `t4r_diffharness --call 0x1FFEC8
--load ctx@0x1300000 --load blk3@0x1400000 --dump …` executes the fixup driver on the real
container (211,611 instructions, no trap) and the before/after diff pins every patch
(`build/scratch_diff_blk3.py`, `build/scratch_patchmap.py`, `build/scratch_n22.py`). The earlier
"0x2c vertex entry = three xyz triples" reading is withdrawn (§Batch VIF stream).

110 records contain `CHRTK4` (decoded; `build/scratch_chrt2.py`). A fighter record is a blockdir
(rec 321: 17 blocks, 975,424 B); blk3 is the `CHRTK4` container (368,656 B). Paired records share a
build stamp (321/322, 327/328 … — same character, two variants).

## Container header

| Off | Type | Field |
|---|---|---|
| +0x00 | char[8] | `"CHRTK4 \0"` — the game compares 8 bytes (`fn @ 0x0022B120`) |
| +0x08 | char[8] | version `"  0.003\0"` (compared against `0x00356998`, else load fails) |
| +0x10 | char[24] | build date, e.g. `"Jul 24 00:34:08 2001"` |
| +0x28 | — | zeros to +0x60 |
| +0x64 | u32 | count A (111 on rec 321 blk3; meaning open) |
| +0x68 | u32 | count B (17); the loader adds `+0x64 + +0x68` into ctx+0x178 |
| +0x6c | f32 | 100.0 (scale?) |
| +0x70 | u32 | offset → small zero block + counts; fixed up `+= base` by `fn @ 0x001FFEC8` |
| +0x74/+0x78/+0x7c | u32 | 2491 / 4662 / 13986 on rec 321 blk3: +0x78 = **triangle count** of all strips, +0x7c = 3 × +0x78 (verified rec 321 and 417); +0x74 open (not the vertex total 3641) |
| +0x88 | u32[2][2][5] | **pointer table**: 2 groups × 2 rows × 5 offsets (stride 0x28/0x14); every nonzero entry is fixed up `+= base` (verified: `fn @ 0x001FFEC8` loops 2×2×5) |

All internal pointers are **offsets relative to the container base** (or to the table entry, for
nodes) until the loader fixes them up in place.

## Node lists

Each nonzero pointer-table entry points to `{u32 count, u32 offset}`; the nodes start at
`entry + offset`, **16 bytes each**: `{u32 f0, u32 f1, u32 f2, u32 f3}`. The walk
(`fn @ 0x002006D8`) switches on `f2 & 0xffffff`; `f0`'s top byte is a loader state flag
(`0x30` on disk → `0x10` for resolved texture nodes). Rec 321 blk3 g0 (entry @0x10f0, count 211,
nodes at entry+0x56050): 1×f2=4 + 9×f2=0 + 174×f2=1 + 27×f2=2; g1: 10 nodes = 1+1+7+1.

- **f2 = 4** (first node): `f1` = offset relative to the group entry → loader writes
  `base + entry + f1` back (rec 321: 0x10 → 0x1110).
- **f2 = 0** — group header node (`30000000 00000014 10000000 01000404`), left untouched; it
  precedes a run of f2=1 texture nodes and then f2=2 batch nodes.
- **f2 = 1** — **bone-matrix upload node** (corrected 2026-12-03, [skeleton.md](skeleton.md)). On disk
  `{0x30000004, bone, 0x00000001, 0x6c044000}`; the loader rewrites it to `{0x10000004, mtx_base +
  bone*0x40, 1, 0x6c040000 | (0xe + 4k)}` where **k = the node's position in its group** (0, 1, 2, …),
  not `4·texidx + 0xa` as noted earlier (verified on the harness diff of rec 321: group 1 = bones 4, 8,
  39, 58 → VU 0x0e, 0x12, 0x16, 0x1a). `f1` becomes a pointer into the per-character **skinning
  matrix buffer** (ctx+0x190, 64 B per bone); `f3` is the VIF code `UNPACK V4-32 ×4` to VU1 address
  `0xe + 4k`. So local bone index `s` in this group's batches (slot `4s + 10`) is skeleton bone
  `list[s − 1]`; `s = 0` (slot 0xa) never carries weight (verified: 0 weighted uses in recs 321, 393,
  417, 513, 537).
- **f2 = 2** — mesh batch: `f1` = offset **relative to the group entry**, `f3` = vertex count `n`
  (144 = 0x90 on all rec-321 batches but 0x74/0x7a exist). The loader writes `base + entry + f1`
  into `f1` and **region size / 16** into `f0 & 0xffffff` (the GS packet size in 16-byte qwords;
  region = [this batch's target, next batch's target)). The region is a **VIF1 stream** (§Batch
  VIF stream below; verified 2026-12-03, it replaces the earlier "0x24 header + n×0x2c entries" reading).

## Batch VIF stream (verified 2026-12-03)

A batch region parses as plain VIF1 codes from its first byte to the next batch (rec 321: 28 batches,
rec 417: 30; scratch `build/sg/crender.py`). The vertex half fills VU1 memory with `STCYCL CL=4 WL=1`,
so each vertex owns **4 VU qwords** starting at `0x5e + 4·i`:

| VIF code | VU address (vertex *i*) | Content |
|---|---|---|
| `STCYCL 0x0104`, `FLUSHE` | | |
| `UNPACK V3-32 ×n @0x5e` | `0x5e + 4i` | **position** xyz, model space (bind pose: y up, head ≈ 700) |
| `STCYCL 0x0104`, `UNPACK V4-32 ×n @0x5f` | `0x5f + 4i` | **normal** (unit length, w = 0) |
| `STCYCL 0x0104`, `UNPACK V4-32 ×n @0x60` | `0x60 + 4i` | **4 skinning weights** (sum 1; e.g. 1,0,0,0 or 0.2,0.8,0,0) |
| `STCYCL 0x0104`, `UNPACK V4-16 ×n @0x61` | `0x61 + 4i` | **4 bone indices** (s16); the loader patches each `s → 4s + 10` (VU1 address of that bone's matrix) |
| `MSCAL 0` | | unchanged by the loader (entry 0: the vertex program, **inferred** skinning) |
| `MSCAL 0` | | patched to `MSCAL 0x58d` |
| `STCYCL 0x0404`, `UNPACK V4-8 ×k @0x29e` | | k = 1–6 RGBA8 qwords once per batch (**unknown**, material colours?) |
| then `k` **segments** | | below |

The "0x24-byte header" of earlier notes is these VIF codes plus the first two positions; the "n × 0x2c
vertex entry" was the V3-32 positions (12 B) + normals (16 B) + weights (16 B) arrays read as one
array of 0x2c records, and the "n × 8 B bone array" is the V4-16 unpack. The "three xyz triples per
entry" reading is withdrawn: it was a misaligned view of the position array.

**Segment** (each ends in `MSCAL`, on the disc `0x14000000`, patched to **`MSCAL 0x654`** — this is
the "terminator `0x654`" of earlier notes):

1. `STCYCL 0x0404`, `UNPACK V4-32 ×5 @0` (FLG): a **GS state header**, the same form as a stage batch
   ([stage_geometry.md](stage_geometry.md) §1.4) minus the strip tag:

   | q | Content |
   |---|---|
   | 0 | GIFtag NLOOP=1, NREG=4, REGS=`0xe68e` (A+D, CLAMP_1, TEX0_1, A+D). Word 3 (ignored by the GIF) is a per-segment f32 parameter (0.4, 0.7, 0.5, 1.0, 5.0 …; 164/302 nonzero on rec 321) whose **low byte the loader rewrites `v → log2 v`** (8 → 3, 0x20 → 5; verified by the runtime diff). Meaning **unknown**. |
   | 1 | A+D **ALPHA_1** (0x42) = 0x44; word 3 = small flag (**unknown**) |
   | 2 | **CLAMP_1**: REGION_CLAMP / REGION_REPEAT with MIN/MAX — the sub-rectangle of the atlas |
   | 3 | **TEX0_1** — **the batch's texture page + CLUT** (§Texture binding) |
   | 4 | A+D **TEST_1** (0x47) = 0x51809 (alpha test GEQUAL 0x80, FB_ONLY; Z test GEQUAL) |

2. One or more strips: `UNPACK V4-32 ×1` = a **strip GIFtag** (NLOOP = m, EOP=1, PRE=1, PRIM **0x1c**
   TRISTRIP+Gouraud+textured or **0x5c** with alpha blend; NREG=3, REGS=`0x412` = ST, RGBAQ, XYZF2),
   then `UNPACK V4-32 ×m` = m **records `{f32 s, f32 t, u32 idx, u32 2}`** at the following VU
   addresses. The next strip's tag follows the last record (e.g. tags @5 and @0x26). The loader rewrites
   each record's `idx → 4·idx + 0x5e` (= the VU address of vertex `idx`'s position, see table above) and
   `2 → 0x2a0` (**unknown**, VU address of an output buffer?).

**One strip = one GS triangle strip** of `m` vertices: vertex *k* is position/normal/skinning of
vertex `idx_k` with texture coordinate `(s_k, t_k)` (normalised, × TW/TH of the segment's TEX0). No
index buffer, no degenerate links. Verified counts: rec 321: 1,033 strips → **4,662 triangles = header
+0x78**, and header +0x7c = 13,986 = 3 × 4,662; rec 417: 1,563 strips → 6,237 triangles = +0x78, +0x7c
= 18,711 = 3 × 6,237.

## Texture binding (verified 2026-12-03)

**The texture choice is the segment's TEX0_1** (state-header q3). TBP0 and CBP on the disc are **block
offsets inside the character's own texture window**, and the window is filled by the character
record's **block-0 texture packets** (the `01 00 00 00` tagged container: large PSMT4/PSMT8 atlases +
CT32 CLUTs, [texture_packets.md](texture_packets.md) §1), whose BITBLTBUF.DBP values on the disc are
offsets in the same window.

- Rec 321: block-0 holds a 128×584 PSMT4 atlas at DBP 0 (DBW 2), a 256×512 PSMT8 atlas at DBP 0xa0
  (DBW 4), nine 16-colour CLUTs at 0x2a0–0x2a8 and fifteen 256-colour CLUTs at 0x2a9 + 4k. All **302/302
  segments** have TBP0 inside one atlas with the same PSM and DBW = TBW (104 PSMT4, 198 PSMT8), and CBP
  equal to a CLUT packet's DBP with the matching colour count (16 for PSMT4, 256 for PSMT8). Rec 417:
  **483/483** (128×864 PSMT8 atlas at 0, 128×128 PSMT4 at 0x1c0, 256×64 PSMT8 at 0x1e0; CLUTs 0x220 +
  0x221 + 4k). Scratch `build/sg/cbind.py`.
- Other TEX0 fields are final on the disc: TW/TH (e.g. 128×1024 / 256×1024 / 64×64 — the wrap size, the
  real texel area is limited by CLAMP), TCC = 1, TFX = 0 (MODULATE), CPSM = CT32, CSM = CSM1, CSA = 0,
  CLD = 1.
- **Run time**: the loaded copy differs from the disc only in TEX0's **TBP0 and CBP, both + the
  window base** — 302/302 segments with base **0x3b60** in `char2.p2s` and `paused.p2s` (rec 321 copy at
  EE 0x9a4f10), no other TEX0 bit changed. The block-0 packets get the same base added to their DBPs
  (texture_packets.md §2). Whether the base differs per player/character slot is **open** (rec 417's
  copy is not resident in fight4).
- So a reimplementation binds a segment by decoding block-0's packets into a per-character texture memory
  at their **disc** DBPs and sampling it with the segment's **disc** TEX0 (GS addressing incl. the
  PSMT4/PSMT8 swizzle — TBP0 is often in the middle of an atlas, e.g. 0x80, 0x1a0) and CLAMP_1.
- **Proof** (2026-12-03): `build/sg/crender.py 321|417` decodes block 0 into a local GS memory with
  `tools/pcsx2_state/vram.py`, walks every batch's VIF stream and rasterises all strips with their
  segment TEX0/CLAMP, bind pose, orthographic. Both characters render **fully textured** (skin, face,
  hair, shirt, trousers, boots / armour, skull face, gold trim) — `build/sg/chr321_front.png`,
  `chr417_front.png` (not committed). A few small patches render black or wrong; candidates: segments with
  TBP0 = 0 that may draw a **streamed blk16 page** over the atlas origin at run time (rec 417: 89 segments
  64×64 at TBP0 0; rec 321: 25 segments at TBP0 0), and the 0x5c blended segments (**open**).

**Engine export (2026-12-03):** `core/disc/gs_vram.{h,cpp}` (GS swizzle addressor + window, a port of
`tools/pcsx2_state/vram.py` verified equal on 4000 random bp/bw/x/y cases across PSMT4/PSMT8/CT32) and
`core/disc/chrmesh.{h,cpp}` (batch VIF walk → bind-pose triangles with per-corner UV + segment
TEX0/CLAMP) implement this spec. `t4tool model <iso> 321` writes a glTF with POSITION/NORMAL/TEXCOORD_0
and COLOR_0 (the texture colour sampled at each vertex UV) — reproducing exactly 4,662 triangles
(rec 321) and 6,237 (rec 417), and the exported file rasterises to the same fully textured character.
The browser preview uses the same path.

**The f2 = 1 nodes** are not texture nodes: they upload bone matrices (see §Node lists and
[skeleton.md](skeleton.md)). They take no part in the batch → page binding, which is TEX0 above. The
"descriptor table at container+0xe0" is the skeleton. (The VRAM DBPs 0x3b76/0x3b7a/0x3b7e matched in
the 2026-12-02 capture below belong to TIM2 CLUT uploads; the coincidence is noted, not explained.)

Earlier static claims **refuted by the runtime diff**: a CLUT patch at batch header +56
(changing the ctx CLUT base changes nothing anywhere), the 32-byte-entry/8-byte-sub-entry
framing, and an `idx | 0x8000` last-flag (all artifacts of a drifting static walk).

## Skinning (verified 2026-12-07, attract save state; details in [../specs/character_render.md](../specs/character_render.md))

**Bone slots.**
- Each batch uploads the palette matrices it needs into VU1 qwords `0x0E + 4k`, through one tag per slot.
- The loader (`fn 0x002006D8`) makes each tag a `CNT` with qwc 4, ADDR = `palette + 64·index`, and VIF
  `UNPACK V4-32 ×4 @0x0E+4k`.
- The per-vertex bone index `s` becomes `4s + 0x0A` (so `s = 1` is slot 0). **`s = 0` stays 0 and ends the
  vertex's bone list**; this corrects the `4s + 10` row above, which did not mention the zero case.
- The end of the vertex array is bit 0 of weight 0.

**Palette.**
- The palette is the rig's `+0x190` array, one 4×4 per bone: `B_i⁻¹ · W_i · View` (bind-space → camera
  space).
- The rig is reached from `fighter+0xF08`. Bone 0's parent pointer (`+0x80`) leads to the
  fighter's 4×4 at `+0xE10`, whose translation row equals the position `fighter+0xE00`.
- The arrays that §Open questions 2 calls a "TEX buffer" (`+0x18C` nTex·0x90, `+0x190`, `+0x194`) are this
  rig: bone records (world at `+0x40`), palette and bind matrices. "nTex" is the bone count.

**`MSCAL 0x58D`** skins in place.
- It blends up to 4 bones by weight, for the position (with translation) and the normal.
- It projects with P (VU1 q2..5), writes fog and the screen xyz, normalises the normal and keeps Q.
- It computes the 3-light diffuse colour and a camera-space reflection vector.
- Each 4-qword record becomes (R, screen xyzf, n̂+Q, diffuse).

**`MSCAL 0x654`** builds the GS strips of one segment.
- For each strip record `{s, t, rec, col}` it emits:
  - ST·Q;
  - `min(ambient + diffuse·colour[col], 255)`;
  - ftoi4 XYZF with ADC from the guard band and backface tests.
- Optional passes: specular, with exponent `2^(low byte of header q0.w)`, which explains the loader's `log2`
  rewrite; and an env-map ST.
- The colour operand `col` is patched to `c + 0x29E`, so the record's `2 → 0x2A0` is **material colour
  index 2** of the batch's V4-8 colour block at 0x29E. This answers the "unknown" in §Batch VIF stream.

**Verified:** replaying the batch the hardware was processing reproduces the VU1 snapshot. The 0x654 output
matches exactly; the 0x58D records match exactly in the screen/fog qword and to EFU rounding elsewhere.

## Open questions (next)

1. ~~The 0x2c vertex entry and strip order~~ — **solved 2026-12-03** (§Batch VIF stream: position /
   normal / weights / bone arrays, one strip per GIFtag). Open: the VU1 programs (entries 0, 0x58d,
   0x654) — skinning, lighting and projection maths — and the per-batch V4-8 @0x29e colours.
2. Texture mapping — **batch → page/CLUT solved 2026-12-03** (§Texture binding: segment TEX0 into the
   block-0 atlases). Older notes kept for the record: fighter records contain **no TIM2** (`build/scratch_texmap3.py`); the 33
   FF-TIM2 records (243–275) are single large portraits (248×307 / 424×241, 8bpp — face art). The
   TEX buffer is allocated by `fn @ 0x001FFBC8` (called from the loader when path slot 0 is loaded):
   `nTex = hdr[0x64] + hdr[0x68]` (128 on rec 321) entries of 0x40 B at ctx+0x190, plus parallel
   arrays at ctx+0x18c (nTex·0x90), +0x194 (nTex·0x40), +0x1a0/+0x1a4 (nTex·0xc). `fn @ 0x001FFD78`
   fills them from a **descriptor table at container+0xe0** (32 B entries `{i32 idx, 6 f32, u32
   0xffffffff}`; **corrected 2026-12-03: this is the skeleton** — parent, translation, euler rotation, tag; see skeleton.md). The CLUT base
   is `fn @ 0x00214320(charIdx)` = the managed buffer at table entry `charIdx+7` (u32 at vaddr
   `0x01b3d7a8 + 4n`, returned `<< 5`). Which array holds
   the pixel/CLUT source and how the setup-block TEX0 qwords point at it is open (GS memory model,
   J4). Fighter blocks also include `CLT\0` containers (magic + `"TK4002"` stamp, 16–25 KB, 28 of
   110 records) and a 336 KB `02 00 00 00` block (blk16): a **texture-page container** — header
   `{2,0x20,…}`, count 0x1f at +0x20, then `{off,size}` pairs (a 0x3a0 float table + **30 pages of
   0x2100**). **Corrected 2026-12-03** ([texture_packets.md](texture_packets.md)): the pair offsets
   are relative to container+0x20, and each 0x2100 page is a complete **GIF packet**. It holds A+D
   BITBLTBUF/TRXPOS/TRXREG/TRXDIR, an IMAGE tag, **0x2000 of 128×128 PSMT4 pixels at packet+0x60**
   (raster order, even pixel = low nibble), then a second A+D block and the page's **own 16-colour
   CT32 CLUT** (64 B at packet+0x20C0). The game sends it unchanged except for adding a VRAM base to
   both BITBLTBUF.DBP fields (verified). The old reading (header 0x100, high nibble first, CLUT
   elsewhere) was off by 0x80.
3. blk0 (186,880 B, `01 00 00 00 …` tagged records `50/51/52/53…`, high entropy) and blk6 (82,400
   B, zeros+float) of a fighter record: skeleton? motions? The blk0 framing is now decoded — it is
   the **tagged container** documented in `docs/formats/stage.md` (header + four `{tag, 0, off,
   size/val}` entries 0x50–0x53); the payload semantics are open.
   **2026-12-03**: the node list is groups `{f2=0 header, 20 × f2=1 texture nodes, 1–7 × f2=2 batches}`
   (rec 321: 9 groups + 1 in the second table entry; rec 417: 7 groups). The batch→page binding is not
   positional (rec 321: 27 batches vs 31 upload entries) — see texture_packets.md §3.1.
4. The small `CHO ` block (blk9, 736 B; earlier noted `CHRTK4 0.002` — actually tag `"CHO    \0"`)
   — same loader, different version string?
5. Loader constants: `idx*4 + 0x5e` (VU address of the vertex) and `0x654` (MSCAL entry) are explained
   above; `2 → 0x2a0`, the q0 word-3 `log2` byte, and the window base per player are open.

## CLUT facts from the PCSX2 capture (2026-12-02, verified)

- The GS draws 4bpp textures as **PSMT4 with 16-colour CLUTs stored as PSMCT32** (RGBA32):
  live TEX0_2 = `PSMT4 128×256 TBP0=0x2300 TBW=2 CBP=0x2340 CPSM=0 CLD=1` (GS freeze decode).
- Each frame the game HOST-uploads the CLUTs in use as 8×2 CT32 sprites (64 B = 16 RGBA32
  colours). The uploaded payloads are **byte-identical to disc bytes** (found at ISO
  0x2820250/0x28203e0/0x2821650/0x2821b40/0x2822270 — a CLUT cluster) and appear **verbatim once**
  in the live EE RAM (0x6c5490, 0x6c5620, 0x6c6890, 0x6c6d80, 0x6c74b0 — same internal gaps).
  So: disc CLUT = RGBA32 run, copied unchanged disc → EE RAM → VRAM.
- (2026-12-03: the slot value is reinterpreted as a VU1 address, §Texture binding; the match below is
  kept as observed.) CLUT VRAM placement matches the loader slot rule exactly: slot `s = 4*texidx + 0xa` →
  `BITBLTBUF.DBP = 0x3b6c + s` (**256-byte block units**, verified 2026-12-03: uploads land at
  `DBP*256` exactly; observed DBPs 0x3b7a/0x3b7e = slots 0xe/0x12 …).
  Slot step 4 → 4 blocks = 1 KB reserved per slot (a 16-colour RGBA32 CLUT is 64 B).
- A runtime texture table at EE `0x00124400` (stride 0x150, program data segment) holds per-texture
  entries containing the CLUT RAM pointer (`u32 0x006c5490` at +0x150·n+…) plus a prebuilt
  BITBLTBUF/TRXPOS/TRXREG/TRXDIR GIF-AD qword set per upload (fields open).
- The 360×671 PSMT4 upload is **not** a blk16 page: its ISO match (0x2604120) is inside **record 1**,
  a blockdir record whose block 0 is a TIM2 container (docs/formats/tim2.md). TIM2 pixel data is
  linear (docs/formats/tim2.md), so the game HOST-uploads linear rows and the GS applies the PSMT4
  swizzle when writing VRAM. The five CLUT uploads above are that TIM2's CLUTs. Whether blk16 pages
  are stored swizzled or linear on disc is **open** — needs a capture of a CHRTK4 character render.
- **VRAM ground truth (verified 2026-12-03)**: the save-state `GS.bin` VRAM (at file offset `0x1A9`,
  see `gsdump.gsbin_vram`) **is** faithful — every HostToLocalBus upload in the gs dump reconstructs
  at **100 %** there with the addressor in `tools/pcsx2_state/vram.py` (PSMT4 + PSMCT32, DBW 1..6).
  The gs-dump freeze VRAM is the unreliable one. blk16 pages do not appear in save-state VRAM
  because they are **streamed** into the shared slot DBP 0x3b60 before each draw, and the HUD
  overwrites that slot later in every frame. They are **not** transformed: the payload the GS
  receives is the container page verbatim (verified 2026-12-03, [texture_packets.md](texture_packets.md)).
