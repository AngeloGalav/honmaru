# CHRTK4 chunk container (J3, in progress)

Status: **good** — container header, pointer table, node walk and the full type-2 batch framing are
**verified** against the game's loaders (`fn @ 0x001FFEC8` fixups, `fn @ 0x002006D8` node walk,
`fn @ 0x0022B120` tag compare, called from `fn @ 0x00200530` with the tag string at `0x00356990` =
`"CHRTK4 \0  0.003\0"`) **and by running the real loader**: `t4r_diffharness --call 0x1FFEC8
--load ctx@0x1300000 --load blk3@0x1400000 --dump …` executes the fixup driver on the real
container (211,611 instructions, no trap) and the before/after diff pins every patch
(`build/scratch_diff_blk3.py`, `build/scratch_patchmap.py`, `build/scratch_n22.py`). The 0x2c vertex
entry reads as three xyz triples (one triangle) + 2 attribute f32 — see below.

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
| +0x74/+0x78/+0x7c | u32 | counts (2491 / 4662 / 13986 on rec 321 blk3; open) |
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
- **f2 = 1** — texture entry on disk `{0x30000004, texidx, 0x00000001, 0x6c044000}`. The loader
  rewrites it to `{0x10000004, tex_base + texidx*0x40, 1, 0x6c040000 | (4*texidx + 0xa)}`: `f1`
  becomes a pointer into the TEX buffer (ctx+0x190, 64 B per texture), and the low u16 of `f3`
  becomes the CLUT slot `4*texidx + 0xa`. Verified by diff (tex-base sweep: only `f1` moves with
  the TEX base; the CLUT slot does **not** depend on any ctx base).
- **f2 = 2** — mesh batch: `f1` = offset **relative to the group entry**, `f3` = vertex count `n`
  (144 = 0x90 on all rec-321 batches but 0x74/0x7a exist). The loader writes `base + entry + f1`
  into `f1` and **region size / 16** into `f0 & 0xffffff` (the GS packet size in 16-byte qwords;
  region = [this batch's target, next batch's target)). Target layout (all verified by the
  runtime diff):

  | Off | Content |
  |---|---|
  | +0x00 | 0x24-byte header: GS AD qwords (`0x01000104`, `0x10000000`, `0x6890405e`, 0) then two f32 pairs, e.g. (640.14, −74.85) and (613.27, −71.8) — screen-space-ish, fields **open** |
  | +0x24 | `n` × **0x2c-byte vertex entries** — see below |
  | then | `n` × 8 B: 4 × s16 bone indices (values 0–20, mostly 1–2 nonzero); loader patches each `s → s*4 + 10` (matrix-array slot for skinning) |
  | then | display-list segments up to the next batch's target — see below |

## The 0x2c vertex entry (layout **inferred**, semantics open)

11 f32 = **three xyz triples + 2 trailing f32**. Plotting all nine floats of every entry of rec 321
blk3 as a point cloud (browser CHRTK4 preview) gives a coherent standing humanoid — head, torso,
outstretched arms, legs — so the three triples are the **three vertices of one triangle** (inferred;
`build/shot_rec321.png`). The 2 trailing f32 are per-triangle attributes (open). A few entries embed
GS AD register qwords (low 7 bits 4 = XYZF2, e.g. dwords `0x01000104 0x6c90405f`), so the entries
double as **prebuilt GS vertex packets**. The bone array is per-entry (4 slots). Exact register
semantics wait for the VU0 microcode (J4).

## The display-list region (verified by runtime diff)

After the bone array the region holds `k` (6–16 on rec 321) **segments**, each:

- GS **setup qwords** (AD packets: PRIM reg 4 `0x…01000404`, XYZ2 reg 0x0e, TEXA-like `0x20…`
  qwords, …) — the loader patches a few of these (e.g. one mantissa byte of a 0.4 f32 in an XYZ2
  qword; the exact register semantics open).
- `m` **16-byte vertex records** `{f32 u, f32 v, u32 idx, u32 2}`: UVs in 0..1, `idx < n` indexes
  the 0x2c vertex array — **the display list carries the texture coordinates**. The loader
  rewrites the second qword: `idx → idx*4 + 0x5e`, `2 → 0x2a0` (VU0-side offsets, meaning open).
- a **terminator qword** `{u16 0, u16 0x1400, u16 0, u16 0}`; the loader writes the constant
  `0x654` into the first u16 (same value in every batch and segment — a global, meaning open).

Earlier static claims now **refuted by the runtime diff**: a CLUT patch at batch header +56
(changing the ctx CLUT base changes nothing anywhere), the 32-byte-entry/8-byte-sub-entry
framing, and an `idx | 0x8000` last-flag (all artifacts of a drifting static walk).

## Open questions (next)

1. The 0x2c vertex entry: the 2 trailing f32 and how the display-list records assemble into
   primitives (strip order?) — needs the VU0 microcode (J4). The three triples render as a coherent
   humanoid when plotted together.
2. Texture mapping: fighter records contain **no TIM2** (`build/scratch_texmap3.py`); the 33
   FF-TIM2 records (243–275) are single large portraits (248×307 / 424×241, 8bpp — face art). The
   TEX buffer is allocated by `fn @ 0x001FFBC8` (called from the loader when path slot 0 is loaded):
   `nTex = hdr[0x64] + hdr[0x68]` (128 on rec 321) entries of 0x40 B at ctx+0x190, plus parallel
   arrays at ctx+0x18c (nTex·0x90), +0x194 (nTex·0x40), +0x1a0/+0x1a4 (nTex·0xc). `fn @ 0x001FFD78`
   fills them from a **descriptor table at container+0xe0** (32 B entries `{i32 idx, 6 f32, u32
   0xffffffff}`; the f32 are UV-transform matrices — values like `0x3fc90fda` = π/2). The CLUT base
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
5. Loader constants: `idx*4 + 0x5e`, `2 → 0x2a0`, terminator `0x654`, CLUT slot `4*texidx + 0xa`.

## CLUT facts from the PCSX2 capture (2026-12-02, verified)

- The GS draws 4bpp textures as **PSMT4 with 16-colour CLUTs stored as PSMCT32** (RGBA32):
  live TEX0_2 = `PSMT4 128×256 TBP0=0x2300 TBW=2 CBP=0x2340 CPSM=0 CLD=1` (GS freeze decode).
- Each frame the game HOST-uploads the CLUTs in use as 8×2 CT32 sprites (64 B = 16 RGBA32
  colours). The uploaded payloads are **byte-identical to disc bytes** (found at ISO
  0x2820250/0x28203e0/0x2821650/0x2821b40/0x2822270 — a CLUT cluster) and appear **verbatim once**
  in the live EE RAM (0x6c5490, 0x6c5620, 0x6c6890, 0x6c6d80, 0x6c74b0 — same internal gaps).
  So: disc CLUT = RGBA32 run, copied unchanged disc → EE RAM → VRAM.
- CLUT VRAM placement matches the loader slot rule exactly: slot `s = 4*texidx + 0xa` →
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
