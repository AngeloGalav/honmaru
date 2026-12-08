# Memory-card saves (J6)

Status: **first pass, 2026-12-08.** This spec covers the three kinds of save file (system data, replays,
personal combos): their directory and file names, sizes, icons and titles, the job runner that writes them, and
what the system data contains as far as it is known. Addresses are `SLUS_203.28`'s. The PS2 memory-card format
itself (icon.sys, directory entries) is Sony's and is only referenced here.

Markers: **verified** (with the command or capture), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py slots   "/game/SLUS-20328 (1.00).iso"      # slots 115-118
docker/dev.sh python3 -I tools/flow/t4flow.py options "/game/SLUS-20328 (1.00).iso"      # the options block
docker/dev.sh python3 -I tools/flow/t4flow.py state   "/game/SLUS-20328 (1.00).iso" build/flow/ko_match1_ee.bin
docker/ghidra.sh decompile 0x002318E0 0x002319F8 0x00231D08 0x0022CDA8              # reading only
```

## 1. Save kinds

| Kind | Directory name | Title (icon.sys), Japanese / other languages | Payload | Icon | Status |
|---|---|---|---|---|---|
| System data (type 3) | **`BASLUS-20328Tekken-4`** (prefix `0x0031F480` + `0x0031F490`, format `"%s%s"`) | `鉄拳４システムデータ` / `ＴＥＫＫＥＮ　４` (table `0x0031F370`, by language) | resource 0x99, **0xC400 = 50,176 bytes** | `system.ico` | verified (Ghidra `fn 0x002318E0`) |
| Personal combo | **`BASLUS-20328TechNN`** (`"%s%s%02d"`, prefix + `Tech` + two digits) | `鉄拳４コンボデータ` / `ＴＥＫＫＥＮ　４` + `ＣＯＭＢＯ：` + the character's full-width name (`fn 0x00231858`) | unknown size | `combo.ico` | verified (Ghidra `fn 0x002319F8`) |
| Replay | **`BASLUS-20328` + an 8-character key** (§2) | `鉄拳４リプレイデータ` / `ＴＥＫＫＥＮ　４` + P1 name + `ＶＳ` + P2 name (`fn 0x002317A8`, format `"%s%s%s%s"`) | a 0x40-byte header + data, size unknown | `replay.ico` | verified (Ghidra `fn 0x00231D08`, `0x001EDE28`) |

- Each title table holds 3 rows of 12 bytes, one per language (`fn 0x00197C80`):
  `{u32 second-line offset, char *title, char *joiner}`. The offsets are 0x14 for the Japanese row and 0x10 for
  the others: the icon.sys byte offset where the title's second line starts (inferred, from the icon.sys
  convention). Tables: replay `0x0031F3B8`, combo `0x0031F438`, system `0x0031F370`. (verified, table dump)
- The **replay listing** (`fn 0x00231EB0`) searches the card for `BASLUS-20328*`, so every Tekken 4 directory
  shares the prefix. (verified, string xref)
- No save names a PAL or JP product code: NTSC-U only. (verified, strings)

## 2. Replay key (verified, Ghidra; field meanings inferred)

`fn 0x001EDE28` reads the console clock (`fn 0x00222940` / `0x00296380`, inferred `sceCdReadClock`: bytes
second, minute, hour, _, day, month, year) into the replay header's bytes +1…+6. It then packs a 64-bit key:

| Bits | Width | Source (header byte) | Inferred meaning |
|---|---|---|---|
| 45–50 | 6 | +1 | seconds |
| 39–44 | 6 | +2 | minutes |
| 35–38 | 4 | +3 mod 12 | hour mod 12 |
| 28–31 | 4 | +5 | month |
| 23–27 | 5 | +4 | day |
| 32–34 | 3 | +6 | year |
| 20–22 | 3 | +0x11 (through `fn 0x001EDDD0`) | game kind group |
| 19 | 1 | +0x10 | flag |
| 0–4 | 5 | +0x12 | stage |
| 5–11 | 7 | +0x13 | P1 select/file |
| 12–18 | 7 | +0x14 | P2 select/file |

The clock bytes are BCD-converted by `fn 0x0022B040` before packing. The key is written as **8 characters**:
the first is `key mod 91` and the key is divided by 91; each of the next seven is `key mod 92` and the key is
divided by 92. Each digit indexes the 92-character alphabet at `0x0030FBA8`, which is printable ASCII without
`*`, `/` and `?` (the characters a memory-card name cannot hold), in this order:
`` !"#$%&'()+,-.0123456789:;<=>@ABCDEFGHIJKLMNOPQRSUVWXYZ[\]^_`abcdefghijklmnopqrstuvwxyz{|}~T``.
The 8 characters go after `BASLUS-20328` at header +0x20 (`fn 0x0022B1C0` is a Shift-JIS-aware string copy).
(verified, Ghidra and alphabet dump)

