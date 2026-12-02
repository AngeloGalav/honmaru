# CHRTK4 chunk container (J3, in progress)

Status: **good** — container header, pointer table, node walk and the full type-2 batch framing are
**verified** against the game's loaders (`fn @ 0x001FFEC8` fixups, `fn @ 0x002006D8` node walk,
`fn @ 0x0022B120` tag compare, called from `fn @ 0x00200530` with the tag string at `0x00356990` =
`"CHRTK4 \0  0.003\0"`) **and by running the real loader**: `t4r_diffharness --call 0x1FFEC8
--load ctx@0x1300000 --load blk3@0x1400000 --dump …` executes the fixup driver on the real
container (211,611 instructions, no trap) and the before/after diff pins every patch
(`build/scratch_diff_blk3.py`, `build/scratch_patchmap.py`, `build/scratch_n22.py`). The internal
layout of the 0x2c vertex entry is the main item still **open**.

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

## The 0x2c vertex entry (**open**)

Mostly 11 f32 that read as 3 xyz-like triples (values ~±800, mirror-symmetric pairs across
entries) + 2 trailing f32 — but a few entries embed GS AD register qwords (low 7 bits 4 = XYZF2,
e.g. dwords `0x01000104 0x6c90405f`), so the entries are **prebuilt GS vertex packets**, not a
plain struct. Which triple is the rest position, and what the extra floats are (morph targets?
normal/tangent scaled ~700?) needs the VU0 microcode (J4). The bone array is per-entry (4 slots).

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

1. The 0x2c vertex entry: which triple is the rest position, what the 2 extra f32 are, and how the
   display-list records assemble into primitives (strip order?) — needs the VU0 microcode (J4).
   For previews, triple 0 + display-list UVs give a usable mesh.
2. Texture mapping: fighter records contain **no TIM2** (`build/scratch_texmap3.py`); the 33
   FF-TIM2 records (243–275) hold face/costume art. CHRTK4 `texidx` values (max 127–140, ~114
   distinct on rec 321) index a TEX buffer filled elsewhere — the filling code is not yet found.
   Fighter blocks also include `CLT\0` containers (magic + `"TK4002"` stamp, 16–25 KB, 28 of 110
   records) — content open.
3. blk0 (186,880 B, `01 00 00 00 …` tagged records `50/51/52/53…`, high entropy), blk6 (82,400 B,
   zeros+float), blk16 (336,112 B, `02 00 00 00` + pointer table of `{00210000, off}` pairs) of a
   fighter record: skeleton? motions? textures?
4. The small `CHO ` block (blk9, 736 B; earlier noted `CHRTK4 0.002` — actually tag `"CHO    \0"`)
   — same loader, different version string?
5. Loader constants: `idx*4 + 0x5e`, `2 → 0x2a0`, terminator `0x654`, CLUT slot `4*texidx + 0xa`.
