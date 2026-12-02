# CHRTK4 chunk container (J3, in progress)

Status: **partial** — container header, pointer table and node walk **verified** against the game's
loaders (`fn @ 0x001FFEC8` fixups, `fn @ 0x002006D8` node walk, `fn @ 0x0022B120` tag compare, called
from `fn @ 0x00200530` with the tag string at `0x00356990` = `"CHRTK4 \0  0.003\0"`). The vertex
entry format inside type-2 batches is **open**.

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
`entry + offset`, **16 bytes each**. The walk (`fn @ 0x002006D8`): `type = u32@(node+8) & 0xffffff`;
if `type > 1` then `node+4 += entry` first. Rec 321 blk3 g0: 211 nodes = 1×type4 + 9×type0 +
174×type1 + 27×type2; g1: 10 nodes = 1+1+7+1.

- **type 4** (first node): resets the packet-size counter; `node+4` → next structure.
- **type 0** — texture-list header, followed by a run of type-1 nodes. For each type-1 node the
  loader writes a GS register header `0x6c040000 | (i*4+0xe)` at +12, `0x1000` (u16) at +2, and
  replaces the u32 at +4 with `texbuf + idx*0x40` (`texbuf` = ctx+0x190, one 64-byte TEX block per
  texture).
- **type 1** — texture entry: `{u32 0x30000004, u32 tex index, u32 0x01000000, u32 0x6c044000}`.
  0x6c = GS **TEXA** (inferred): the qword is the CLUT register, patched at load.
- **type 2** — mesh batch: `node+4` = offset **relative to the entry**, `node+12 & 0xffffff` =
  vertex count. Target layout (verified from the loader's fixups):

  | Off | Content |
  |---|---|
  | +0x00 | 0x24-byte header (starts `04 01 00 01 00 00 00 10 5e 40 90 68 …`, fields open) |
  | +0x24 | `count` × **0x2c-byte vertex entries** — float data (positions ~±700 seen); format **open** |
  | then | `count` × 8 B: 4 × s16 small values (0–20) — **bone indices** (inferred: the `s → s*4+10` patch turns them into matrix-array slots for skinning) |
  | then | terminator qword (loader writes `{0, 0x1400, 0x58d, 0x1400}` over `{0, 0x1400, 0, 0x1400}` on disk) |
  | then | batch table: u8 count at +10 (9–16 seen), u8 skip at +14 (3); each batch patches a u64 CLUT pointer at +0x1c (`+= clut_base`, masked 14/15-bit fields = GS CLUTP/CBA, inferred) and per 32-byte entry `u16@+8 → v*4+0x5e`, `u16@+12 += 0x29e` |

  The loader accumulates the GS packet size and writes `(size+15)>>4` back to `node+0` — these
  batches become GS display-list packets at draw time (VU1's job in the original).
- **default** — skipped.

## What the type-2 batches are (verified by raw dump, `build/scratch_chrt12.py`)

The region after the terminator interleaves two things:

- **Setup blocks** starting `04 04 <u8> <u8>` containing GS register qwords (upper byte 0x6c and
  0x20 — TEXA/CLUT registers; the loader's CLUT patch at header+56 targets the 0x20 one, whose
  patched fields match TEXA CLUTP/CBA). Sizes vary (88 / 24 / 8 B seen); the first is 88 B.
- **16-byte vertex records**: `{f32 u, f32 v, u32 vertex_index | 0x8000 (last), u32 k}` — UVs in
  0..1, `vertex_index` < the batch's vertex count (all batches in rec 321 use n = 144), the 0x8000
  bit marks the last record of a run. So **the display list carries the texture coordinates and
  references the 0x2c vertex array by index**; the vertex entries are the skinning input
  (position/normal/weights — exact layout still **open**).

The loader's own fixup framing (32-B "entries" with k at +30 and k × 8-B sub-entries patched
`u16 → v*4+0x5e` / `v += 0x29e`) does **not** cleanly line up with this semantic framing in a static
walk (it would corrupt UV mantissas if applied naively) — resolving it needs runtime evidence
(PCSX2 trace or the VU0 microcode). Open.

## Open questions (next)

1. The 0x2c vertex entry: which floats are position/normal/UV/**weights** (the 4 bone indices per
   vertex are in the separate s16 array, so the weights are likely among the 11 floats)? Compare a
   batch rendered vs. the game's VU0/VU1 microcode (`docs` J3).
2. What the type-0 runs' texture indices map to (TIM2 records? the TEX buffer is filled elsewhere).
3. blk0 (186,880 B, starts `01 00 00 00 00 00 00 40 ee ee …`), blk6 (82,400 B), blk16 (336,112 B)
   of a fighter record: skeleton? motions? textures?
4. The small `CHRTK4 0.002` block (blk9, 736 B) — same loader, different version string?
