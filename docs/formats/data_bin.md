# `TEKKEN/DATA.BIN` — the asset archive

The whole game's asset set (models, stages, textures, movesets, sound banks, music, FMV) is one
2,695,536,640-byte file at `TEKKEN/DATA.BIN`. It has **no internal index**: the index is a table of
1,121 fixed records inside the program `SLUS_203.28`. The only obfuscation is a reversible flip of each
file's first 4 KiB. There is no archive-level compression.

All facts below were verified on the NTSC-U v1.00 disc (SHA-256 `b905a1f7…`, see
`docs/REVERSE_ENGINEERING.md`). Scratch scripts live in `build/` (gitignored); the commands that produced
each number are given. Prior art that pointed here: Chandler Snively, *Tekken 4's 2.7 GB archive keeps its
index in the executable*, Quana Labs QL-0014 (CC BY 4.0); every claim was re-derived here independently.

## Disc placement (verified: `build/scratch_data_bin_head.py`)

| Item | Value |
|---|---|
| `TEKKEN/DATA.BIN` first sector (LBA) | 401 |
| size | 2,695,536,640 bytes = 1,316,180 sectors |
| last sector + 1 | 1,316,581 = the LBA of `SLUS_203.28` (the file fills the gap exactly) |

The program never looks the file up by name: it reads **absolute disc sectors `401 + lba`** through the IOP
(see "How the game reads it" below).

## The index table (verified: `build/scratch_index.py`)

The index sits in the program's `.data` at **vaddr `0x00313390`**: 1,121 records of 16 bytes, preceded at
`0x00313380` by a sentinel record `{lba 0, size 0xFFFFFFFF, check 0xA6E7943D, id_lo 0, id_hi 0xFFFF}`.

Record layout (little-endian):

| Off | Type | Field | Meaning |
|---|---|---|---|
| +0x0 | u32 | `lba` | first sector, counted from the start of DATA.BIN (disc sector = 401 + lba) |
| +0x4 | u32 | `size` | file size in bytes; 0 = empty slot |
| +0x8 | u32 | `check` | 32-bit sum of the file's decoded whole words (see Decode) |
| +0xC | u16 | `id_lo` | record number + 1 (verified: holds for all 1,121 records) |
| +0xE | u16 | `id_hi` | record number + 1, or `0xFFFF` for a file stored raw |

Verified properties of the stock table:

- 663 records non-empty, 458 empty; 346 records are raw (`id_hi == 0xFFFF`, e.g. 2–4 and 47–74).
- Non-empty records are contiguous with **no gaps and no overlaps**, and the last one ends at sector
  1,316,180 — the file's exact size.
- Record 0: lba 0, size 38,942,720 (content unknown, high entropy). Record 1120: lba 1,315,479, size
  1,435,648 (also unknown).

## Decode and checksum (verified: `build/scratch_checksum.py` → `ok=663 fail=0 empty=458`)

For a record with `id_hi != 0xFFFF`, the first `min(size / 4, 1024)` 32-bit words are stored as

```
w_stored = (id_hi - 1) - w          (self-inverse: w = (id_hi - 1) - w_stored)
```

Everything from the first 4 KiB on is stored plain. Records with `id_hi == 0xFFFF` are stored raw
throughout. `check` is the 32-bit sum of the first `size / 4` **whole words** of the decoded file; all 663
non-empty records pass.

The game's decode loop is at **`0x00215008`–`0x00215050`** (inside the read thread `0x00214CB8`): it writes
`*p = ~*p + id_hi` over `min(size >> 2, 0x400)` words when `id_hi` as a signed short is ≥ 0, then sums
`size >> 2` words and compares against `check`; a mismatch fails the load with status −4. The game decodes
and checks only its load types 0 and 1 (the code also admits type 10, which is never queued); raw records
skip both.

## How the game reads it (verified in Ghidra)

- Read thread: `fn @ 0x00214CB8` (run from main), request slots at `0x01CC8F80` (48 slots). It indexes the
  table as `0x00313380 + (record + 1) * 0x10`.
- Sector reads go through `fn @ 0x00223360(lba, buffer, size, priority)`: SIF RPC **command `0x200`** on
  client `0x1CCA440`, in-buffer 16 bytes `{lba, buffer, size, priority}`, out-buffer 32 bytes. No
  filesystem lookup; the IOP reads `401 + lba` directly.
- The IOP-side driver is not in `IOPRP243.IMG` (verified: no Namco strings there). At boot, `fn @ 0x00214678`
  inflates a 0x2E3B00-byte image embedded in the ELF (`fn @ 0x00197CC8`, LZ77-style) and bitwise-inverts it
  before loading it to the IOP — inferred: this is the Namco IOP sound/IO driver that services command 0x200.
