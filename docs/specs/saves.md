# Memory-card saves (J6)

Status: **first pass, 2026-12-08; system data decoded and checked against a real card the same day.** This spec covers the three kinds of save file (system data, replays,
personal combos): their directory and file names, sizes, icons and titles, the job runner that writes them, and
what the system data contains as far as it is known. Addresses are `SLUS_203.28`'s. The PS2 memory-card format
itself (icon.sys, directory entries) is Sony's and is only referenced here.

Markers: **verified** (with the command or capture), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py slots   "/game/SLUS-20328 (1.00).iso"      # slots 115-118
docker/dev.sh python3 -I tools/flow/t4flow.py options "/game/SLUS-20328 (1.00).iso"      # the options block
docker/dev.sh python3 -I tools/flow/t4flow.py state   "/game/SLUS-20328 (1.00).iso" build/flow/ko_match1_ee.bin
docker/dev.sh python3 -I tools/flow/t4flow.py card    build/flow/Mcd001.ps2 [outdir]          # list/extract
docker/dev.sh python3 -I tools/flow/t4flow.py sysdata build/flow/Mcd001.ps2 build/flow/story_intro_law_ee.bin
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

## 5. The system data file (verified against a real card)

The card image was saved by the game under PCSX2 (`saves/Mcd001.ps2`, the user's own; copy it to `build/flow/`).
`t4flow.py card` lists exactly one directory, `BASLUS-20328Tekken-4`, holding `icon.sys` (964 bytes),
`system.ico` (15,504) and `BASLUS-20328Tekken-4` (50,176). This confirms §1 and §3. (verified)

### 5.1 Scrambling and check (verified: Ghidra `fn 0x0022D108` save, `fn 0x0022D5C0` load; `t4flow.py sysdata`)

On save (card driver state 0x16), the 0xC400-byte buffer `p` is filled (§5.2) and then:

1. `p[0] = −(p[1] + … + p[0xC3FF]) mod 256`, so that all bytes sum to 0 mod 256.
2. In place, for i = 1 … 0xC3FF: `c[i] = (p[i] + 5·c[i−1] + 1) mod 256`, with `c[0] = p[0]`.

Load reverses step 2 (`p[i] = c[i] − 5·c[i−1] − 1`). It then requires the byte sum to be 0 and the u32 at
+1 to be 0xC400. If either check fails, the load is refused (the job sets its error flag). Otherwise it copies
the blocks back into RAM. The card's file passes both checks.

### 5.2 Layout of the plain buffer

| Off | Size | Contents | RAM source (copied verbatim) |
|---|---|---|---|
| +0x0000 | 1 | checksum byte (§5.1) | — |
| +0x0001 | 4 | u32 0xC400 (unaligned) | — |
| +0x0005 | 0x88 | options and progress block (menus.md §3.1) | `0x0036C2B8` (`fn 0x001E2050`, ported: `options_block_ptr`, diff test `options_block_ptr`) |
| +0x008D | 0x2820 | rankings (§5.3) | `0x0036C5F8` (`fn 0x001EA970`) |
| +0x28AD | 0x164 | block C: 7 words + 19 × 16-byte per-character rows (inferred: play counters; reset by `fn 0x001EA980`) | `0x0036EE28` (`fn 0x001EAB50`) |
| +0x2A11 | 0x3C00 | block D: 20 × 0x300 bytes (reset by `fn 0x001B2280`; it changes during fights in the captures) | `0x0035B240` (`fn 0x001B22D8`) |
| +0x6611 | 0xC8 | table E, inside the program's `.data`; written back on load | `0x002CF560` |
| +0x66D9 | 0x5D27 | unused: zero in the card's file | — |

The file decoded from the card equals RAM in all five blocks for the `story_intro_law` capture (0 differing
bytes). The other captures differ only in a few option bytes and in block D, because they were taken in other
sessions. In this card's file, blocks C, D and E are all zero. (verified, `sysdata … story_intro_law_ee.bin`)

### 5.2.1 Unlock bits (verified, Ghidra `fn 0x001EC350`/`0x001E2FA0`/`0x001E2F80`/`0x001EC0A0`)

The per-file table's progress unlock (`+0x18 == 0x001EC350`) tests one bit of the options/progress
block: `byte(block + 0x60 + char id) & (1 << costume)`, where the char id is the file table `+0x00`
and the costume is `+0x02` (`fn 0x001EC0A0` returns `(block + off + 0x60) & mask`). The `always`
(`0x001E2C88`) and `never` (`0x001E2C80`) entries are constant 1 and 0. The user's card has all of
`+0x60..+0x71` zero, matching the `?` tiles in the select captures. (verified)

### 5.2.2 Unlock chain on a ladder clear (verified, Ghidra `fn 0x001E9668`/`0x001EC248`/`0x001EC100`; `t4flow.py` reads of the tables)

When the last fight of a ladder is won (`fn 0x001E9668`, counter `+0x30` reaches the ladder size), the
game runs `fn 0x001EC4B0` (a `+0x48` costume-group flag), `fn 0x001EC248` (below) and the stats hook
`fn 0x001EAB28`, then the ending (`fn 0x00197A18(0x14)`). `fn 0x001EC248(file)` with `cid` = the file's
char id:

1. The chain table at `0x0030F7E8` (23 x 12: `{u32 i0, u32 list, u32 slot}`): if `i0 != 0`, apply the
   3-byte entries at `list` (type 0 → `byte(+0x60+char) |= mask`; type 1 → bit `arg` of the u64 at `+0x58`).
   Only XIAOYU/CHRISTIE/VIOLET/STEVE have these (their own extra costumes / a `+0x58` flag).
2. If bit `cid` of the u64 at `+0x40` (cleared-with) is unset: set it; `slot = chain[cid].slot`; if
   `slot != 9` and bit `slot` of the u64 at `+0x50` is unset: set it and apply the list at
   `0x0030F7A0 + slot*8` (`{count, ptr}` of 3-byte entries).

The nine slot lists: 0 JIN, 1 VIOLET, 2 NINA, 3 LEI, 4 BRYAN, 5 JULIA, 6 KUMA, 7 HEIHACHI (+ VIOLET
costumes 2/3, mask 12), 8 COMBOT — each with mask 3 (costumes 0 and 1). The chains (`cid → slot`):
YOSHIMITSU→4, NINA→3, HWOARANG→0, XIAOYU→6, KAZUYA→0, VIOLET→8, STEVE→2; every other char (and the
two shared-list chars) has `slot = 9` (no chain). So clearing Arcade with KAZUYA or HWOARANG unlocks
JIN, with STEVE unlocks NINA, with NINA unlocks LEI, with YOSHIMITSU unlocks BRYAN, with XIAOYU
unlocks KUMA, with VIOLET unlocks COMBOT. (verified)

### 5.3 Rankings (layout verified; which mode owns each table inferred)

Every entry is 12 bytes: `{char name[4] (three letters + NUL), u32 character file, u32 value}`. There are 19
character rows in select order c = 0…18 (§ modes.md 4.1). The defaults use the first three letters of the
character's name and its costume-0 file.

| Off in block | Shape | Order (from the insert routine) | Default value | Inferred mode |
|---|---|---|---|---|
| +0x0000 | 19 × 20 | lower first (`fn 0x001EA288` ranks) | 356,400 (99:00.00 at 60 Hz) | Time Attack best times |
| +0x11D0 | 19 × 20 | higher first (`fn 0x001EA330` inserts) | 7 | Survival win counts |
| +0x23A0 | 19 × 4 | lower first (`fn 0x001EA4C0`) | 10,800 (3:00.00) | a per-character best time (unknown mode) |
| +0x2730 | 1 × 20 | higher first (`fn 0x001EA650`) | 30,000 | Tekken Force score (defaults cycle the 10 starting characters) |

- An insert shifts the lower entries down and records the new place in `0x0036EE18` (flag), `0x0036EE1C`
  (character) and `0x0036EE20` (rank). The name entry screen (mode 9) then fills in the name.
- Inferred from the comparison directions and the defaults: the mode labels, and the time unit (frames).

## 6. Ruled out / next

- Ruled out: the encoded file appears in no RAM capture (searched 18 dumps). The scrambling happens in the
  buffer right before the write (§5.1), and the buffer is overwritten afterwards.
- Next:
  - a card holding a replay and a combo, to check the replay key (§2) and get their payload sizes;
  - captures after a Time Attack/Survival record, to confirm the ranking table owners and units;
  - the meaning of blocks C, D and E;
  - the job runner's start states 0x16/0x1A. In the card driver (`fn 0x0022E040`, state word `0x01CD53AC`),
    driver state 0x16 scrambles and writes and 0x19→0x1A reads and unscrambles. Those are the driver's own
    states, not the job's, and which job states reach them is unknown.

## 7. The driver and the jobs, whole (verified: `card_driver`, `card_states`, `card_sessions`)

Port: `src/fight/card.*`, `src/fight/card_jobs.cpp`; the PC's side `src/save/memory_card.*`.

### 7.1 The driver, `0x22E040`, once a frame late in the main loop

State at `0x1CD53A0`: +8 the library's command in flight, +0xC state, +0x10 next state, +0x50 formatted, +0x54 result, +0x64 raw status,
+0x84 request, +0x88 busy, +0xB0 path. The request is at `0x1CD5850`. `0x22ED20` resets it. With a command in flight it asks the library
(`0x294E80`) and goes on when the command has ended; else it takes the step of its state.

### 7.2 The jobs, `0x2315F8`, once a frame early in the tail

- `0x1CD58C0`: +0 state (0 none; 89 states, table `0x31F768`), +1 busy, +2 result (1 done, 2 refused), +3 auto save off, +4 status, +8 raw
  status, +0xC next state, +0x10 delay, +0x18 icon type, +0x1C folder, +0x5C file, +0x9C title, +0xE0/+0xE4 buffer and size, +0xE8..+0xF0
  the listing, +0x140 the replay's mark, +0x180 pads that may answer, +0x190 the box.
- `0x231730` tells whether a job runs. The start's mode 0 (`0x229C38`) waits for the files, starts the load `0x231B70`, waits for it, then goes to the notice.
- Messages are lines of resource 0x5F (0x60 and 0x61 in other languages). The box's panel is a plain rectangle in packet list 2 (`0x1D00E80`, pointer
  `0x1D40E88`), its texts are in the text queue.
- A replay can be saved once the Theater is unlocked (byte `0x36C32D`): SELECT at the end of the last round (`0x1BD3F0`), then `0x19C900`.
- Playback: `0x19BCA8` rewinds the round's inputs and puts back the stage's breakables, `0x19BC88` the seed. `0x19C028` gives a fighter's input for the frame: entries
  of 4 bytes, +0 buttons, +2 frames it lasts, +3 presses it adds. The end of the list sets `0x2AC860`.

### 7.3 The folder on the PC

Folders and files as on the card. A character that a file system may refuse is written `%XX`. A file is written beside its name (`.part`) and
renamed when it is closed. The files' contents are the console's own; loading one here from a real card is checked only for system data (§5).
