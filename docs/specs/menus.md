# Menus and 2D screens (J6)

Status: **first pass, 2026-12-08.** This spec covers how the front-end screens are built, the main menu, the
options pages and the bytes they edit, the 2D resources in DATA.BIN, and the `2DL` layout block. The mode
machine behind the screens is in `modes.md`, text and fonts are in `text.md`, and memory-card screens are in
`saves.md`. Addresses are `SLUS_203.28`'s.

Markers: **verified** (with the command or capture), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py menu    "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py options "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py slots   "/game/SLUS-20328 (1.00).iso" [build/flow/<save>_ee.bin]
docker/dev.sh python3 -I tools/flow/t4flow.py survey  "/game/SLUS-20328 (1.00).iso" 100-121
docker/dev.sh python3 -I tools/flow/t4flow.py layout  "/game/SLUS-20328 (1.00).iso" 118 1
```

## 1. What draws the menus

| Fact | Status |
|---|---|
| The front end is **2D**: textured GS sprites (TIM2 pictures from DATA.BIN) plus program text (text.md). No MAPTK4 model record is bound to any front-end resource slot (slots 76–107 are all TIM2/2DL/text records, §4). | verified (`t4flow.py slots`, `survey`) |
| The title and attract **movies** are MPEG streams played by mode 8 (modes.md §3). Menus are not movies. | verified (Ghidra: `fn 0x00227BD8`, `0x00228580`) |
| Every screen handler is driven by a **step descriptor**: a list of `{condition fn, action fn}` pairs. `fn 0x001E0688(list)` installs it at `0x003564C0`, `fn 0x001E0630` runs the current pair each frame, and the list advances when the condition returns non-zero. Fades, waits and sprite reveals are steps. | verified (Ghidra) |
| Simple screen sprites are queued by `fn 0x001F0198(item, ?, x·16, y·16, z)` into resource 0x76 (at most 8 per frame). `x·16`, `y·16` are GS 1/16-pixel units relative to the drawing offset. On the title, the logo is item at (0x1500, 0xE00), i.e. (336, 224), and the two `PRESS START` items are at (0x1480, 0x16E0) and (0x1400, 0x1980). | verified (Ghidra: mode 5 handler `fn 0x001E1208`) |
| The sprite bank is loaded by `fn 0x001F0258` → `fn 0x00201AD0(slot 76, …)`: slot 76, kind 42, **record 103** (8,008 bytes, header `df 04 00 00 00 30 18 04`). Its format is **unknown**. Record 238 begins with the same header family. | verified (slot binding); format unknown |

## 2. Main menu (mode 2, `fn 0x001E0AA0`)

`fn 0x001E0968` copies the 11-entry table at `0x0030D4C8` (0x1C bytes each) to `0x0036C150` and stores the
count at `gp−0x52DC`. Entry: `{char *name, u8 kind, u8 needs two pads, u16 description slot, s32 ids[5]}`.
`ids[0]` is the record-6 description index (text.md §7). The other four (100+i, 200+i, 400+i, 500+i) are
**unknown** (inferred: menu-sprite or help ids). (verified, `t4flow.py menu`)

| # | Name | Kind → action | Notes |
|---|---|---|---|
| 0 | STORY BATTLE | 2 | |
| 1 | ARCADE | 0 | the help text says the 1P-side button switches it to Time Attack |
| 2 | VS BATTLE | 3 | needs two pads |
| 3 | TEAM BATTLE | 4 | |
| 4 | SURVIVAL | 6 | |
| 5 | PRACTICE | 7 | |
| 6 | TRAINING | 8 | |
| 7 | TEKKEN FORCE -ASSAULT- | 9 | goes through the memory-card states first (saves.md §4) |
| 8 | OPTIONS | 11 | → mode 3 |
| 9 | THEATER | 12 | → mode 0xD; listed only when options-block byte `+0x75` is set (`fn 0x001EC490` — ported: `options_theater_flag`, diff test `options_theater_flag`) |
| 10 | TIME ATTACK | 5 | not a separate menu row (ids[1] = −1): reached from ARCADE |

- A kind below 9 calls `fn 0x001DD7F8(kind, pad mask)`, which starts the game kind (modes.md §2). (verified,
  Ghidra)
- Input (state 3): the cursor moves by press-edge bits 14 − 12 (down − up) of the word at `−0x6b48`;
  confirm is that word `& 0x8F0` — the face-button bits plus Select and Start (bit 11 = Start,
  input.md) — so **any face button or Start confirms**, and the choice launches `fn 0x001E2138`.
  (verified, Ghidra `fn 0x001E0AA0`; bit names inferred per input.md)
- Leaving the menu idle for **0x1E1 = 481 frames** sets sub-state 9 and calls `fn 0x00196F60(1)`, which returns
  to the attract loop. (verified, Ghidra)

## 3. Options (mode 3)

15 pages at `0x002B9DF0`, 0x18 bytes each: `{item *items, u8 count, three u32 of packed u16 pairs (inferred: box position and size, e.g. 0x0032/0x0078), char *title (SJIS)}`. Items
are 0x18 bytes: `{u8 *target, fn on change, u32 default, char *label, u16 shape, char **choice names}`. In
`shape`, the low byte is the item type (1 = submenu, 3 = choice, 4 = slider, 6 = display adjust, 8 = page link,
9 = DEFAULT, 10 = EXIT); the high byte is the number of choices. `fn 0x001E15D0(page)` resets every target of a
page to its default. (verified: `t4flow.py options`, Ghidra `fn 0x001E15D0`)

### 3.1 The options block `0x0036C2B8`

The bytes the options pages edit. `ko_match1` holds the defaults. (verified, `t4flow.py options` + `state`)

| Off | Option | Default | Choices |
|---|---|---|---|
| +0x00 | DIFFICULTY LEVEL | 1 | 5 |
| +0x01 | FIGHT COUNT (rounds) | 1 | 5 |
| +0x02 | ROUND TIME | 2 | 6 |
| +0x03 | GUARD DAMAGE | 0 | 2 |
| +0x04 | CHARACTER SELECT CURSOR | 0 | 2 |
| +0x05 | QUICK SELECT | 0 | 2 |
| +0x06 | SPEAKER OUT | 1 | 2 (stereo/mono; change fn `0x002252D8`) |
| +0x07 | BGM VOLUME | 10 | 11 (fn `0x00225288`) |
| +0x08 | SE VOLUME | 10 | 11 (fn `0x00225250`) |
| +0x09 / +0x0A | VIBRATION 1P / 2P | 0 | 2 |
| +0x0B–0x12 | 1P button map: L2 R2 L1 R1 then the four face buttons | 0 0 0 0 2 4 3 1 | 11 |
| +0x13–0x1A | 2P button map | same | 11 |
| +0x1B–0x22 | 1P button map, second set (pages 13/14) | 0 0 11 12 2 4 3 1 | 13 |
| +0x23–0x2A | 2P button map, second set | same | 13 |
| +0x2B | DISPLAY (ADJUST DISPLAY) | 0 | 6 (fn `0x001E2520`) |
| +0x32 | AUTO SAVE | 0 | 2 |
| +0x75 | THEATER unlocked | — | flag |

- Inferred: the second button map, with 13 choices (two extra actions on L1/R1), is the Tekken Force layout.
  Unknown which mode reads it.
- `fn 0x001E1E88` resets all 15 pages and clears the bytes `+0x35–0x39` and `+0x78–0x81` (inferred: progress
  counters). `fn 0x001E1F98` applies the current values: sound, display and the pad maps. (verified, Ghidra)
  The byte `+0x39` (`0x36C2F1`) has getter `0x1E2248` (ported: `flow_get_36c2f1`, diff test
  `flow_get_36c2f1`) and a set-to-1 helper `0x1E2258`.
- Page 0 (OPTIONS) links GAME OPTION, SOUND OPTION, CONTROLLER SETUP, RECORDS, ADJUST DISPLAY,
  MEMORY CARD (PS2) and EXIT. Page 6 (MEMORY CARD) holds LOAD (`fn 0x001E2C60`), SAVE (`fn 0x001E2C40`) and
  AUTO SAVE. (verified)

## 4. Front-end resources (resource slots 57–119)

The slot table `0x002C1148` (120 × 0x54) binds a slot to a resolver kind (`+2`) and a file number (`+0x14`). For
kind type 0, record = `row − 1` with `row = resolver a + file` (modes.md §6). (verified, `t4flow.py slots`;
the bindings also match the requests captured in `ko_match1`)

| Slot | Kind | Record | Content (`survey`) |
|---|---|---|---|
| 57–59 | 31–33 | 18, 20, 21 | small TIM2 sets |
| 60 | 35 | 2 | common bank |
| 61, 63 | 36, 38 | 4, 5 | 5 = five 96×96 TIM2 |
| 62 | 37 | 16 | |
| 64–73 | 39, files 0–9 | 6–15 | **text records** (text.md §7) |
| 74 | 40 | 17 | 23 8×8 TIM2 + `2DL` |
| 75 | 41 | 1 | **font atlases** (text.md §5.2) |
| 76 | 42 | 103 | screen sprite bank (§1) |
| 77 | 43 | 1096 | menu parts; block 0 is a 360×32 digit strip `∞ : 0–9` (verified, `t4tool tex … 1096`) |
| 78 | 44 | 1097 | 24 × 128×18 TIM2 |
| 79 | 45 | 240 | 24 × 128×18 TIM2 |
| 80–89 | 46–55 | 109, 110, 117, 111, 239, 112, 242, 238, 1098, 241 | title/menu pictures, plates, portraits, faces, screens (§5) |
| 90–92 | 56 | 243 | LZ TIM2 faces |
| 93, 94 | 57, 58 | 105, 116 | 105: unknown 3.2 MB format |
| 95 | 59 | 19 | |
| 96–98 | 60–62 (type 3) | 120, 118, 119 | backgrounds + `2DL`, `CAPT` |
| 99–107 | 63 (type 4: `row = 1110 + file`) | 1109, 1113–1119, 1110 | 432×32 strip sets + `2DL` |
| 108 | 64 (type 5) | 1101 | 80×80 set + `2DL` |
| 109, 111 | 65 (type 6) | 1099 | 44 × 56×56 + `2DL` |
| 110 | 34 | 1095 | 64×64 |
| 112 | 66 | 107 | |
| 113 | 67 | 108 | |
| 114 | 68 | 1112 | |
| 115–118 | 69, files 0–3 | 22–25 | memory-card icon templates (saves.md §3) |
| 119 | 70 | 26 + file | Story/Tekken Force dialogue |

Slots 76–107 hold `f = −1` in the program image and get their file number when the screen loads them. The
records listed are the ones bound in the `charsel` dump. (verified, `t4flow.py slots … build/flow/charsel_ee.bin`)

## 5. 2D records (verified, `t4flow.py survey`)

| Record(s) | Contents |
|---|---|
| 109 | title/menu pictures |
| 110 | 24 × 184×23 TIM2: **character name plates** (block 0 = `PAUL`) (verified, `t4tool tex … 110`) |
| 111, 239 | 27 × 56×51 8 bpp TIM2 (inferred: select-screen faces) |
| 112 | 40 × 256×144 TIM2 |
| 117 | 28 × 248×307 TIM2: **character portraits** |
| 118, 121 | 9 × 640×448 TIM2 backgrounds + a 9-sprite `2DL` |
| 119, 236 | a text block + four `CAPT` blocks (text.md §8) |
| 240, 1097 | 24 × 128×18 TIM2 (inferred: name plates) |
| 241, 242 | full-screen pictures |
| 243–275 | LZ-compressed TIM2 faces (inferred: one per character file) |
| 1095 | 64×64 TIM2 |
| 1096 | menu parts; block 0 is a 360×32 digit strip `∞ : 0–9` (verified, `t4tool tex … 1096`) |
| 1099 | 44 × 56×56 TIM2 + `2DL` |
| 1100 | 18 × 248×8 TIM2 + `2DL` |
| 1101–1108 | 80×80 TIM2 sets + `2DL` |
| 1109–1119 | 432×32 strip sets + `2DL` |
| 105, 106 | 3.2–3.5 MB, header `28 00 1c 00 64 00 00 01`, format **unknown** |
| 1120 | **unknown** |

## 6. The `2DL` layout block (verified, `t4flow.py layout`; field meanings inferred where noted)

A `2DL` block sits next to a TIM2 set in records 17, 118, 121 and 1099–1119. It places the set's pictures on
screen.

| Off | Field |
|---|---|
| +0x00 | `"2DL    \0"` |
| +0x08 | version `"  0.010\0"` |
| +0x10 | build date, e.g. `"Feb 19 22:13:12 2002"` |
| +0x28 | sprite count |
| +0x2C | (inferred) total size |
| +0x30 | sprite offsets (u32 × count, from the block start; 0x60, 0x160, … in record 118) |

Each sprite is 0x100 bytes:

| Off | Field | Status |
|---|---|---|
| +0x00 | `{0, index, −1, 1}` | verified values; meaning inferred |
| +0x10 | 4×4 float matrix; the translation z orders the layers (−449, −448, … back to front) | verified values; meaning inferred |
| +0x54 | **sprite id**: 0–3, 10–13, 20 in record 118; 5, 7, 100–1xx, 110, 1000, 2007 in record 1109 | verified values; inferred: the program looks sprites up by id, and the main-menu ids 100+i, 200+i, 400+i, 500+i (§2) are such ids. The picture each sprite uses is not yet located in the node |
| +0x80 | primitive header `{2, −1, 0x20, 1}` | verified values |
| +0x90, +0xD0 | two vertices: `{float x, y, z, w; float r, g, b, a (0.5 = 0x80); u32 u, v}`, uv in 1/16 texels | verified |

Coordinates are centred and **y points up**. Record 118 sprite 0 runs (−320,−224) uv (0,448) to (320,224) uv
(640,0), which is a full-screen background. Sprites 4–8 are small 8×8 to 64×24 parts at the origin (inferred:
cursor/arrow parts placed by the program).

Ruled out: the program never compares the `2DL ` magic (`grep` of `build/re/disasm.s` for the word, and of the
`.data` strings), so the block is located by position (block 1 of its record).

## 7. The options screen (capture `options_menu`)

- The capture is mode 3, sub 2 (verified, `t4flow.py state`). The screen shows the title `OPTIONS`, the seven
  page-0 items and a description box.
- The **only queued text** is the description, `Adjust game settings such as Difficulty and Round Time.`, in
  font 6, colour 7, at (36, 361). So the title and the items are **pictures**, not printer text. The screen
  reads `GAME OPTIONS` while the table's label is `GAME OPTION`. (verified)
- The item pictures are not yet tied to a record. Candidates: 432×32 strips in 1109–1119 (slots 99–107).

## 8. Character select (capture `character_select`)

The select screen is **mode 6, sub-state 2**. Mode 6 is not only the versus/loading screen: its handler
`fn 0x001E4A68` steps through these sub-states. (verified: `t4flow.py state` reads mode (6, 14, 2), sub 2, kind 0
ARCADE; Ghidra)

| Sub | Work | Status |
|---|---|---|
| 0 | set up: select state, the 2D banks, sound for the game kind; → 1 | verified (Ghidra) |
| 1 | wait for the screen's resources to load; → 2 | verified |
| 2 | **select**: each frame, run both players' cursors (`fn 0x001E4680`). When both have decided, wait for their fighter files (`fn 0x002025C0(0/1)`) and → 3 | verified |
| 3 | hold the screen; → 4 | verified |
| 4 | finish; request mode 4 (fight) | verified |

Grid (verified: `t4flow.py select`, matching the screenshot cell by cell). The table at `0x0030F078` has 20
cells, 4 columns × 5 rows, each `{u16 select slot, u8 up, u8 down, u8 left, u8 right}`. The four bytes are the
neighbouring cells, wrapping at the edges. Slot 21 is **RANDOM**.

| | col 0 | col 1 | col 2 | col 3 |
|---|---|---|---|---|
| row 0 | KUMA | HWOARANG | YOSHIMITSU | JULIA |
| row 1 | VIOLET | XIAOYU | MARDUK | LEI |
| row 2 | RANDOM | KAZUYA | PAUL | JIN |
| row 3 | NINA | STEVE | CHRISTIE | BRYAN |
| row 4 | HEIHACHI | KING | LAW | COMBOT |

- The middle columns hold the ten starting characters. The outer cells show a `?` picture until unlocked. In the
  capture, all outer cells except RANDOM are `?`. (verified, screenshot)
- **Per-player state**: two 0x68-byte records at `0x0036C340` (`fn 0x001E4FD8`):
  - +0x00 cell, +0x08 select slot, +0x10 character file, +0x22 decided flag;
  - +0x24 mask of select slots (0x7FFFF = slots 0–18);
  - +0x04 a counter that cycles 0–20 every third frame (`fn 0x001E36B8`). Inferred: it rotates through the
    slots in the mask so that every portrait is preloaded in turn. (verified values; meanings inferred from the
    capture and Ghidra)
- In the capture, P1 is on cell 9, slot 14 KAZUYA, file 56, not yet decided, and the left portrait and the name
  plate show KAZUYA. P2 is not joined (Arcade, 1P). (verified)
- On decide, the game kind's ladder builder runs (`fn 0x001E4070`): Arcade `fn 0x001E8950`, Story `fn
  0x001E9438`, and others (`fn 0x001E8E10`, `0x001E98E8`, `0x001E9728`). The countdown (27 in the screenshot) is
  drawn with the digit strip of record 1096 (inferred from the strip's glyphs).

## 9. How the select screen draws: the quad queue (verified 2026-12-16)

The front end does not walk the `2DL` blocks every frame. A whole select-screen frame (the `character_select`
capture, one main-loop pass, 192,666 instructions) never reads the one relocated `2DL` header in its RAM
(`0x6F9510`). The screen code fills queues of finished screen-space quads, and a renderer turns them into GS
packets. (verified: `build/menu_frame.sh character_select --watch …`, a local script running the
DIFF_HARNESS.md whole-frame recipe with two more stubs, below)

**Running a menu frame in the interpreter.** Use the whole-frame recipe of DIFF_HARNESS.md plus two stubs:
`--stub 227568=0` (a wait on the CD/IOP reply word `u32 0x1CCAA0C`, reached from `fn 0x1FE668`; inferred: the
portrait streaming) and `--stub 28A910=0` (`sceGsSyncPath`, which spins on the GS). (verified: the frame
reaches the back-edge `0x196EEC`)

**The select screen's draw driver** is `fn 0x1F7288`, under the mode-6 handler `fn 0x1E4A68`. Its children:
`0x1F21B8`, `0x1F22A8`, `0x1F3970`, `0x1F3C28`, `0x1F42C8`, `0x1F4888`, `0x1F5228`, `0x1F57C8`, `0x1F5B30`,
`0x1F6800`, `0x1F6A40`. `fn 0x1F42C8` draws the 4×5 grid: per cell it calls `0x1E30B8`, `0x1F22B0` and pushes
two quads. (verified: call tree of the frame trace)

**The quad push `fn 0x1F2B60(tex, flags, corners, grey, f12 u, f13 v, f14 w)`** (verified: listing and the
dumped queue):

| Item | Fact |
|---|---|
| queue | `buffer_table_get(0x86)` (`0xF754C0` in the capture), records of 0xA0 bytes |
| count | `u32 0x3568C8`; the push does nothing when the count is ≥ 0x30 (48) or `tex` ≥ 0x1B (27) |
| texture table | `buffer_table_get(0x85)` (`0xF717C0`), 27 entries of 0x20 bytes; entry +0x18 points at a **TIM2 picture header** in RAM (total, clut and image sizes, header size, colours, type, width, height, then the GS `TEX0` word at +0x18) |
| texture size | `W = 1 << TEX0.TW` (bits 26–29), `H = 1 << TEX0.TH` (bits 30–33) |
| record +0x00 | `tex`; +0x04 `flags` |
| record +0x10, +0x20, +0x30, +0x40 | the four corners, 4 words each copied from `corners` (stride 0x10): GS XYZ integers, x and y in 12.4 fixed point with the 2048 offset (screen x = x/16 − 1728, y = y/16 − 1824), z = 0xF000 in the grid |
| record +0x70..+0x8F | four (u, v) float pairs. u runs from 0.5/W to `f12`/W, reversed when `flags & 8`; v from 0.5/H to `f13`/H, reversed when `flags & 0x10` |
| record +0x90..+0x92 | r = g = b = `grey` (0x80 = unchanged; the selected cell uses 0xA8) |
| record +0x94 | `f14` (1.0 in the grid; inferred: alpha) |
| after | count + 1 |

In the capture the queue holds 40 quads, two per cell: texture 26 (the 56×57 4-bit `?`/frame tile, flags 0x22)
and a portrait (textures 0–25, 56×51 8-bit, flags 0x21). The queue is read by `fn 0x250438` (from
`0x1F76D0` ← `0x250988`) early in the next frame, before the select code rebuilds it, which is why the count
stays 40. (verified: `--watch` on a corner word and `--hits 1F2B60`)

Drawing those 40 records with their TIM2 pictures (CLUT in CSM1 order, alpha ×2) reproduces the original's
grid: positions, the rows' slight perspective spread, and the red RANDOM cell. (verified: a scratch renderer
over the dumped RAM, compared with `build/ref/character_select/screenshot.png`)

### 9.1 All the front end's lists, as `fn 0x1F76D0` draws them (verified 2026-12-16: listing)

`0x1F76D0` (from `0x250988`) first checks `0x24F0B0()` (u32 `0x357AFC` == 2, the pictures are uploaded);
otherwise it zeroes the seven counts below and draws nothing. Then it calls `0x1F37A8(0x1400, u32 0x3568D8,
0x200, 0x2800, 0x400)`, an untextured 640×64 sprite with RGBA 0 under the normal blend (inferred: it only
writes depth). Then, in this order, each list from `buffer_table_get(list)` with its texture table, every
record drawn and the count zeroed after:

| Order | List | Records | Count | Textures | Drawn by |
|---|---|---|---|---|---|
| 1 | 0x7B | 0x28 sprites | `0x3568B8` | 0x7A | `0x24F450` (hud.md §4) |
| 2 | 0x83 | 0xA0 quads | `0x3568C4` | 0x82 | `0x250438` |
| 3 | 0x86 | 0xA0 quads (the grid) | `0x3568C8` | 0x85 | `0x250438` |
| 4 | 0x7D | 0xA0 quads | `0x3568C0` | 0x7A | `0x250438` |
| 5 | 0x80 | 0xA0 quads | `0x3568CC` | 0x7F | `0x250438` |
| 6 | 0x89 | 0xA0 quads | `0x3568D0` | 0x88 | `0x250438` |
| 7 | 0x7C | 0x28 sprites | `0x3568BC` | 0x7A | `0x24F450` |

The character_select capture holds 1, 3, 40, 9, 1, 0 and 5 records in them (in the table's order).

**The quad drawer `fn 0x250438(ctx, rec)`** (verified: listing): a 4-vertex triangle strip in vertex order
0, 1, 2, 3, PRIM `0x214` (strip, textured, context 2, STQ), with `0x40` (blending) added when flags bits 0–1
are non-zero. The blend comes from `0x24F378(flags, f32 +0x94)` as for the HUD (hud.md §4). Per vertex k:
x = u16 `+0x10 + 0x10k`, y = u16 `+0x14 + 0x10k`, z = u32 `+0x18 + 0x10k`, and w = s32 `+0x1C + 0x10k`
(converted to float; 0 becomes 1.0). The renderer **divides the record's (u, v) by w and writes them back**
(`+0x70 + 8k`), then sends RGBAQ = (`+0x90`, `+0x91`, `+0x92`, vertex alpha, Q = 1/w) and ST = the divided pair:
perspective-correct texturing. Flags bit 5 switches the TEX1 filter to bilinear.

**The pushes** (verified 2026-12-16: listings; ports in `src/fight/front_push.cpp`, diff tests
`front_grid_quad_push`, `front_quad_push`, `front_sprite_push` on character_select, main_menu and survival):

- `0x1F2B60(tex, flags, corners, grey; f12 u, f13 v, f14 alpha)` → list 0x86 (count ≥ 0x30 or tex ≥ 0x1B:
  nothing), and `0x1F2500(tex, flags, corners, rgb*; f12, f13, f14)` → list 0x7D (count ≥ 0x40 or tex ≥ 0xF:
  nothing; textures 0x7A). Both read the texture's TEX0 (u64 at picture header `+0x18`), W = `1 << TW`
  (bits 26–29), H = `1 << TH` (bits 30–33), as floats. They build four (u, v) pairs at `sp+0..0x1F`:
  u = 0.5/W for vertices 0 and 2 and f12/W for 1 and 3, swapped when flags & 8; v = 0.5/H for vertices 0 and
  1 and f13/H for 2 and 3, swapped when flags & 0x10 (PS2 division). The record: +0 tex, +4 flags, +0x10..0x4F
  the 16 words of the corners, +0x70..0x8F the pairs, +0x90..0x92 the colour (`grey` three times, or the three
  bytes at `rgb`, read after the rest is written), +0x94 f14; count + 1. Frame 0x90.
- `0x1F2430(pic, flags, x, y, z, sx, sy; f12 alpha)` → list 0x7C (count ≥ 0x10 or pic ≥ 0xF: nothing): +0x1C
  alpha, +0 pic, +4 flags, +8 x, +0xC y, +0x10 z, +0x14 sx, +0x18 sy (+0x20/+0x24 are not written); count + 1.

Drawing the character_select capture's seven lists with these rules (`--screen front`,
`T4R_MENU_SEED=build/ref/character_select/ee.bin`) reproduces the screenshot's banner, big portrait panel,
grid, 1P marker, name plate and floor. (verified: screenshot comparison, 2026-12-16) Missing from the lists:
the misty background and the countdown digits. **Inferred**: the countdown is drawn immediately by
`0x1EFBB0` (the big-glyph drawer, called from `0x1F6800` in the frame trace); the background: unknown.

### 9.2 The select driver's helpers (verified 2026-12-16: listings)

The draw driver `0x1F7288` and its children (§9) lean on these small routines. Ports in
`src/fight/select_draw.cpp`; each has a save-state diff test on character_select.

| Routine | Behaviour |
|---|---|
| `0x1F2830(tex, flags, corners, rgb*; f12, f13, f14)` | The same push as `0x1F2500` for list **0x83** (count `0x3568C4`, nothing at ≥ 8; textures 0x82, nothing at tex ≥ 0x1C). |
| `0x1F2360(pic, flags, x, y, z, sx, sy; f12)` | The same push as `0x1F2430` for list **0x7B** (count `0x3568B8`, at most 0x10, pic < 0xF). |
| `0x1F3BE8(corners, rgb*; f12)` | `0x1F2830(0x1B, 0x22, corners, rgb*; 244.0, 306.0, f12)`. |
| `0x1F3AF0(on, kind, pic, corners; f12)` | Nothing when `on` is 0 or `pic` < 0. Copies the three bytes at `0x3568E0` to its frame (sp+0..2), then calls `0x1F2830(pic', flags, corners, sp; 244.0, 306.0, f12)`. With kind 1 and pic 14, 18 or 12, pic' is 0x18, 0x19 or 0x1A and flags 0x29; otherwise pic' = pic and flags 0x21. Frame 0x20. |
| `0x1F21B8()` | For each player i (records of 0x68 bytes from `0x36C340`): cur = s8 rec+0x20, prev = u32 `0x357908 + 4i`. When prev is 3 and cur is 5–8 or 14, or prev is 10 and cur is 15: if u32 `0x357900 + 4i` is 0 and u32 rec+0 ≠ 8, that word becomes 1 and bit (rec+0) is set in u32 `0x3578FC`. When prev is 5–8 or 14 and cur is 3, `0x357900 + 4i` becomes 0. Then prev = cur. The mask is read once, before the loop. |
| `0x1F22A8()` / `0x1F22B0(i)` | u32 `0x3578FC` = 0 / returns `0x3578FC & (1 << (i & 31))`. |
| `0x1E30B8(i)`, `0x1E4FD8()`, `0x1E4FE8()` | Return `0x30F078 + 6i` (the grid cell, §8), `0x36C340`, `0x36C410`. |
| `0x1E2FC0(id)` | Scans 0x70 entries of 0x1C bytes from `0x30E100`: returns u32 entry+4 of the first whose s16 entry+0 equals id, else 0x12. |
| `0x1E2F50(a, b)` | a > 0x14 (signed) counts as 0; returns u32 at (u32 `0x2BA620 + 12a`) + 4b. |
| `0x1E2DA0(i)` | Calls the routine at u32 `0x30E100 + 0x1C·i + 0x18`, the argument registers passed through; returns its v0. The targets in the table are `0x1E2C80` (returns 0), `0x1E2C88` (returns 1) and `0x1EC350`. |
| `0x24F0D8(i)`, `0x24F0F0(i)`, `0x24F108(i)` | u32 `0x329F34`, `0x329F38`, `0x329F3C` + 16i. |
| `0x24F120(i)` | `0x32A0C0 + 3·min(i, 0x1B)` (unsigned compare). |
| `0x24F148(f)` | With A, B, C the floats at `0x355AE0`, `0x355AE4`, `0x355AE8`: A ≤ f gives (f − A) + B; else f ≤ C gives A − (C − f); else f. |
| `0x1E9EE8(i)` | u32 `0x2BC390 + 12i`. |
| `0x1E50D0`, `0x1E51A0`, `0x1E51C0`, `0x1E51E0`, `0x1E5200`, `0x1E5220` | From R = `0x36C410`: u32 R+0x80, R+0x88, the address R+0x14, u32 R+0x10, R+0x98, R+0x94. |
| `0x1E50F0()` | u32 R+0x84, except when `0x1978A0()` is not 6 or 7, u32 `0x2A8BF8` is neither 7 nor 8, and (it is 4 or u8 `0x2A8C1F` < 2): then `0x20E038(0x1E9EE8(0x197A98()))`. |
| `0x1F7A50()` | `0x201A88(0x52)`, then returns u32 `0x3568D4`. |
| `0x1FEA00(v)`, `0x1FEA10(v)` | u32 `0x39B118` / `0x39B11C` = v. |
| `0x1FEA20(f)` | u32 `0x39B120` = `0x29F110(f · 128.0)`. |
| `0x250C78(n, r, g, b)` | When n ≠ 0: u32 `0x1CE6610` = 1, `0x1CE6620` = n, f32 `0x1CE6618` = 128.0 / n, `0x1CE6614` = `0x1CE661C` = 0, bytes `0x1CE6624..26` = r, g, b (inferred: a fade). |
| `0x1D5A20(dst, src, angles)` | The matrix src rotated about z by angles[2], then y by angles[1], then x by angles[0]: the lane steps of `0x1D5CD0`, `0x1D5C60` and `0x1D5BF0` (sdk/vu0) chained in registers, stored once. |
| `0x1D5D40(dst, m, v, int_zw)` | r = v × m (vmula/vmadda chain, the `0x1D57C0` order), q = 1.0 / r.w (VU0 DIV), xyz ·= q; dst = vftoi4 of all four lanes, then z and w redone as vftoi0 when int_zw ≠ 0. |
| `0x1D5D90(dst, m, v, n, int_zw)` | `0x1D5D40` over n vectors (stride 0x10), nothing when n ≤ 0. |

## 10. Screens not yet mapped

- The old `charsel`/`char2` dumps are attract fights (game kind 10, mode 4); the select screen is §8. The
  `main_menu` save is the attract **VS screen** (STEVE vs PAUL, `Get Ready for the Next
  Battle`), mode 4 with kind 1, not the main menu. Which records draw the select screen's portraits and cells, and where they are placed, is still unknown.
- Records 105/106, 103/238 and 1120: formats unknown.
- How the `2DL` blocks become queue entries (the load-time conversion): unknown. The per-frame draw is §9.