- Asset code asks for "file N of kind K" via the resolver `fn @ 0x00196F98` and a 71-entry table of
  16-byte rows at **`0x00309760`** (`{mode, ?, group, kind}`; full semantics still open).

## Block directory container (verified: `build/scratch_blockdir2.py`, `core/disc/data_bin.cpp`)

386 records start with a block directory (the game's accessor is `fn @ 0x00257D48`: `base + word[2i+1]`):

| Off | Type | Field |
|---|---|---|
| +0x0 | u32 | `count` (1..64) |
| +0x4 + 8i | u32 | block `i` offset from the record base |
| +0x8 + 8i | u32 | block `i` size |

**Verified on all 386 records:** every block fits inside the record and the blocks are contiguous
(block `i` ends exactly where block `i+1` starts; the directory is padded to a multiple of 16 bytes
before the first block). `t4tool blocks <iso> <rec>` lists them.

## Compression: Namco LZ77 (verified: `core/disc/lz.cpp`, tests `t4r_disc_tests`)

33 records (243–275, ids `0xF4`–`0x114`) are **FF 'TIM2' archives**: one LZ77 stream from byte 0. The
first flag byte `0xFF` emits the 7 bytes `"TIM2" 04 00 01` as literals, so decompressing from 0 yields a
complete 1-image **TIM2 container** (docs/formats/tim2.md) — the `0xFF` prefix is the "compressed" marker
and the rest of the header is the container's own. The stream is the same LZ77 the game uses for the IOP
driver image embedded in the ELF at `0x002E3B00` (routine `fn @ 0x00197CC8`):

- flag byte, LSB first; `0` = end of stream, `1` = empty (next flag); otherwise the bits **below the
  highest set bit** (which is a stop sentinel) are chunk kinds: `1` = literal byte; `0` = match token,
  2 bytes **big-endian**: distance = low 11 bits (0 means 2048), count = high 5 bits (0 means 32),
  copying count bytes from `out[len − distance]` (overlap allowed).
- **Verified:** decompresses the IOP image to 236,096 bytes consuming exactly `0x1C670` input bytes,
  and all 33 FF 'TIM2' archives consume exactly to the record end (e.g. rec 243: 52,028 → 77,232 bytes,
  output starts `"TIM2"`); every one parses as a TIM2 container and its image decodes.
- Open question: a few matches near a stream's start reach before the output start (the game reads
  adjacent memory; ≤ 7 matches, < 100 bytes, all in the first ~500 output bytes, same pattern in every
  archive). We model those reads as zeros (the PS2 heap is zero on first touch).

**d5 streams (verified: `build/scratch_d5c.py`, all 75 pass):** the 75 records starting
`D5 00 38 01` (279, 281, … odd — the character models) are the same LZ77 **from offset 0**, ending
0–3 bytes before the record end (sector padding). Decompressed output has entropy ≈ 3.8 and starts
`00*8 14 00 00 00 …`; the game's kind-0x19 path (`fn @ 0x00202D78` case 25 → `fn @ 0x0019FA08`) parses
it as a `0x1a0`-byte header plus block refs (via `fn_00257D48`) with GS-VRAM fixups. Container spec: open.

## What the records hold (verified: `build/scratch_magic.py`, `build/scratch_chrt.py`)

| Records | Content |
|---|---|
| 47–74 | the 27 FMV videos (record 59 empty), raw MPEG-2 program streams (`00 00 01 B3`), 2,104,741,888 bytes = 78.08 % of the archive |
| 276–278 | music streams, raw headerless stereo PS-ADPCM, 0x200-byte L/R interleave, 44.1 kHz ([specs/sound.md](../specs/sound.md)) |
| 2, 3, 113–115, stage groups 991–1051, character groups | sound banks: raw headerless PS-ADPCM; sample tables in the program at `0x0031B190` ([specs/sound.md](../specs/sound.md)) |
| 243–275 | FF 'TIM2' LZ77 archives → TIM2 texture containers (docs/formats/tim2.md) |
| 279–894 | fighter files; decoded files contain the `CHRTK4` chunk magic (e.g. record 873 at +0x2190) |
| 0, 1120 | unknown, high entropy |

A decoded file starts with a block directory: `u32 count`, then per block `{u32 size?, u32 offset}` from
the file base (matches the game's accessor `fn @ 0x00257D48`: `base + base[i * 2 + 1]`). The `CHRTK4 `
string the game compares against is at `0x00356990` (version text `  0.003` at `0x00356998`); nearby
3-letter tags `ST ND RD TH AAA SEX SOB AUM ASS` (`0x0035692C`–`0x00356973`) are asset-type tags (inferred).

## Unknowns

- Contents of records 0 and 1120.
- The full kind→record mapping semantics of the resolver table at `0x309760`.
- Per-file formats inside the archive (each gets its own format doc: models, stages, movesets, banks…).
