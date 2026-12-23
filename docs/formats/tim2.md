# TIM2 texture container (J3)

Status: **verified** by decoding (`core/disc/tim2.cpp`, tests in `t4r_disc_tests`, rendered previews).
The game's readers: section walk `fn @ 0x001EE2D0`, GS texture registers `fn @ 0x001DD110`
(TEX6 fields: log2 of +0x14/+0x16, PSM looked up from +0x13/+0x12 through a table at `gp−0x62f8`).

This is **not** the standard Namco TIM2 (`TIDP`/`TIAG` appear nowhere in the game); it is Tekken 4's own
"TIM2" layout. Do not confuse it with the PS2 SDK TIM2 format.

## Container

| Off | Type | Field |
|---|---|---|
| +0x0 | char[4] | `"TIM2"` magic |
| +0x4 | u8 | version, `4` on the disc |
| +0x5 | u8 | section-start flag; `0` on the disc → sections at +0x10 (the game also supports flag≠0 → +0x80) |
| +0x6 | u16 | image (section) count, ≥ 1 |
| +0x8 | — | 8 zero bytes |
| +0x10 | — | section 0 |

Sections are **size-prefixed**: each section starts with its own total size and the next section follows
immediately (the game walks them with `p += *(u32*)p`, `fn @ 0x001EE2D0`).

## Image section (one texture)

| Off | Type | Field |
|---|---|---|
| +0x00 | u32 | `size` = `hdr` + `data_size` + `clut_size` (verified on every image on the disc) |
| +0x04 | u32 | `clut_size` — CLUT bytes (RGBA32 entries: 64 → 16 colors, 1024 → 256 colors) |
| +0x08 | u32 | `data_size` — pixel bytes = `round_up(w·h·bpp/8, 16)` (verified) |
| +0x0c | u16 | `hdr` — section header length: **48 on every image on the disc** (72/72 scanned 2026-12-08), so the pixel data starts at +48 |
| +0x0e | u16 | CLUT entry count (16 for 4bpp, 256 for 8bpp) |
| +0x10 | u8 | 0 on the disc |
| +0x11 | u8 | CLUT width code (1 on the disc; the game writes `(v−1)<<2` into TEXA) |
| +0x12 | u8 | CLUT format code (3 = RGBA32, via the game's table) |
| +0x13 | u8 | pixel format code: **4 = 4bpp indexed, 5 = 8bpp indexed** (verified by decoding) |
| +0x14 | u16 | width (true pixels, not log2) |
| +0x16 | u16 | height |
| +0x18 | — | 4 bytes, values seen `00 00 30 61` / `02 00 00 00` (unknown) |
| +0x1c…+0x2f | — | 20 more header bytes (unused by the decoder) |
| +`hdr` | — | pixel data, **linear rows** (no GS swizzle — verified by rendering) |
| then | — | CLUT: `clut_size/4` RGBA32 entries (alpha used; 0 = transparent) |

(The earlier model — 16-byte header, pixels at +0x10, a 32-byte tail — fit the size equation but put the
pixels 32 bytes early; a font atlas decoded that way is one cell rotated per row. Corrected 2026-12-08
against `t4flow.py fonts`, whose `16 + hdr` offset renders the atlases correctly.)

**256-colour CLUTs are in GS CSM1 order** (the CLUT format byte +0x12 is 3, without the 0x80 CSM2
bit): within every 32 entries, entries 8–15 and 16–23 are swapped, so index `i` reads CLUT entry
`(i & ~0x18) | ((i & 8) << 1) | ((i & 0x10) >> 1)`. **Verified 2026-12-09** by decoding: read linearly,
the select-screen faces (rec 111) and the menu art (rec 118) come out speckled with wrong colours; with
the swap they match the `character_select` capture's faces. 16-colour CLUTs are unaffected.

4bpp pixels pack **low nibble first**, as everywhere on the GS. **Corrected 2026-12-23**: this said high first, which swaps each pair of pixels. The letters stay readable
that way but their slanted edges zigzag and thin strokes come apart (`INSERT COIN`, `ROUND 1`, the select timer).
Out-of-range indices decode as transparent black.

## Where containers live

- **FF `'TIM2'` records** (243–275, ids `0xF4`–`0x114`): the whole record is one LZ77 stream from byte 0;
  the first flag `0xFF` emits the 7 bytes `TIM2 04 00 01` as literals, so decompressing from 0 yields a
  complete 1-image container (see `docs/formats/data_bin.md`, `core/disc/lz.cpp`).
- **Block-directory records** (386): individual blocks are TIM2 containers (e.g. rec 1 block 0 = 360×671
  4bpp font atlas, block 1 = 96×187 4bpp). `t4tool tex <iso> <rec>` checks block 0.
- The kind-0x19 character path (`fn @ 0x00202D78` case 25) stages two records and walks blocks with
  `fn @ 0x00257D48` + `fn @ 0x001EE2D0`, i.e. the same containers.

## Tools

- `t4tool tex <iso> <rec> [image] [-o dir]` — decode and write PNG (blockdir: block 0's image N).
- Browser: selecting a record with a TIM2 container shows the decoded image 0 (`--select <rec>` for
  headless shots).
