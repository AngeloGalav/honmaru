# Text and fonts (J6)

Status: **first pass, 2026-12-08.** This closes the J3 deferral D12 (the text-layout format). It covers the
string encoding, where strings live, the formatted printer and its escapes, the nine fonts, the glyph atlases,
and the text records in DATA.BIN. Addresses are `SLUS_203.28`'s. Facts only, from reading the program in Ghidra
and from the saves. No code is transcribed.

Markers: **verified** (with the command or capture), **inferred**, **unknown**.

Reproduce (disc at `/game`, output under `build/`):

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py fonts   "/game/SLUS-20328 (1.00).iso" build/flow/fonts 6
docker/dev.sh python3 -I tools/flow/t4flow.py text    "/game/SLUS-20328 (1.00).iso" 6
docker/dev.sh python3 -I tools/flow/t4flow.py strings "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py state   "/game/SLUS-20328 (1.00).iso" build/flow/<save>_ee.bin
```

The `state` probe reads a PCSX2 state's `eeMemory.bin`. Extract it first with host python3, because the
container's python cannot read the zstd members:
`python3 -c "import zipfile; z=zipfile.ZipFile('saves/ko_match1'); open('build/flow/ko_match1_ee.bin','wb').write(z.read('eeMemory.bin'))"`.

## 1. Encoding

| Fact | Status |
|---|---|
| Strings are byte strings ending in NUL. Bytes 0x20–0x7E are ASCII. `\n` (0x0A) starts a new line. | verified (Ghidra: printer `0x0022BAF8`; every string in `build/re/strings.tsv`) |
| A byte ≥ 0x80 is a **lead byte** when the 128-byte table at `0x0030F9D0`, indexed by `byte − 0x80`, is non-zero (test `fn 0x001EC678`). A lead byte and the next byte form one 16-bit code `lead << 8 \| trail`. | verified (Ghidra) |
| `fn 0x0022B330(p)` counts the bytes of a string up to its NUL (the round text is "measured by `0x22B330`", round_flow.md). It runs the lead test on each byte but skips it for the trail byte right after a lead — and a NUL sitting in a trail position does **not** end the walk. | verified (diff test) |
| `fn 0x0022B1C0(dst, src)` copies a string with the same rule (`fn 0x0022B1C0` is the "Shift-JIS-aware string copy", saves.md): a lead byte's trail is copied untested — even a NUL — so only a NUL outside a trail position ends the copy; that NUL is stored and its dst address returned. | verified (diff test) |
| The table's value is a **glyph row**: 0x81–0x84 → rows 1–4, 0x87–0x9F → rows 5–0x1D, 0xE0–0xEA → 0x1E–0x28, 0xED–0xEE → 0x29–0x2A, **0xF0 → 0x2B**. Those are Shift-JIS lead bytes, plus 0xF0 for icons (§6). | verified (dump the 128 bytes at `0x30F9D0`) |
| Bytes 0x80, 0x85, 0x86, 0xA3, 0xA6, 0xB0, 0xB7, 0xB8, 0xBD, 0xBE, 0xC3, 0xC6, 0xD0, 0xD7, 0xD8, 0xDD, 0xDE, 0xEB, 0xEC, 0xEF and 0xF1–0xFF are 0xFF in the table: they are treated as lead bytes, but no glyph exists for them. | verified (table dump) |
| The remaining bytes 0xA0–0xDF are **single-byte accented Latin** in fonts 6 and 7: byte `b` shows Latin-1 `b + 0x20` (0xA0 À … 0xDF ÿ), except 0xA5 = Œ, 0xB5 = œ, 0xC5 = ¡, 0xD5 = ¿, 0xDF = °. NTSC-U text does not use them (inferred: they serve the PAL languages). | verified (glyphs rendered: `t4flow.py fonts` → `program_font6.png`, glyphs 96–145) |
| Japanese text (character names, option titles, memory-card titles) is **Shift-JIS (cp932)** and decodes cleanly with Python's `cp932`. Examples: `0x0031A7C8` スティーブ, `0x0030D740` オプション, `0x0031F340` 鉄拳４システムデータ. | verified (`build/re/strings.tsv`) |

## 2. Where strings live

| Source | Contents | Status |
|---|---|---|
| Program `.data`/`.sdata` | HUD and flow text (`ROUND %d`, `FINAL ROUND`, `K.O.`, `TIME UP`, `PERFECT`, `GREAT`, `DOUBLE K.O.`, `YOU WIN`, `READY?`, `FIGHT!`, `CONTINUE? %d`, `GAME OVER`, `A NEW CHALLENGER!!`), menu labels (§ menus.md), option labels and choice names, arcade attract text (`INSERT COIN`, `PRESS P1 START`, `CREDIT %1x` …), character names (three tables, §2.1), BGM names, staff roll (`0x0032ADF8`…), memory-card titles and file names (saves.md) | verified (`build/re/strings.tsv`, string xrefs) |
| DATA.BIN **text records** (§7) | mode descriptions, option and Practice help, Story/Tekken Force dialogue, progressive-scan prompts | verified (`t4flow.py text`) |
| **Fonts 6–8 glyph bitmaps** | in the program, `.data` `0x0032DCB0`–`0x00352xxx` (§5.3) | verified |
| Fonts 1–5 glyph atlases | DATA.BIN record 1 (§5.2) | verified |

### 2.1 Character name tables (verified, `t4flow.py strings`)

25 entries, all indexed by the **name index** (the per-file table's `+0x04`, menus.md §4):

| Table | Form | Example (index 8) |
|---|---|---|
| `0x0031A5C8` (`fn 0x00222620`) | short upper-case | `KAZUYA` |
| `0x0031A760` (`fn 0x00222638`) | full name | `Kazuya Mishima` |
| `0x0031A998` (`fn 0x00222650`, 6 per name, chosen by the language `fn 0x00197C80`) | full-width / katakana | `ＫＡＺＵＹＡ` |

Order: 0 STEVE, 1 MARDUK, 2 BRYAN, 3 CHRISTIE, 4 HWOARANG, 5 HEIHACHI, 6 JIN, 7 JULIA, 8 KAZUYA, 9 KING,
10 KUMA, 11 PANDA, 12 LAW, 13 LEE, 14 LEI, 15–16 COMBOT, 17 NINA, 18 PAUL, 19 XIAOYU, 20 YOSHIMITSU, 21 VIOLET,
22 EDDY, 23 MIHARU, 24 FORCE.

## 3. The formatted printer (`fn 0x0022BAF8(fmt, …)`)

All on-screen program text goes through one printf-like routine with **layout escapes**. Its arguments are
64-bit EE varargs, and each escape that takes a value consumes the next argument. (verified, Ghidra)

| Escape | Effect | Status |
|---|---|---|
| `%H` | x = arg; also the line-start x | verified |
| `%V` | y = arg; also the line-start y | verified |
| `%h` / `%v` | x = arg × half-cell width / y = arg × line height of the current font | verified |
| `%F` | font = arg (0–8). Also sets the half-cell width = descriptor `+4 >> 1` and the line height = descriptor `+5` | verified |
| `%C` | colour index = arg | verified |
| `%A` | alpha = arg (0x80 = opaque) | verified |
| `%P` | priority (depth key) = arg; default `0xFFF0` | verified |
| `%d` `%x` `%b` `%D` `%f` `%s` `%c` `%%` | number/string conversions; a leading `0` pads with zeros, digits set the width, `.` sets the precision (`%f` defaults to width 8) | verified |
| `\n` | x = line-start x; y += line height | verified |

- Defaults at entry: x, y, line-start x and y, colour and font come from the previous call's end state (the gp
  words `gp−0x512C…gp−0x5120`). Priority is reset to `0xFFF0` and alpha to `0x80`. The end state is saved back on
  return. (verified)
- Each run of characters with the same state becomes **one queued record**. A state change flushes the run, and
  x advances by the run's measured width (`fn 0x0022C2B0`, §4). (verified)
- Typical use: `"%F%C%H%VSTAGE %d"` with (font, colour, x, y, n). The escapes are consumed in string order, so
  `%F%C%H%V` and `%H%V%F%C` take their arguments in different orders. (verified)
- The `%d` conversion is `fn 0x0022AFD0(v)`: it packs the decimal digits of `v` into nibbles (BCD) by walking
  the divisor table `u32@0x31F030 = {10⁷, 10⁶, …, 10, 0}` (each divisor's quotient goes into the nibble at
  bit 28 stepping down, the final remainder is the ones digit), and returns `0x99999999` when `v ≥ 10⁸`.
  (verified: disasm; ported: `text_dec_bcd`, diff test `text_dec_bcd`)

### 3.1 The text queue (verified, saves)

Records are appended to a buffer whose write pointer is at `0x01CD07A0`; the records start at `0x01CD07A8`:

| Off | Type | Field |
|---|---|---|
| +0 | u16 | size of this record in u16 units (0 = end of queue) |
| +2 | s16 | x (screen pixels, 640-wide frame) |
| +4 | s16 | y (screen pixels, 448-high frame) |
| +6 | u16 | priority |
| +8 | u8 | font |
| +9 | u8 | colour index |
| +10 | u8 | alpha |
| +11 | char[] | the run's bytes, NUL-terminated, padded to 2 bytes |

The queue is drawn by `fn 0x0022C7B8` (draw pass `0x0022C670`) and then rewound: `fn 0x22C798(q)`
sets `q+0 = q+8` (the write pointer back to the records, `q` = `0x1CD07A0` − 8) and returns `q+8`
(ported: `text_queue_rewind`, diff test `text_queue_rewind`). Rewinding resets only the write
pointer, so the last frame's records survive in a save state. `fn 0x22C7A8(wp)` terminates the
queue: it reads the write pointer `wp+0` and stores a 0 u16 there (the end-of-queue record),
returning the pointer (ported: `text_queue_terminate`, diff test `text_queue_terminate`).
A record builder is reset the same way:
`fn 0x22B6C0(b)` sets `b+0x10 = b+0x14` (the write cursor back to the inline buffer) and returns
`b+0x14` (ported: `text_builder_reset`, diff test `text_builder_reset`).
`fn 0x22B750(b, byte)` appends a byte at the write cursor `b+0x10`, advances the cursor by one and
returns the new cursor (ported: `text_builder_put_byte`, diff test `text_builder_put_byte`).
`fn 0x22C370(rec)` stores `rec+0xB` — the address of the record's string field — into the global
`u32@0x357A54` and returns `rec` (ported: `text_record_str_addr`, diff test `text_record_str_addr`).
`fn 0x22C3A8(src)` copies a string to that cursor with the Shift-JIS rule (`fn 0x22B1C0`), moves the
cursor to the written terminator and returns it (ported: `text_record_str_copy`, diff test
`text_record_str_copy`). Captures (`t4flow.py state`):

| Save | Record | Screenshot | Status |
|---|---|---|---|
| `attract_demo` | x 198 y 209, font 2, colour 16, alpha 64, `GAME OVER` | translucent silver GAME OVER at about (200–440, 225) | verified |
| `loading_screen_before_match_match2` | x 225 y 44, font 2, colour 6, alpha 128, `STAGE 2` | blue `STAGE 2` at about (228–410, 48–78) | verified |
| `ko_match1` | x 133 y 4, font 1, colour 4, `  00:27:38` | cyan HUD timer | verified |
| `you_win_screen_match1` | x 403 y 4, font 1, colour 7, `INSERT COIN` | white `INSERT COIN` top right | verified |

## 4. Fonts: descriptors and metrics

Nine 8-byte descriptors at `0x0031F1D8` (`fn 0x0022C210(font)` returns the descriptor address
`0x31F1D8 + 8·font`; ported: `text_font_desc_addr`, diff test `text_font_desc_addr`):
`{u32 widths*, u8 advance, u8 line, u8 glyph_w,
u8 glyph_h}`. (verified, `t4flow.py fonts`)

| Font | widths* | advance | line | glyph w×h | Drawn from | Status |
|---|---|---|---|---|---|---|
| 0 | — | 18 | 18 | 9×16 | **nothing is drawn** (the draw switch has no case for it) | verified (Ghidra) |
| 1 | — | 28 | 16 | 16×17 | record 1 block 1 (96×187, 16×17 cells) | verified |
| 2 | — | 54 | 30 | 30×30 | record 1 block 0 (360×671, 60×61 cells), scaled | verified |
| 3 | — | 104 | 60 | 60×61 | same atlas, unscaled | verified |
| 4 | — | 82 | 48 | 48×48 | same atlas, scaled | verified |
| 5 | — | 30 | 20 | 15×20 | same atlas, scaled | verified |
| 6 | `0x002CEBE8` | 18 | 18 | 20×20 | program glyphs, set `0x002BD100` | verified |
| 7 | `0x002CEDE8` | 22 | 22 | 24×24 | program glyphs, set `0x002BD130` | verified |
| 8 | `0x002CEFE8` | 18 | 18 | 20×20 | program glyphs, set `0x002BD160` | verified |

Advance of one character (`fn 0x0022C228`, ported: `text_char_advance`, diff test `text_char_advance`):

- single byte, no width table: `advance >> 1`;
- single byte, with a width table: `widths[byte]`. The table is 256 bytes; 0xFE marks a missing glyph.
- two-byte code `0xF0xx` (an icon): the icon's width (§6);
- any other two-byte code: `advance`.

The width table is followed by a second 256-byte table at `widths + 0x100`: a **per-character y offset** added
to the glyph's y (`fn 0x0022C280`). It is 1 (font 6) or 2 (font 7) on `g j p q y`,
also non-zero on the accented bytes shown as § and Ç, and 0 elsewhere. (verified: dump `0x2CEBE8+0x100`, `0x2CEDE8+0x100`)

Proportional widths, font 6, 0x20–0x7E (verified): `8 5 7 12 12 14 13 5 7 7 8 11 5 9 5 9 | 12×10 digits | 5 5 11
11 11 10 17 | A–Z 14 13 15 13 11 11 14 13 4 10 13 11 17 14 14 13 14 13 12 12 13 13 17 13 13 13 | 7 8 7 12 11 6 |
a–z 12 12 12 12 12 7 12 10 4 7 11 4 17 12 12 12 12 8 11 8 10 10 15 12 12 12 | 9 5 9 13`. Fonts 7 and 8 use the same layout
at their own addresses.

## 5. Glyph sources and how a glyph is drawn

The screen is 640×448. A queued (x, y) is converted to GS primitive coordinates as `(x + 0x6C0)·16`,
`(y + 0x720)·16`, so the GS drawing offset puts (0,0) at the top-left. (verified, Ghidra: `fn 0x001EF530`,
`0x001EC8E0`)

### 5.1 Colour

- **Font 1:** the vertex RGB comes from a 3-byte table at `0x0030FCC8`, indexed by the colour index:
  0 (0,0,0), 1 (0,0,0x80), 2 (0,0x80,0), 3 (0x80,0,0), 4 (0,0x80,0x80) cyan, 5 (0x80,0,0x80), 6 (0x80,0x80,0),
  7 (0x80,0x80,0x80) white, 8 (0x80,0x40,0) … Vertex alpha = `alpha/128 · 64`. (verified, Ghidra + table
  dump; the HUD timer is colour 4 cyan and `INSERT COIN` is colour 7 white in the screenshots)
- **Fonts 2–5:** the colour index (clamped to ≤ 24) selects **one of 25 CLUTs**: the texture's TEX0 comes from a
  25-entry table at `0x00392600` (in RAM). In both saves it reads `TBP0 0x3B60 … CBP 0x2342 + 2·i`. The CLUTs are
  record 1 blocks 2–26 (§5.2). Vertex colour is (0x80,0x80,0x80) with alpha `alpha/128 · 64`. Exception: colour
  23 (0x17) takes its vertex RGB from the `0x30FCC8` table, indexed by a second gp word. (verified, Ghidra + save)
- **Blend of fonts 2-5 (verified, 2026-12-30, `0x1EF7F0`, test `select_timer`):** over the frame, ALPHA_2 = 0x44, (Cs − Cd)·As + Cd, with As = the CLUT's alpha
  (up to 0xFF, most 145 to 210) × vertex alpha >> 7. The word `0x356894` could choose 2 → 0x48 or 3 → 0x42; `0x1EF7D0` makes it 1 each frame, its other
  writer `0x1EF7A8` has no caller, and it is 1 in all 18 saves. The alpha is not held at 0x80: 0xFF is a vertex alpha of 127, which with a CLUT alpha of 145
  is 1.1 times. The captures `attract_demo` and `loading_screen_before_match_match2` show such letters lying over the picture. The port added them, with
  the CLUT's alpha as on or off, until then.
- **Blend of font 1 (inferred, 2026-12-16):** its text is added to the frame: Cd + Cs·As, with As =
  texel alpha × vertex alpha >> 7. The survival capture's `SURVIVAL` (font 1, colour 7; font-1 texels reach
  only 194 grey, the CLUT alpha ramps 0x0E..0xFF) is saturated white over a (70, 70, 148) sky, and `WINS:0`
  (colour 2, green vertex) is mint over pale cloud: a normal blend gives neither. `0x1EF530` does not set ALPHA_2;
  `0x1EF428` makes it 0x48 at the frame's start (verified). What fonts 2-8 leave there for font 1's text after them in the queue is not followed by the port.
- **Fonts 6–8 blend (verified 2026-12-22, `0x1EC788`):** they set ALPHA to `0x44`, (Cs − Cd)·As + Cd, with As = CLUT alpha ×
  record alpha >> 7. The CLUT's dark entries give the letters their outline. The port drew them additively until then.
- **Fonts 6–8:** one fixed grey-ramp CLUT per font (`set+0x28`). The vertex colour is taken from a colour table
  through `fn 0x001EC738` (`0x0030FA50` + 8·colour, u64), with the alpha byte in bits 24–31. (verified, Ghidra)

### 5.2 Record 1: the arcade font atlases (verified, `t4tool blocks … 1`, `t4flow.py fonts`)

Record 1 (136,640 bytes; resource slot 75, kind 41) is a 27-block directory. Every block is a one-picture TIM2
container (docs/formats/tim2.md):

| Block | Picture | Use |
|---|---|---|
| 0 | 360×671, 4 bpp | fonts 2–5 atlas: **6 columns × 11 rows of 60×61 cells** |
| 1 | 96×187, 4 bpp | font 1 atlas: **6 columns × 11 rows of 16×17 cells** |
| 2–26 | 16×16 4 bpp + a 16-colour RGBA CLUT | the 25 colour palettes of fonts 2–5 (palette 6 = blue, 16 = silver, 23 = grey) |

Cell lookup (fonts 1–5, `fn 0x001EF530` and `0x001EF7F0`): `c = byte`; when `c` is in 'a'–'z', `c −= 0x20`; then
`cell = c − 0x20`, `column = cell mod 6`, `row = cell div 6`. The cells run 0x20 ' ' … 0x5F '_' and then **0x60 ©**.
Font 1 samples (16·col, 17·row)…+16×17. Fonts 2–5 sample (60·col, 61·row)…+60×61 and draw it into
glyph_w × glyph_h. The fonts 2–5 path also has a vertical-scale parameter (1.0 for text) that grows the quad from
its top or bottom edge (bit 4 of a flags argument), used by animated banners. (verified, Ghidra; atlases rendered
and checked against the `STAGE 2` and `GAME OVER` screenshots)

### 5.3 Fonts 6–8: glyph sets in the program (verified, `t4flow.py fonts`)

Each set is a 0x30-byte descriptor: `+0x00` TEX0 (u64), `+0x08` TEX1/CLAMP words, `+0x18` qwords per glyph row
(5 or 6), `+0x1C` glyph height, `+0x20` **bytes per glyph** (200 / 288 / 200), `+0x24` glyph bitmap base,
`+0x28` CLUT (16 RGBA), `+0x2C` **glyph index table** (u16).

| Font | Bitmaps | CLUT | Index table | Glyphs |
|---|---|---|---|---|
| 6 | `0x003360F0` | `0x003360B0` | `0x0032DCB0` | 198 (20×20) |
| 7 | `0x0033FBE0` | `0x0033FBA0` | `0x00331EB0` | 146 (24×24) |
| 8 | `0x0034E260` | `0x0034E220` | `0x0034A020` | 91 (20×20) |

- Index lookup (`fn 0x001EC8E0`): `glyph = index[row·0xC0 + (trail − base)]`. For a single byte the row is 0 and
  `base = 0x20`, so `byte` is the trail. For a two-byte code the row comes from the lead-byte table (§1) and
  `base = 0x40`. The table holds 44 rows × 0xC0 entries. Glyph 0 is blank.
- Pixels are 4 bpp, **low nibble first**, rows of `2·qwords` bytes. Each glyph is copied into the GS packet row by
  row (12 bytes per row) and drawn as one sprite of glyph_w × glyph_h. Glyphs are **uploaded per character**;
  there is no resident atlas.
- Coverage: font 6 has ASCII 0x21–0x7E, the 50 accented Latin bytes (§1), the Shift-JIS codes 8140 (ideographic
  space), 8160 ～, 817C －, 8199 ☆, 819A ★, 81A1 ■, 82B5 し, 82C8 な, 8B5A 技, 96BC 名, and 42 placeholders for
  the icon codes F040–F04F, F054–F06B, F076, F077 (§6). Font 7 has ASCII and the Latin set. Font 8 has ASCII
  0x21–0x7A.

## 6. Icon codes `0xF0xx`

Five sets of cells at `0x36B550` (0x230 each: +0x204 the cells' start, +0x208 their end, +0x210 how many in each part, +0x220 the part being filled). A window of the command list registers a
clip in the table `0x36C040` (16 bytes each) and moves every set to its next part. `0x1DCA28` draws them once a frame and then empties them: counts 0, +0x208 = +0x204, +0x220 = set + 0x210. (verified:
`icons_empty`, with its drawing left out.) There is no bound: without that step the table runs over the options (`0x36C2B8`) after some 40 clips and over the fonts (`0x371000`) later.

A two-byte code with lead 0xF0 draws a **pad-button icon** instead of a glyph (`fn 0x001DC7E8`), in fonts 6–8
only. Its advance comes from a per-group size table (`fn 0x001DC5A0`, ported: `text_icon_width`, diff test
`text_icon_width`):

| Codes | Size table | Width × height | Sprite set | Status |
|---|---|---|---|---|
| F054–F063 | `0x0030CEB0` | 24×24 | `0x0036B780` (F054) / `0x0036B9B0` (F055…) | verified (Ghidra) |
| F040–F04F, F074–F075 | `0x0030CEC0` | 22 wide, 24 high | `0x0036B550` / `0x0036BE10` | verified |
| F064–F067 | `0x0030CED0` | 24×24 | `0x0036BBE0` | verified |
| F076 | `0x0030CEE0` | 41 wide | — | verified |
| F077 | `0x0030CEF0` | 48 wide | — | verified |
| any other low byte | `0x0030CF00` | — | — | verified (diff test) |

**The art (verified 2026-12-22, `0x1DC3A8`, test `pad_icons`; seen on story_intro_law).** The file of slot 63 (kind 0x26) is a TIM2 of five
pictures. They go to five sets of `0x230` bytes at `0x36B550` (+0x20C the picture, +0x204 and +0x208 the cells' place from
`0x30CE80`, +0x210 16 counts, +0x220 the count in use); `0x356264` = 1. Cells are 4 to a row. `0x1DC7E8` picks:

**Sending them** (verified, test `pad_icons_packets`). `0x1DC508(base)` writes into each set the packets that send its picture to the GS, one
picture after the other from `base`, their length in qwords at +0x200, and sets `0x356268` = 1.

| Codes | Set | Cell | Tint (`[0x356260]` +) |
| --- | --- | --- | --- |
| F040–F04F | 0 | code − 0x40 | 0 |
| F054–F063 | 1, then 2 | 0, then code − 0x55 (not F054) | 0x10, 0x20 |
| F064–F067 | 3 | code − 0x64 | 0x30 |
| F074–F077 | 4 | code − 0x74, or the place in the size table (u at +8, v at +0xA, in 1/16) | 0x40 |

The size table's entry is advance, height, cell width, cell height. The icon sits at x + 1 − (cell width − advance)/2,
y − 2 + (cell height − height)/2. `0x1DC638(n)` picks the tints: `0x30CF10 + 0x50·n`, n under 4, else 1.

Meaning (inferred from the help texts in record 6, §7): `F044` is the button that switches Arcade to Time Attack,
`F046`/`F041` the left/right pair used for the difficulty prompt, `F076` the instruction-close (Start) button,
`F077` the confirm button, and `F065`/`F066` Demo/Instructions. 

## 7. DATA.BIN text records (verified, `t4flow.py survey` and `text`)

A text record is a **block directory** (data_bin.md) whose blocks are strings. Each string ends with the three
bytes **`05 0D 0A`** and is padded with **0xAB** to a multiple of 16 bytes. Strings use the same encoding (§1)
with icon codes; two more control bytes appear: **0x03** (paired around a phrase: inferred highlight toggle) and
**0x10** (inferred spacer).

| Records | Loaded by | Content |
|---|---|---|
| 6 | slot 64 (kind 39, file 0) | 19 strings: the 11 mode descriptions in **main-menu description order** (0 STORY BATTLE, 1 ARCADE, 2 TIME ATTACK, 3 VS BATTLE, 4 TEAM BATTLE, 5 SURVIVAL, 6 PRACTICE, 7 TRAINING, 8 TEKKEN FORCE, 9 OPTIONS, 10 THEATER), the five first-run difficulty prompts, the replay-save and personal-combo notices |
| 7–15 | slots 65–73 (kind 39, files 1–9) | options help, Practice menu help (record 9, 62 strings), command-list footers (10), Yes/No (15), the progressive-scan / PAL60 prompts (14) |
| 26–46 | kind 70 (`record = 26 + file`) | Story and Tekken Force dialogue, one record per scene (e.g. 27 `All right…`, `Paul...`) |

Other small records in this range are not text: 5 (five 96×96 TIM2), 16, 17 (23 8×8 TIM2 + a `2DL`), 18–21 and
22–25 (memory-card icons, saves.md).

Examples (record 6, verified):

- `[1] ARCADE\nPlay the arcade version of Tekken 4. Press {F044} to\nswitch to Time Attack Mode.`
- `[11] Set CPU difficulty by pressing {F046}{F041}.\nBegin game on [Easy (for beginners)].…`

Record 10: `{F065} Demo`, `{F065} Play   {F077} Re-record Combo   {F066} Instructions`. Record 15: `Yes`, `No`.

## 8. The `CAPT` object (partly decoded)

- `fn 0x00234850` builds a RAM object that starts with the 8-byte string `"CAPT   "` and then `"TK4 002"`, with a
  count of 1 at +0x10 and 0x20-byte entries from +0x20. `fn 0x002350E0` walks its entries and prints each string
  with `"%H%V%s"` through the printer, using per-entry x/y, a spacing value (+8), an extra gap after the Nth item
  (+0xC, +0x10) and a font (+0x14). (verified, Ghidra) Inferred: a caption/list layout used by the menu screens.
- Records 119 and 236 contain blocks whose first 8 bytes are `CAPT   ` (64 bytes each). Format: **unknown**.

## 9. The films' captions and the talks before a fight (verified: `film_captions`, `film_caption_light`, `talk_lines`; port `core/fight/film_captions.cpp`)

**Films.** While a film plays, `0x229710(n)` runs each frame, n = the pictures decoded so far, the skipped first ones counted. `0x2296B8` has
set `0x1CCAF30` (1: the pictures of the table are scaled by 50/60), `0x1CCAF34` (the caption to come; from `0x31D878 + 8 * film`) and
`0x1CCAF3C` (the first text of the film's file). The texts are those `0x1FECD0` lists at `0x39B128` (count `0x39B228`); `0x1FED98(i)`
gives one, or the filler `u32@0x356984` past the end.

- A caption is `{u16 flags, s16 from, s16 to, s16 text}`; a record whose text is negative ends the table. It shows for from <= n < to.
- `flags & 0xF` is the place: 1 → 3; 2, 3 → 1; 4, 5, 6 → 2 with the text before it at 1; 7 → 4; 8 → 5 with the text before it at 4;
  else 0. `flags & 0x400`: colour 0 and not 7, which the printer does not use.
- Alpha (`0x229330`): 0x80; `& 0x100` comes in, `(n-from) * 0x80 / (to-from)`; `& 0x200` goes out, `0x80 - (n-from) * 0x80 / (to-from-3)`,
  at least 0. The text before it, with place 4, stays at 0x80.
- Height (`0x2293B0`), by the lines: one: 0x16E, at place 3 0xC4, 4 0x160, 5 0x17E; two: places 0 to 3 0x160, 100, 0xFA, 0xB6; three:
  places 0 and 1 0x156, 0x5A. Other pairs read the stack in the original; the port uses the height of place 0. Font 7, colour 7, in a box
  of 0x280 x 0x30 at x 0.
- `0x22AAA8(on)` sends the text to a page of its own, cleared first; the display lays it over the film (the last part **inferred**). The
  port draws the text over the picture.

**Talks.** Before a story's last fights the record codes 0xA0 to 0xA3 print a line of the help texts for as long as it is said: `0x1FEE60(font, colour, y)`
text 0xE5, `0x1FEED8(font, colour, y, id)` text id when below 0xF1; box 0x280 x 0x18 at (0, y), y = `u32@0x357854`.

## 10. Unknown / next

- Which routine draws the DATA.BIN text records, and the exact meaning of 0x03 and 0x10.
- PAL language selection (`fn 0x00197C80`): NTSC-U returns 0 for the Japanese tables, and the English strings are
  separate pointers.
- The vertex-colour table of fonts 6–8 (`0x0030FA50`), decoded but not yet checked against a capture.