## 3. Icons (verified, `t4flow.py slots` + Ghidra `fn 0x0022CDA8`)

`fn 0x0022CDA8(type, …)` writes the `icon.sys` and the icon file of a save, using templates from DATA.BIN:

| File | Size | Record (slot) |
|---|---|---|
| `icon.sys` | 0x3C4 = 964 | 22 (slot 115) |
| `system.ico` | 0x3C90 = 15,504 | 23 (slot 116) |
| `replay.ico` | 0x3C2A = 15,402 | 24 (slot 117) |
| `combo.ico` | 0x3C72 = 15,474 | 25 (slot 118) |

The record sizes equal the file sizes. The icon type (1 system, 2 replay, 3 combo) selects the icon file. Only
the title in the `icon.sys` template is replaced. (title patch verified; the other icon.sys fields are left as in
the template, inferred)

## 4. The job runner

All card I/O goes through one state machine: `fn 0x00231AB0(job 0x01CD58C0, start state, timeout)`, which is
stepped every frame by the card driver `fn 0x0022E040` (that driver also fetches the resources 0x99, 0x9B–0x9D).
Start states by caller (verified, Ghidra):

| Caller | Start state | Use |
|---|---|---|
| `fn 0x00231B70` | 0x1E | boot: check the card and load the system data (mode 0) |
| `fn 0x00231B00` | 0x25 | autosave of the system data |
| `fn 0x00231BC0` | 0x0E | (inferred) manual load |
| `fn 0x00231C18` | 9 | (inferred) manual save |
| `fn 0x00231C68` | 0x16 | unknown |
| `fn 0x00231CB8` | 0x1A | unknown |
| `fn 0x00231D08` | 0x34 | replay save |
| `fn 0x00231FA8` | 0x4F | combo save |
| `fn 0x00231EB0` | — | replay listing (`BASLUS-20328*`) |

The job holds the directory name at +0x1C (copied with `"%s"` from +0x5C), the title at +0x9C, the second-line
offset at +0xDC, and the data pointer and size at +0xE0/+0xE4. The port is selected by the bit mask at +0x180.
(verified, Ghidra `fn 0x00231970`) The libmc functions are at `0x00294440`–`0x002951AC` (labelled by
`tools/re`, `sceMcUdCheckNewCard` among them).

## 5. What the system data holds

| Fact | Status |
|---|---|
| The payload is the 0xC400-byte resource 0x99 buffer. | verified |
| The options block `0x0036C2B8` (menus.md §3.1: options, button maps, display, autosave, the THEATER flag at +0x75, the progress bits used by the unlock functions) and the ladder state right after it (`0x0036C578`, `0x0036C5A0`) are the game's persistent state. | verified (layout); inferred that they are what is saved |
| The records/ranking tables shown in mode 0xB/9 (best times, survival counts, `1ST`…`20TH` names) are saved too. | inferred |
| The routine that serializes the block into the 0xC400 buffer, and the buffer's layout (header, checksum). | **unknown**: not found by xrefs to `0x0036C2B8` (the ten referencing functions are option getters/setters and resets: `fn 0x001E1A20`, `0x001E1E88`, `0x001E1F98`, `0x001E2050`…`0x001E22B8`) |

## 6. Ruled out / next

- Ruled out: a block copy from `0x0036C2B8` into the save buffer inside the card routines. No routine in
  `0x0022E040`–`0x00232000` references the block's address. The serializer goes through a pointer (inferred:
  `fn 0x001E2050` returns the block's address).
- Next: a PCSX2 memory-card image (`.ps2`) holding a Tekken 4 save, to decode the 0xC400 layout against a
  capture of `0x0036C2B8`; the combo save's payload size; and the meaning of states 0x16/0x1A.
