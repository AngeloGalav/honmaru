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

### 2.1 The handler `0x1E0AA0` state by state (verified 2026-12-17: listing; diff test `main_menu_handler`)

Globals:
- the sub-state s = `0x197A28()` (u32 `0x357D44`); `next(k)` is `0x197A18(k)`, the pending sub-state
  (u32 `0x357D48`), which the loop tail swaps in;
- the cursor c (u32 `0x36C288`), "seen once" (u32 `0x36C28C`), the confirming pads' mask (u32 `0x36C290`);
- the counter t (s32 `0x356008`, gp−0x6B68) and the entry count n (s32 `0x357894`, gp−0x52DC);
- the pads' words, two ports each: press edges E0/E1 (`0x356028/2C`) and pulses P0/P1 (`0x356030/34`,
  input.md). D = P0 | P1 gives down − up = bit 14 − bit 12 and right − left = bit 13 − bit 15;
- `sfx(k)` is `0x2248A0(k, 0, 0x100)`; `wrap(lo, v, hi)` (`0x22B4A8`) gives hi when v < lo, lo when v > hi,
  else v. An entry's kind is the s8 at `0x36C154 + 0x1C·i`, its "needs two pads" byte the one at `+0x155`.

Unless a state says otherwise, it ends with t += 1.

- **0 (enter):** `0x250C38()`, `0x22A030(0)`, `0x22A980(0)`, `0x224C60(1)`, `0x224B78()`, `0x1AAA40()`,
  `0x1AC580()`, `0x1BE528()`, `0x231B00()`, `0x1E0688(0x30D600)`, next(1), n = `0x1E0968(0x36C150)`,
  `0x27D7B0()`, `0x27D800()`, `0x27CF70()`, `0x2702A0(0)`, `0x1AAED0(1)`.
- **1:** next(2) when `0x231730()` is 0.
- **2:** nothing more while `0x27D7E0()` is 0. Then `0x27CD50()`. If "seen once" is 0 and `0x1E21A0()` ≠ 0:
  c = 1, "seen once" = 1, `0x27CE88()`, next(3). Otherwise next(4).
- **3 (first-boot list):** `0x1E0690()` (the step list). d = down − up of D; c = wrap(0, c + d, 4); sfx(0xB)
  when d ≠ 0. When (E0 | E1) & 0x8F0: sfx(8), `0x1E2138(c & 0xFF)`, c = 0, next(4).
- **4:** `0x1E0690()`. If `0x1E2228()` ≠ 0: `0x27CF38()`, `0x27CF78()`, next(5). Otherwise as the end of 6.
- **5:** `0x1E0690()`. When `0x27CFD0()` ≠ 0 and (E0 | E1) & 0x800 (Start): sfx(8), `0x1E2238()`,
  `0x231AE8()`, `0x27CFE0()`, t = 0, next(6).
- **6:** `0x1E0690()`; while t < 0x10, t += 1 and return. Then: `0x36C290` = 0, t = 0, `0x27CEC8()`, next(7).
- **7 (the menu):**
  1. `0x1E0690()`; m = `0x1E05E0()` (pads present). d = down − up, h = right − left (of D). Any d or h
     sets t = 0.
  2. sfx(0xB) when d ≠ 0, or h > 0 with c = 1, or h < 0 with c = n − 1.
  3. On a kind-0 entry (ARCADE) with h > 0, c = n − 1 (TIME ATTACK). On a kind-5 entry (TIME ATTACK) with
     h < 0 or d ≠ 0, c = 1.
  4. Then repeat: if d ≠ 0, c = wrap(0, c + d, n − 2); stop when m > 1 or the entry's "needs two pads"
     byte is 0; else, if d is 0, d = 1.
  5. The confirming pads: 1 when E0 & 0x8F0, else 2 when E1 & 0x8F0, else none. With some, by the
     entry's kind k (read after step 4), after `0x27D888()` and `0x27CF70()`:
     - k = 9 (TEKKEN FORCE): when `0x1E2208()` is 0: sfx(0xA), `0x36C290` = the pads, `0x270088(1)`,
       `0x272990(1)`, `0x27DC28()`, next(8). Otherwise as k < 9.
     - k = 11 (OPTIONS) / 12 (THEATER): sfx(8), `0x197888(3 / 0xD, 0)`.
     - k < 9, 10, or above 12 (the launch): sfx(0xA), `0x201D48()`, `0x22A980(0)`, `0x1DE768()`,
       `0x1DD7F8(k, pads)`, `0x1F0340()`, `0x213C78()`, `0x1FE5B8()`, `0x2024A0(0)`, `0x2024A0(1)`,
       `0x2028B8()`.
     - Then t = 0.
  6. While t < 0x1E1, t += 1 and return. Then `0x250C78(0x3C, 0, 0, 0)`, t = 0, next(9).
- **8 (TEKKEN FORCE's card check):** nothing more while `0x27DC68()` is 0. Then `0x2702A0(1)`;
  `0x2735F0()` when `0x2729B0()` is 0. When the edges of the pads in `0x36C290` hold Start (0x800):
  sfx(0xA), `0x1E2218()`, `0x231AE8()`, then the launch of kind 9 as in 7.5 with `0x36C290` as the pads,
  then `0x27D888()`.
- **9 (idle → attract):** `0x1E0690()`; while t < 0x3C, t += 1 and return. Then `0x27D888()`,
  `0x27CF70()`, `0x196F60(1)`, and return without t += 1.

The app runs this per frame on a main-menu capture's RAM, after `input_frame` and the servicer `0x203E00`, then the
loop tail's `0x1978D0` and `0x214CB8` (loader.md §7). OPTIONS is entered by that switch. The launches
(`0x1DD7F8`) become screen changes; a switch to the title or THEATER is cancelled for now.

### 2.2 The menu's setup and its preloader (verified 2026-12-19: listings; diff tests `menu_preload`, `menu_setup`)

Port: `core/fight/menu_setup.{h,cpp}`.

**The preloader.** u32 `0x3564C0` points into a list of {check, request} routine pairs ended by 0.
`0x1E0688(list)` starts it, `0x1E0690()` = [`0x3564C0`] = `0x1E0630([0x3564C0])`. `0x1E0630(p)`: while the check
at p exists and returns non-zero, p += 8 and the pair's request runs; returns p. So each resource is requested
once the one before it has loaded, in the background of the menu. The menu's list, `0x30D600`:

| Check | Then request |
| --- | --- |
| `0x27D7E0` (slot 99, the menu's layout) | `0x27DCA0` (slot 100, the options hub) |
| `0x27DCD0` (slot 100) | `0x213C30` (the sound list `0x356BD0`, file 3) |
| `0x213C58` (that list loaded) | `0x27DC28` (slot 0x6B, Tekken Force's card page, unless u8 `0x36C2EF`) |
| `0x27DC68` (slot 0x6B, or the same byte set) | `0x27DCF0` (slots 0x65–0x6A, the options pages) |
| `0x27DDB0` (all six) | `0x1F0258` (slot 0x4C, the title) |
| `0x1F02A0` (slot 0x4C) | `0x1FE3C8` (the backdrop video) |
| `0x1FE498` (the video) | `0x1E0680` (nothing) |

The title's list `0x30D408` starts with the title, then the menu's layout.

- `0x27DC28`: `0x201AD0(0x6B, 1, 1, buffer 0x54)`. `0x1F0258`: `0x201AD0(0x4C, 0, 0, 0x205FC0(0))`,
  `0x24F080()` (u32 `0x357AFC` = 1), words `0x35689C`, `0x3568A0` = 0. `0x205FC0(o)` = `0x71E300 + o`.
- `0x1FE3C8`: in modes 1, 2, 5 slot 0x5D to buffer 0x77, file 1 when `0x1EC558()` (the low nine bits of
  u32 +0x50 of the block `0x1E2050()` all set), else 0; in mode 6 slot 0x5E, file 0, to buffer 0x8A; then u32
  `0x35697C` = 1. Other modes: nothing. `0x1FE498`: the same slot loaded → `0x35697C` = 2, returns 1; else 0.
- `0x1F0340` (leaving the front end): `0x215528` on slots 0x4C and 99–0x6B, `0x24F078()`, words `0x35689C`,
  `0x3568A0` = 0. `0x213C78`: words `0x3579D0`, `0x3579D4` = 0, the sound list flagged.

**State 0's and the panels' helpers.**

- `0x1E0968(to)`: copies the program's 11 entries (`0x30D4C8`, 0x1C bytes each) to `to`, without the kind-0xC
  entry (THEATER) while `0x1EC490()` is 0; returns how many.
- `0x27CD50`: per entry, a 0xB0-byte panel at `0x1E36CE0`: +0, +4 = 0, +8 = the entry's object id (+0x18),
  +0xC = the layout (block `0x27FBB0()` +0x14), +0x10 = `0x27FBC0(layout, id)`, +0x80, +0x90–0x9C = 1.0,
  +0xA0 = 0.
- `0x27CE18`: the 11 entrance timers `0x1E37470 + 4i` = 2i.
- What is shown, u32 `0x357724`: `0x27CE88` (the first-boot list) `0x24CDD8`, `0x197660(0xF)`, `0x27CE18`,
  `0x248750(0xC, 0)`, = 1. `0x27CEC8` (the menu) the same with the cursor entry's text (+8) and
  `0x2481F8(1)`, = 2. `0x27CF38` (the notice) `0x24CDD8`, `0x248750(0x10, 0)`, `0x197660(0xF)`, = 3.
- The notice box at `0x1E374A0`: `0x27CF78` opens it (+0, +4, +0x10, +0x14 = 0x8000; +0x20, +0x24 = 0x6E00,
  0x7840; +0x30, +0x34 = 0x9200, 0x8C40; +0x40, +0x44, +0x4C = 0; +0x48 = 0x10). `0x27CFE0` closes it (+0x40 =
  2, +0x44 = 0, +0x48 = 0x10). `0x27CFD0` = +0x4C.
- Bytes of the options block: `0x36C2EE` first-boot choice made (`0x1E21A0` = not yet), `0x36C2EF` Tekken
  Force's card checked, `0x36C2F0` the notice is pending. `0x1E2138(c)`: unless made, c = min(u8 c, 4),
  `0x197B08(c)` (u32 `0x357D68`), u8 `0x36C2B8` = c, made = 1.
- `0x1AAED0(force)`: with force, words `0x2AE630`, `0x2AE62C` = 0 and `0x24A690(i, 1)` for both players.
  Without, the same per player only when the fighter's file (s16 f+0x40) is not s16 `0x2AE634 + 2i`, which then
  takes it. `0x24A690(i, full)`: r = `0x1CE5D20 + 0x50i`; full: +0, +4, +8, +0xC, +0x10, +0x14, +0x18 = 0; else +0 =
  +4 and +0xC, +0x10, +0x14 = 0; then `0x24CDD8()` (u32 `0x3573D8` = 6).
- The fade block `0x1CE6610`: `0x250D40(f12 level, r, g, b)` holds a colour (level clamped to 0–128; +0 = 1, +4 =
  level, +8 = 0, +0xC = 0, +0x10 = 1). `0x250CD8(n, r, g, b)` fades in over n frames (+4 = 128, +8 = −(128 / n),
  +0x10 = n); n = 0 does nothing.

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

### 3.2 The handler `0x1E1A20` (mode 3) state by state (verified 2026-12-18: Ghidra, listing)

E = edges of both ports OR'd (u32 `0x356028` | `0x35602C`), Pu = pulses OR'd (`0x356030` | `0x356034`). The
current page index is u8 `0x357898` (gp − 0x52D8, "pg" below). First `0x273780(sub)`: u32 `0x3576AC` (gp −
0x54C4) = the sub-state (`0x273788` reads it back; the draw entry `0x27FDE8` picks the page's draw by it, with a
jump table at `0x32DC80`: sub 2 → `0x273C98`, 3 → `0x274A68`, 4 → `0x275518`, 5 → `0x2772C0`, 6 → `0x278C20`, 7 → `0x275D28`,
8 → `0x277B80`). Then by sub-state:

| Sub | Work |
|---|---|
| 0 | `0x27DCA0` (resource 100), `0x27DCF0` (resources 0x65–0x6A); sub 1 |
| 1 | when `0x27DCD0()` (resource 100 loaded, `0x201A88(100)`: u32 `0x2C1164 + 0x54·r` = 3) and `0x27DDB0()` (0x65–0x6A all loaded): `0x197550(0)`, `0x279130`, `0x22A980(0)`, pg = 0, sub 2 |
| 2 | pg = 0; `0x1E17B0(0x2B9DF0, E, Pu)`; `0x273998`; `0x273920(1)`; `0x278160(0)` |
| 3 | pg = 1; `0x1E17B0(0x2B9E08, E, Pu)`; `0x273FC8` with the seven target bytes of page 1's items 0–6; `0x273FA0(1)` |
| 4 | pg = 2; `0x1E17B0(0x2B9E20, E, Pu)`; `0x274E00` with page 2's items 0–3 target bytes; `0x274D98(1)` |
| 5 | pg = 3; when `0x1E2970(0x2B9E38)` = 0: sfx 8, `0x279130`, sub 2; then `0x276708(0x36C2B8)`, `0x276648(1)` |
| 6 | pg = 4; when E & 0x90: sfx 8, sub 2; `0x278160(1)`, `0x2786A8`, `0x277F00(1)` |
| 7 | pg = 5; `0x1E22B8(0x2B9E68, E, Pu)`; `0x2759B0`; `0x275988(1)` |
| 8 | pg = 6; `0x1E17B0(0x2B9E80, E, Pu)`; `0x2776A0(0, 0, u8 at page 6 item 2's target)`; `0x277610(1)` |
| 9 | `0x196F60(2)`, and nothing more |
| other | — |

Then (all subs but 9): `0x1E1468(page pg)` (page pg is at `0x2B9DF0 + 0x18·pg`), and on pg = 3 the controller
pages' per-port pass (below, not ported).

### 3.3 The page navigator `0x1E17B0(page, E, Pu)` and its helpers

Page record (0x18 bytes, §3): +0 items, u8 +4 count, u8 +5 cursor, u8 +6 / +7 the DEFAULT row's "asked" / "yes".
Item (0x18 bytes): +0 u8 *target, +4 on-change routine (or 0), +8 default / argument byte, +0x10 s8 type,
+0x11 s8 number of choices.

1. Nothing when u8 `0x1CD58C1` ≠ 0 (`0x231730`).
2. d = bit 13 − bit 15 of Pu (right − left). c' = `0x22B4A8(0, c + (bit 14 − bit 12 of Pu), count − 1)`:
   the wrap of §2, w(lo, v, hi) = v < lo ? hi : v > hi ? lo : v. The cursor byte = c'; when it changed: sfx 0xB,
   +6 = +7 = 0.
3. I = the item at the cursor. Type 4 (slider): `0x1E1680(page, I, d)`. Type 3 (choice): `0x1E1710(page, I, d)`,
   then as type 9. Type 9 (DEFAULT): when +6 ≠ 0, `0x1E1680(page, I, −d)`. Other types: nothing here.
4. When E & 0xF0 and 1 ≤ type ≤ 10, by type (jump table `0x30D800`):
   - 1 (submenu): sfx 8, `0x197A18(u8 I+8)`, `0x279130`.
   - 2: sfx 8, *target = u8 I+8.
   - 5: sfx 8, the on-change routine with 0.
   - 9 (DEFAULT): +6 = 0 → sfx 0xB, +6 = 1. +6 ≠ 0 and +7 = 0 → sfx 0xB, +6 = 0. +6 ≠ 0 and +7 ≠ 0 → sfx 8,
     `0x1E15D0(page)`.
   - 10 (EXIT): sfx 8, `0x197A18(u8 I+8)`, the cursor = 0.
   - 3, 4, 6, 7, 8: nothing.

`0x1E1680(page, I, d)`: v = *target + d; v < 0 → 0; v ≥ s8 I+0x11 → s8 I+0x11 − 1. When v ≠ *target: sfx 0xB,
*target = v, the on-change routine (if any) with v; returns 1. Else 0. (On type 9, target is +7, the yes/no.)
`0x1E1710(page, I, d)`: v = *target; when d ≠ 0, v = w(0, v + d, s8 I+0x11 − 1) (low byte). When v ≠ *target:
sfx 0xB, *target = v, the routine with v; returns 1. Else 0.
`0x1E15D0(page)`: for each item with a target: type 9 → +6 = +7 = 0; else *target = u8 I+8 and the routine (if
any) is called with (u8 I+8, target).

`0x1E1468(page)`: for each item u (count re-read each pass):
1. On the cursor's row: `0x2738F0(u)`, `0x273F70(c)`, `0x274D68(c)`, `0x2775E0(c)`. Each is the same
   "current row" setter for a page block. With B = `0x1E34C2D` / `0x1E34C7D` / `0x1E34CCD` / `0x1E34DBD`:
   u8 B+2 = u8 B+1, u8 B+1 = the row, u8 B = (B+2 ≠ row).
2. By the item's type:
   - 6: `0x2756B0(+6 = 0 ? 1 : 0)`.
   - 9: with +6 = 0, `0x276528(0)`, `0x274C08(0)`, `0x273E38(0)`. With +6 ≠ 0, the same with 1, then by +7:
     `0x276540(v)`, `0x274C00(v)`, `0x273E30(v)`, where v = (+7 ≠ 0).

The setters:
- `0x273E30(v)`: u32 `0x357C3C` = v. `0x273E38(v)`: u32 `0x357C38` = v.
- `0x273920(v)`: u8 `0x1E34C29` = v.
- `0x278160(v)` = `0x278118(v)`: s16 +0x52 (shown) = v on each object of the layout `0x1E34E2C`
  (u32 `0x1E34E28` objects, pointers from `0x1E34E30`).

### 3.4 Page 0: its update `0x273998` and draw `0x273C98`

Block K = `0x1E34C20`:
- u32 K+4 is the page's layout L (objects: u32 L+0x28, pointers at L+0x30);
- u8 K+9 the "draw" flag (`0x273920`), u8 K+0xD "row changed", u8 K+0xE the row, u8 K+0xF the previous row;
- s16 K+0x10 the help text shown.

`0x273998`:
1. Nothing until `0x201A88(100)`; nothing while `0x2791B0(K)` ≠ 0 (the entrance runs).
2. Every object of L: s16 +0x52 = 1.
3. o = object 0x6E (`0x2358F8(L, id)`), r = the object with the id at `0x32D6F0 + 4·row`: f32 o+0x44 = r+0x44 −
   6.0; u32 o+0x5C = `0x2481F8(K+0xD)`.
4. Objects 200–206: `0x2368E8(obj, 0x2E1EF0)`; the row's object: `0x2368E8(obj, 0x2E1EE0)`.
5. Objects 400 … 0x196: for each id from 400 to 0x196, `0x2368E8(obj, 0x2E1F00)` then
   `0x2368E8(object 0x196, 0x2E1F20)`.
6. The row's object (id at `0x32D730 + 4·row`): `0x2368E8(obj, 0x2E1F10)`; when that id is 0x196, also
   `0x2368E8(object 0x196, 0x2E1F30)`.
7. The help id h = 0x13 + row (rows 0–6; u32 `0x35769C`, gp − 0x54D4, keeps it). When h ≠ s16 K+0x10:
   `0x248750(h, 0)` and K+0x10 = h.
8. `0x248758(h, buf)` (a 0x400-byte buffer on the stack), then `0x234710(0x1E34900, buf, 6, 7)` (the help box
   text, font 6, colour 7).

`0x273C98`, when u8 K+9 = 1 and `0x201A88(100)`:
1. `0x24CC60(1.0)`.
2. `0x24CD40(1.0, R, i)` for (R, i) = (`0x1E34A60`, 2), (`0x1E349E0`, 3), (`0x1E34A20`, 4), and, when u32
   `0x3576A8` (gp − 0x54C8) = 1, (`0x1E349A0`, 6). `0x24CD40` sets the panel list `0x1CE5ED0` (`0x248160`,
   `0x248170` → `0x235610`; `0x24CA18`; `0x235968(1.0, 0x1CE5ED0)`) and draws its object i with
   `0x2367E8(obj, R)`.
3. Object 900 of L, when it exists: s16 +0x52 = 0.
4. Each object of L: id (u32 +0x54) 5 → `0x2367E8(obj, 0x1E34920)`, 7 → `0x2367E8(obj, 0x1E34960)`, else
   `0x236EB8(obj)`.
5. K+9 = 0.

`0x2791B0(K)` (the entrance, for every page; page 0's branch):
1. When u32 K+0x30 = 1: `0x279130`, u32 `0x357700` (gp − 0x5470, "t") = 0, K+0x30 = 0.
2. When t > 0x10: u32 `0x3576A8` = 1, return 0.
3. Page 0 (sub 2), when `0x201A88(100)`:
   - f32 `0x1E34994` = −168.0;
   - `0x272EF0(−68.0, −204.0, 0, 6, t, 5, L, 0x1E34920)`;
   - `0x273220(8.0, 0, 6, t, 7, L, 0x1E34920)`;
   - `0x273790(6, 0x10, t)`.
4. Then t += 1, u32 `0x3576A8` = 0, return 1.

The entrance helpers:
- `0x272EF0(a, b; lo, hi, t, id, L, R)`: when object id exists, its +0x52 = 1, and when lo ≤ t ≤ hi (unsigned),
  f32 R+0x30 = ((a − b) / (hi − lo))·(t − lo) + b (each integer converted as a signed int).
- `0x273220(a; lo, hi, t, id, L, R)`: object id's +0x52 = 1. When lo ≤ t ≤ hi, with u = t − lo and w = hi − lo
  (converted as unsigned): f32 R+0x54 = a·u / w; R+0xD4 = R+0x114 = R+0x154 = u / w.
- `0x273790(lo, hi, t)`: when lo ≤ t ≤ hi, with i = ((t − lo)·6) / (hi − lo):
  - objects 5 and 7 of L: +0x52 = 1;
  - the objects with ids at `0x32D6D0 + 4(i + 1)` and at `0x32D6B0 + 4i`: +0x52 = 1.

`0x279130` resets every page:
1. For each page block: K+0x30 = 1 and its reset routine: `0x273858`, `0x273EE0`, `0x274CD8`, `0x276418`,
   `0x2756B8`, `0x277550`, `0x277D98`.
2. Then `0x197660(0xF)`.

`0x273858`, page 0's reset, when `0x201A88(100)`:
1. `0x2700C0(K, 5, 7, 0x1E34920)`: the 0x50-byte record at K, passed by value.
2. Every object of L: +0x52 = 0.
3. `0x1E2B30`.

The other pages' resets (2026-12-19; listings and the diff test `options_page_resets`). Each does nothing until
its slot is loaded:

| Page | Reset | Slot | Block K | `0x2700C0(K, a, b, R)` | Also |
|---|---|---|---|---|---|
| 1 | `0x273EE0` | 0x65 | `0x1E34C70` | 5, 7, `0x1E34920` | |
| 2 | `0x274CD8` | 0x66 | `0x1E34CC0` | 5, 7, `0x1E34920` | |
| 3 | `0x276418` | 0x67 | `0x1E34D60` | 0x3ED, 0x3EF, `0x1E34920` | objects 0x4B0, 0x4B1, 0x4B3: `0x2368E8(obj, 0x2E1EF0)`; f32 `0x1E34994` = −168.0 |
| 4 | `0x2756B8` | 0x68 | `0x1E34D10` | 5, 7, `0x1E34920` | `0x248750(0x90, 0)`, `0x248750(0x44, 0)` |
| 5 | `0x277550` | 0x69 | `0x1E34DB0` | 5, 7, `0x1E34920` | |
| 6 | `0x277D98` | 0x6A | `0x1E36B98` | by u32 `0x3576C8`: 0xC355, 0x9C45, 0x7535, 0x4E25, 5 (above 4: no call); 7; `0x1E34AA0` | f32 `0x1E34AD8` += 4.0; `0x3576C8` = 4, `0x357C84` = 1, words `0x3576CC`–`0x3576E0` = 0 |

All of them then put s16 +0x52 = 0 on every object of their layout (u32 K+4).

- `0x2700C0(K, a, b, R)`: six 4×4 matrices at R, each copied by `0x1D5990(to, from)` from an object's +0x10: +0
  object a and +0x40 object b of K's layout; +0x80, +0xC0, +0x100, +0x140 objects 6, 3, 4, 2 of the panel list
  `0x1CE5ED0` (`0x24CF90`, `0x24CFD0`, `0x24D010`, `0x24D050`). The header and the help box are drawn with these, so
  without them they are invisible.
- `0x1E2B30`: for p = 0, 1: the row (u8 +5) of page `0x1E2950(p, 0x197558())` = 0 and u32 `0x357680 + 4p` = 0
  (`0x26FF80`).

**The port** (core/fight/options_menu.cpp, verified 2026-12-18). The diff tests use
`T4R_FIGHT_STATE=build/ref/options_menu/ee.bin` and all pass with 0 mismatches:

| Test | Routine | Samples |
|---|---|---|
| `options_handler` | `0x1E1A20`, all subs; the sub-pages' own routines run as the originals | 300 |
| `options_navigate` | `0x1E17B0`, pages 0, 1, 2, 6, the option bytes across their range | 400 |
| `options_reset_pages` | `0x279130` | 30 |
| `layout_options_page0` | `0x273C98`, RAM and the GS stream compared | 240 |

Hand-made mutants: 17 of 18 are killed. The survivor is the bound of the row-colour loop (200 … 0xCE): it
re-applies the colour each object already has, so it cannot be seen unless an object's colour was disturbed.

`options_navigate` caught one wrong fact on its first run. `0x1E15D0` calls the on-change routine with
(default, target), not with no arguments: the volume routines index their tables with a0.

### 3.5 The other pages' work and draws (verified 2026-12-23: Ghidra, listings; diff tests `options_pages`, `options_entrances`, `options_pages_draw`)

A page's block K has the shape of §3.4: GAME `0x1E34C70` (file 0x65), SOUND `0x1E34CC0` (0x66), DISPLAY `0x1E34D10` (0x68), CONTROLLER `0x1E34D60` (0x67), CARD `0x1E34DB0`
(0x69). Each update waits for its file and for the entrance (`0x2791B0(K)`), shows every object, then sets colours (`0x2368E8` from the rows at `0x2E1EE0`: +0 the picked
title, +0x10 a title, +0x20 a square, +0x30 the picked square, +0x40 the answer not picked, +0x60 a changed value, +0x70 a usual value), pictures (`0x236848(to, from)`: a value
takes the picture of a hidden object) and the help text (u32 `0x35769C`; printed at `0x1E34900`).

- **Draws.** All five are §3.4's draw with their own K, file and title: ids 5 and 7, on CONTROLLER 0x3ED and 0x3EF. On CONTROLLER and DISPLAY the frame hangs 12.0 lower.
- **GAME** (`0x273FC8`): the values' objects 500 (difficulty: pictures 600, 500, 601, 603, 602), 510 (rounds: 701 + n), 520 and 521 (time, two parts), 530, 540, 550 (off or
  on). Yes and no are 560 and 561, shown when u32 `0x357C38` = 1, lit by `0x357C3C`.
- **SOUND** (`0x274E00`): 700 (stereo or mono 701), 610/611 and 620/621 the volumes (10 takes both, else the digit's id from `0x32D5B8`), yes and no 710, 711 (`0x357C40`, `0x357C44`).
- **CONTROLLER** (`0x276708`): a column for each port, the second's ids 1000 higher; one word for each port at `0x357C50` (row), `0x357C58` (the row before), `0x357C60` (button being
  set, 8 = none), `0x357C68` (asked), `0x357C70` (yes), `0x3576A0` (help), `0x3576C0` (row changed). A missing pad hides its 40 objects (`0x2E1DA0`) and says so. The eight buttons'
  objects are at `0x32D650`, their actions' at `0x32D610`, an action's picture at `0x32D5E0 + 4·action` (the actions: the options block + 0xB, 8 bytes a port).
  `0x276560` skips the vibration's row on a pad without it.
- **DISPLAY** (`0x2759B0`, keys `0x1E22B8`): the picture's place is two s8 at `0x36C2E4 + 2·video mode`, with the usual place, the most and the least at `0x2B9F58 + 6·mode`; 0x10
  resets, 0x80 turns SOFT/SHARP (u8 `0x36C2E3`) in the usual video mode, 0x60 leaves. Text by u8 `0x3576B8`: 0 the place, 1 reset, 2 and 3 sharp and soft.
- **CARD** (`0x2776A0`): 600 (auto save, on or off 601).
- **Entrances**: `0x273E40`, `0x274C10`, `0x276080`, `0x275760`, `0x277488` (from, to, step): objects come in one after the other, by (step − from)·n / (to − from).

### 3.6 RECORDS (verified 2026-12-23: Ghidra, listings; diff tests `records_page`, `records_page_draw`)

Five pages, 640 apart: score 0, Training 1, Time Attack 2, Survival 3, use 4 (u32 `0x3576C8`), with their layouts at `0x1E366B0`, `0x1E361C0`, `0x1E35CD0`, `0x1E357E0`,
`0x1E352F0` and a shared one, `0x1E34E00`. Scroll `0x3576CC` (69 a row, down to −0x450), row in sight `0x3576D0` (0–3), row in all `0x3576DC`, one character's list `0x3576E4` of
row `0x3576E0`; the scroll and row to come back to `0x3576D8`, `0x3576D4`.

- `0x2786A8`: left and right turn the page, up and down move (sound 0xB; once more at an end), 0x60 opens one character's records and closes them (pages 1–3). Views
  `0x1E36BF0` (scrolled) and `0x1E36C30` (still) are the layout's view moved by 640·page.
- `0x1FDBD0(kind)`: a kind's best records in order, in rows of 0x18 at `0x39AF38` {place, character, file, —, value, three letters}: 0 Time Attack, 1 Survival, 2 use
  (`0x1EB7F0`), 3 Training, 4 score. The same record has the same place.
- `0x27AC90` fills the rows: times in hundredths, frames·100/60, at most 99:59.99; score at most 999999. A digit object is itself a 0, else it takes object 0x2773 + d's picture. The
  help for one character is put together from two texts, the name after the "(" .
- `0x278C20` draws it: the frame, heads (`0x27B350`), the mark, and the rows from −scroll/69 to three below (`0x27B630`), inside the window x 50–600, y 0x45–0x161.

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

### 8.1 The handler `0x1E4A68` state by state (verified 2026-12-18: Ghidra, listing)

Records: P = `0x36C340` (`0x1E4FD8`), the two players at P and P+0x68 (Q₀, Q₁); S = `0x36C410` (`0x1E4FE8`). Kind
k = u32 `0x2A8BF8`. Pad words of port c: edges u32 `0x356028 + 4c`, pulses u32 `0x356030 + 4c` (input.md).
Nothing happens while `0x1DE0E8()` ≠ 0. Otherwise, by sub-state `0x197A28()`:

| Sub | Work |
|---|---|
| 0 | `0x1A8F30`; S+0x90 = 0 when `0x1978A0()` = 6, else 1; when k = 4, u8 `0x2A8C06` = 0; `0x221DD0`, `0x250C38`, `0x26BD18`. Stop here when `0x201BA0()` = 0 or `0x222938()` ≠ 0. Then `0x22A030(0)`, `0x1E47A0(S, P)`, `0x1E36B8(S, P, 1)`, `0x1F7410`, `0x1FE3C8`, `0x225348(k)`, `0x224C60(1)`, `0x224B58(2)`, sub 1 |
| 1 | when `0x1F74D8()`, then `0x1FE498()`, then `0x2253C8(k)` are all non-zero (each asked only if the one before was): `0x1F7538`, `0x1F6B88`, `0x1FE520`, `0x197660(0x24)`, sub 2, S+0xC = 0x2D, `0x225418(k)`; when S+0x8C = 0, `0x222F60(0)` and `0x222EF0(0)`; `0x1E4FB0(0)` |
| 2 | r = `0x1E4680(S, P)`. r = 0: S+8 decreases by 1 while > 0 (signed). r ≠ 0: sub 3 when `0x2025C0(0)` and then `0x2025C0(1)` are non-zero. Then `0x1E36B8(S, P, 0)`, `0x1F7288(P, P+0x68, S+8)`, `0x1FE668` |
| 3 | `0x1F7288(P, P+0x68, S+8)`, `0x1FE668`; S+0xC decreases by 1; below 0 → sub 4 |
| 4 | `0x1E48A0(S, P)`, `0x1F7670`, `0x1FE5B8`, `0x222F80(−1, 0x78, 0)`, `0x197888(4, 0)` |

After the switch: when `0x197A28()` > 1 (signed), `0x1E30D8(S, P)` (an empty routine), and when u8 `0x2A8BFD` ≠ 0,
`0x1E30E0()`. S+8 is the select countdown in frames (0x708 at the start, 30 s; the draw driver gets it).

### 8.2 The players' frame `0x1E4680(S, P)` and its helpers

1. For each Q: u8 Q+0x20 = u8 Q+0x21 (the state requested last frame becomes current; `0x1E3810`).
2. For i = 0, 1: u8 Qᵢ+0x22 = low byte of `0x1E4070(S, Qᵢ, Q₁₋ᵢ)` (§8.3).
3. For each Q: `0x1E3C68(Q)`: with s = s8 Q+0x20, Q+0x28 / +0x2C / +0x30 = the bytes at `0x30EF20 + 3s` + 0 / 1 / 2.
4. `0x1E34F8(S, P, 0)`, `0x1E34F8(S, P+0x68, 1)`.
5. Returns 1 when u8 Q₀+0x22 ≠ 0 and u8 Q₁+0x22 ≠ 0.

`0x1E34F8(S, Q, c)`, the fighter file stream of port c, by u32 Q+0x1C:
- 0: f = Q+0x10; when f ≠ Q+0x14: `0x1E34A0(c, f)`, `0x2024A0(c)`, `0x202608(c)`, f = Q+0x10 again, Q+0x1C = 1,
  Q+0x18 = f. Then when f ≥ 0, Q+0x14 = f.
- 1: when Q+0x10 = Q+0x18: if `0x2025C0(c)` ≠ 0, u32 S+0x9C+4c = Q+0x18 and Q+0x1C = 0. Otherwise
  `0x202598(c)`, Q+0x1C = 2.
- 2: when `0x2025E0(c)` ≠ 0: Q+0x1C = 0, Q+0x14 = −1.

`0x1E34A0(c, f)`: R = u32 `0x2A9420 + 4c`; s16 R+0x48 = f; s16 R+0x42 = s16 at `0x30E100 + 0x1C·f` (`0x1E2DE8`);
u32 R+0x44 = u32 at `0x30E10C + 0x1C·f` (`0x1E2E40`); s16 R+0x40 = (R+0x42 = 0x12 ? s16 R+0x40 : u32 at
`0x30E108 + 0x1C·f`) (`0x1E2E08`), in that order. (f is read back as s16 R+0x48.)

`0x1E36B8(S, P, force)`, the preload rotation. With t = s32 u32 `0x356018` (the frame counter, `0x197C90`), for
i = 0, 1 (Q = Qᵢ): when (t + i) mod 3 = 0 or force: repeat { Q+4 += 1, wrapped: < 0 → 20, > 20 → 0 } until bit
(Q+4) of Q+0x24 is set and `0x1E2DD8(Q+4)` ≠ 0. Then when (t + 2) mod 3 = 0 or force: S+0x10 += 1, wrapped: < 0 →
S+0x88 − 2, > S+0x88 − 2 → 0. (mod is C's truncating remainder.)

`0x1E2DD8(slot)` = bit (slot & 31) of u32 `0x35789C` (the unlocked select slots).

`0x1E47A0(S, P)` (sub 0): m = number of slots 0–20 with `0x1E2DD8` ≠ 0; mask = OR of 1 << (u16 slot & 31) over
the 20 grid cells whose slot is not 0x15; S+0x94 = 0; for i = 0, 1: s8 Qᵢ+0x23 = i, u8 Qᵢ+0x20 = u8 Qᵢ+0x21 = 0,
Qᵢ+4 = `0x20E038(m)`, Qᵢ+0x64 = (i ≠ 0), Qᵢ+0x24 = mask.

`0x1E48A0(S, P)` (sub 4), for i = 0, 1 with Q = Qᵢ, k re-read each time:
- when `0x197BF0(i)` ≠ 0: u32 `0x357D7C + 4i` = 0 (`0x197BA8`), u8 `0x36C2EB + i` = low byte of Q+0 (`0x1E22A0`);
- k = 3: u16 `0x2A8C3E + 4i` = u16 Q+0x60, then as the next row;
- k ∈ {0, 1, 2, 3, 5, 6, 9, 10}: when `0x197BF0(i)` ≠ 0, u32 `0x3578A0 + 4i` = Q+0x40 (`0x1E50A0`); u8 `0x2A8C06` = 1;
- k = 4: with b = `0x2A8C61 + 13i`: u8 b+9 = 0, u8 b+0xA = u8 Q+0x38, u8 b+0xC = u8 Q+0x34, u8 b+j = u8
  Q+0x40+4j for j = 0..7;
- k ∈ {7, 8}: u32 `0x3578A0 + 4i` = Q+0x40, u32 `0x3578A8 + 4i` = 0 (`0x1E50B8`), u8 `0x2A8C06` = 1.

### 8.3 One player's step `0x1E4070(S, Q, O)`

c = s8 Q+0x23 (the port), e / p = its edges / pulses. The state is s8 Q+0x20; as unsigned ≥ 16 → return 0.
"→ n" sets u8 Q+0x21 = n (next frame's state). The return value is 0 unless stated.

| State | Work |
|---|---|
| 0 | u8 Q+0x22 = 0; Q+0x40..0x5C = −1; `0x1E3820(S)` (S+8 = 0x708). By k: 0, 1, 2, 10: by `0x1E5030(c)` (bit 0 `0x1E4FF8(c)`, bit 1 `0x197BF0(c)`): 2 → 3, 0 or 1 → 0xB, 3 → 0xE, then `0x1E3840(Q)`; other values, `0x1E3840` only. 3: → 3, `0x1E3850(Q, c)`. 4: → 1 if `0x197BF0(c)` else 0xC, `0x1E38A0(Q, c)`. 5, 6, 9: → 3 if `0x197BF0(c)` else 0xD, `0x1E3840`. 7, 8: → 3 if `0x197BF0(c)` else 9, `0x1E3840`. Then Q+0x1C = 0, Q+0xC = Q+0x14 = Q+0x18 = −1. When `0x1E4FF8(c)` = 0 and the cell's slot (u16 at `0x30F078 + 6·Q+0`) ≠ 0x15: Q+8 = that slot, Q+0x10 = `0x1E2F50(slot, 0)`. Otherwise Q+8 = `0x1E2FA0(0x1E5070(c))`, Q+0x10 = `0x1E5070(c)` |
| 1 | `0x1E3A28(Q, p)`; when e & 0x8F0: sfx 9, → 2 |
| 2, 3 | `0x1E3928(S, Q, e)`. In state 2: e & 0x800 (Start): sfx 9, then "decided" below; else when e & 0x100 and `0x1E3BA8(Q)` ≠ 0: → 1, return 0; else "decide". In state 3, "decide". **Decide**: `0x1E3CA8(S, Q, e, O)`; 0 → return 0. **Decided**: when u8 `0x2A8C06` = 0, with f = Q+0x10, by k: 0 and 5: `0x1E8950(0x2A8BF8, f)`; 2: `0x1E9438(0x2A8BF8, f)`; for those three, then `0x1E3C28(O, 0x1E7AF8(f, 0))`. 3: `0x1E8E10(0x2A8BF8)`. 6: `0x1E98E8(0x2A8BF8)`. 9: `0x1E9728(0x2A8BF8, f)`. Then for k < 11 (unsigned): k = 4 → 0xD; k ∈ {0, 2, 5, 9} → 5; k = 3 → 4; else → 0xE (the jump table at `0x30F000`) |
| 4 | `0x1E3AB0(Q, e, p)`; e & 0x100: `0x1E3BA8(Q)`, → 3; else e & 0xF0: sfx 9, → 5 |
| 5 | when c = s8 of `0x197AF8()` (u32 `0x357D64`): `0x1E3618(S)`, → 7, S+0x98 = c, return 0. Else S+0xA4 = 0, → 0xE |
| 6 | `0x1E3618(S)`, S+0x98 = c, → 7 |
| 7 | S+0x94 = 1; when `0x1E3140(S, Q, c)` ≠ 0: S+0x94 = 2, → 0xE |
| 8 | when `0x1E3348(S, Q, e)` ≠ 0: → 0xE; else return 0 |
| 9 | when u8 O+0x20 = 0xE: Q+0 = O+0, → 10; else return 0 |
| 10 | with c' = s8 O+0x23: `0x1E3928(S, Q, pulses of c')`; e' = edges of c'; e' & 0x100: `0x1E3BA8(O)`, Q → 9, O → 3. Else when `0x1E3CA8(S, Q, e', O)` ≠ 0: Q → 0xF, O → 6 |
| 12 | Q+0x34 = O+0x34, then as 11 |
| 11 | when `0x1DE450(c, 1)` = 0 return 1. Else → 0; S+4 \|= 1 << c when that bit was clear; sfx 8 |
| 13–15 | return 1 |

sfx n is `0x2248A0(n, 0, 0x100)`.

Helpers:
- `0x1E3820(S)`: S+8 = 0x708. `0x1E3830(S)`: S+8 < 0x3C (signed): the countdown's last second.
- `0x1E3840(Q)`: Q+0x38 = 0, Q+0x34 = 1. `0x1E3850(Q, c)`: `0x1E3840`, then Q+0x60 = u16 `0x2A8C3E + 4c`.
- `0x1E38A0(Q, c)`: Q+0x38 = 0, Q+0x34 = u8 `0x2A8C6D + 13c`, Q+0x40..0x5C = −1.
- `0x1E38F8(Q)`: Q+0 = 8 (RANDOM) ? Q+4 : u16 at `0x30F078 + 6·Q+0`.
- `0x1E4FF8(c)` = 1 − bit c of u32 S+4. `0x1E5030(c)` = `0x1E4FF8(c)` \| `0x197BF0(c)` << 1.
- `0x197BF0(c)` = u32 `0x357D84 + 4c` (the port is playing). `0x197AF8()` = u32 `0x357D64`.
- `0x1E2F10(slot)` = s16 at `0x2BA626 + 0xC·slot` (the costume count). `0x1E2C90(n)` = u16 at `0x30ED80 + 8n`.
- `0x1E4FB0(v)`: S+0x8C = v.
- `0x1E3928(S, Q, e)`, the cursor move: nothing unless e & 0xF000. Direction d (index into the cell's {up,
  down, left, right} bytes at +2): when S+0x90 = 0, right (0x2000) → 3, else left (0x8000) → 2, else up (0x1000) →
  0, else down (0x4000) → 1; when S+0x90 ≠ 0, right → 1, else left → 0, else up → 3, else down → 2, else 0.
  n = byte at `0x30F078 + 6·Q+0 + 2 + d`. When `0x1E2DD8(u16 slot of cell n)` ≠ 0, or n = 8: Q+0 = n and sfx 8.
- `0x1E3A28(Q, p)`, the pick count: d = bit 13 − bit 15 of p; v = Q+0x34; v' = v + d when d ≠ 0 and v + d < 9
  (unsigned), else v; then v' > 8 → 8, v' = 0 → 1; sfx 8 when v' ≠ v; Q+0x34 = v'.
- `0x1E3AB0(Q, e, p)`, the handicap: d = bit 13 − bit 15 of p; when d ≠ 0: d = −d when Q+0x64 = 0; d ×4 when
  e & 0xA000 = 0; v' = v + d clamped to [1, 150] (signed); sfx 8 when changed; Q+0x60 = v'.
- `0x1E3BA8(Q)`, take back the last pick: with n = Q+0x38 (signed) ≥ 1: f = Q+0x3C+4n, that word = −1,
  Q+0x38 = n − 1, Q+0x24 \|= 1 << (`0x1E2FA0(f)` & 31), sfx 9. Returns n < 1.
- `0x1E3B48(Q, f)`, record a pick: word Q+0x40+4·Q+0x38 = f, Q+0x24 &= ~(1 << (`0x1E2FA0(f)` & 31)),
  Q+0x38 += 1.
- `0x1E3C28(Q, v)`: Q+0x10 = v when `0x197BF0(s8 Q+0x23)` = 0.
- `0x1E4D98(slot, i, step)`, the next unlocked costume: n = `0x1E2F10(slot)`; n < 1 → returns
  `0x1E2F50(slot, 0)` (a file, not an index); else i' = (i + step) mod n (truncating), and while
  `0x1E2DA0(0x1E2F50(slot, i'))` = 0 it recurses with (slot, i', 1). Returns i'.
- `0x1E7AF8(f, j)`: (a, b) = the u32 pair at `0x36C5A0 + 8j`; when `0x1E2F50(a, b)` = f, b = `0x1E4D98(a, b, 1)`;
  returns `0x1E2F50(a, b)`.

### 8.4 The decision `0x1E3CA8(S, Q, e, O)` and the stage pick

The decision:
1. slot = `0x1E38F8(Q)`; Q+8 = slot; when Q+0 ≠ 8, Q+0x10 = `0x1E2F50(slot, 0)`.
2. n = `0x1E2F10(slot)`.
3. The costume j:
   - When `0x1E3830(S)` = 0: return 0 unless e & 0xF0. The four bytes B are `0x30EF50` (n ≤ 2),
     `0x30EF54` (n = 3) or `0x30EF58` (n ≥ 4), values `00 00 01 01 | 00 02 01 01 | 00 02 01 03`. j = B[0] for
     e & 0x80, else B[1] for 0x10, else B[2] for 0x40, else B[3] for 0x20.
   - When the countdown runs out, j = `0x20E038(n)`.
4. slot = 15 with n = 4: j ^= 2.
5. When `0x1E2DA0(0x1E2F50(slot, j))` = 0: j = `0x1E4D98(slot, j, 1)`.
6. For each of O's picks (u = 0 .. O+0x38 − 1, the bound re-read each pass): when the word O+0x40+4u equals
   `0x1E2F50(slot, j)`, step j. Below, "step j" means: slot < 7, or 9 ≤ slot ≠ 15: j = (j + 1) & 1; slot 7–8:
   2 → 0, else j ^ 1; slot 15: j ^= 1.
7. f = `0x1E2F50(slot, j)`; Q+8 = slot, Q+0x10 = Q+0xC = f.
8. sfx 9, sfx 1, then the voice `0x224A48(0, 0x1E2C90(0x1E2FF8(f)), 1, 0x100)`.
9. When u8 `0x2A8C06` ≠ 0 and exactly one of `0x197BF0(0)`, `0x197BF0(1)` is non-zero: g = `0x1E5070(u8
   0x2A8C22)`; s' = `0x1E2FA0(g)`, j' = `0x1E2F80(g)`; step j' against f as in step 6 (with s'); O+0x10 =
   `0x1E2F50(s', j')`.
10. `0x1E3B48(Q, f)`.
11. Returns Q+0x34 ≤ Q+0x38 (unsigned): all of this player's picks are made.

`0x1E3618(S)`, the stage list:
1. S+0x88 = 0.
2. For stage t = 0..25, when the unlock test at u32 `0x2BC398 + 0xC·t` (called with no arguments) is
   non-zero: S+0x14+4·S+0x88 = t, S+0x88 += 1. The tests are `0x1E9E98` (returns 1: stages 0–9) and
   `0x1E9EA0` (returns 0: 11–15, 17–25), and for stage 10 `0x1E9EA8` → `0x1EC428`, for stage 16 `0x1E9EC8` →
   `0x1EC3D8`.
3. Then the list ends with 0x1A (RANDOM): S+0x84 = 0, S+0x80 = S+0x88 (the cursor starts on RANDOM),
   S+0x88 += 1.

`0x1E3140(S, Q, c)`, the stage pick, with p / e the port's pulses / edges:
1. a = bit 13 − bit 15 of p.
2. t = (u8 Q+0x22 ≠ 0 ? `0x197A98()` (u32 `0x357D5C`) : S+0x14+4·S+0x80).
3. When t ≠ 0x1A, with v = u32 `0x2BC390 + 0xC·t` (`0x1E9EE8`, the stage's variants):
   - b = 0 when v < 2, else bit 14 − bit 12 of p.
   - S+0x84 += b. When b ≠ 0: below 0 → S+0x84 = 0 and b = 0; then S+0x84 ≥ v → S+0x84 = v − 1 and b = 0.
   - When t = 0x1A, b = 0.
4. sfx 8 when a or b ≠ 0.
5. S+0x80 += a, wrapped to [0, S+0x88 − 1].
6. When e & 0xF0 = 0 and `0x1E3830(S)` = 0: S+0x84 = 0 when a ≠ 0; return 0.
7. Otherwise:
   - sfx 9; i = S+0x80.
   - When the entry i is 0x1A: i = S+0x10, and S+0x84 = 0 when v' < 2, else `0x20E038(v')`, where v' =
     `0x1E9EE8` of the entry S+0x10.
   - `0x197A88(entry i)` (u32 `0x357D5C` = the stage); return 1.

Not ported, called as they are:
- `0x1E3348` (state 8);
- `0x1E30E0` (the join prompts);
- the ladder builders `0x1E8950`, `0x1E8E10`, `0x1E9438`, `0x1E9728`, `0x1E98E8`;
- the stream calls `0x2024A0`, `0x202598`, `0x2025C0`, `0x2025E0`, `0x202608`;
- the unlock checks `0x1EC428`, `0x1EC3D8`;
- the sub 0/1/4 resource calls.

**The port** (core/fight/select_input.cpp, verified 2026-12-18). The diff tests (tools/diffharness/diff_select_input.cpp,
`T4R_FIGHT_STATE=build/ref/character_select/ee.bin`) all pass, with 0 mismatches:

| Test | Routine | Samples |
|---|---|---|
| `select_handler` | `0x1E4A68` | 300 |
| `select_player_step` | `0x1E4070` | 1200 |
| `select_player_init` | `0x1E4070`, state 0 under every kind | 600 |
| `select_preload` | `0x1E36B8` | 300 |
| `select_finish` | `0x1E48A0` | 200 |
| `select_setup` | `0x1E47A0` | 100 |
| `select_stage_list` | `0x1E3618` | 50 |

The handler test stubs three routines in both runs:
- `0x227568` and `0x28A910`, the spins of the frame recipe;
- `0x1FE668`, the video tick, which stamps a hardware time into its IOP request.

Hand-made mutants: 21 of 25 are killed. The 4 survivors cannot be told apart with this disc's data:
- the 3-costume table, slot 15's j ^= 2, and slot 7–8's "j = 2": every slot has 0 or 2 costumes;
- the cursor move's "else 0" after down: some direction bit is always set by then.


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

**The pushes** (verified 2026-12-16: listings; ports in `core/fight/front_push.cpp`, diff tests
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
`core/fight/select_draw.cpp`; each has a save-state diff test on character_select.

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

### 9.3 The grid drawer `0x1F42C8(p0*, p1*)` (verified 2026-12-16: listing)

Arguments: the two player records (§8). Frame 0x1A0; it keeps a0, a1 and sp+0x80 at sp+0xC0, +0xC4, +0xC8.
First: identity at sp+0 (`0x1D59D8`), then `0x1D5A20(0x397170, sp, 0x3971F0)` and
`0x1D5958(0x397170, 0x397170, 0x397200)` (the grid's base frame from its angles and position).

Then 20 cells, i = 0..19, each a 0x190-byte block S from `0x397850`: u32 state S+0xF0, s32 timer S+0xF4,
f32 phase S+0xFC, f32 alpha S+0x104, f32 scale S+0x108. F is u32 `0x3578F4`. grey starts at 0x80. The
state step (cosf is `0x297988`; "tick" means: when `0x1A8F70()` is 0, phase += the step and timer − 1):

| State | Step |
|---|---|
| 0 | alpha = 0, scale = 0, state = 1; then as 1 |
| 1 | when F & 8: phase = 0, timer = 0x10, alpha = 0, state = 2 |
| 2 | scale = (cosf(phase) + 1)·0.5 + 1; alpha = (cosf(phase + π) + 1)·0.5 (π = f32 `0x3551AC`); tick with `0x3551B0` (π/16); when timer ≤ 0: scale = alpha = 1, F \|= 0x80000, state = 3 |
| 3 | F & 0x200: state = 5. Else grey = 0xA8 when a player (p0, then p1) has s8 +0x20 = 3 or 10 and u32 +0 = i; then when `0x1F22B0(i)` ≠ 0: timer = 0x3C, state = 4, phase = 0 |
| 4 | F & 0x200: state = 5. Else grey = `0x29F110`((cosf(phase) + 1)·0.5·128) + 0x80, 0xFF when that is ≥ 0x100 (unsigned); tick with `0x3551B4` (π/60); when timer ≤ 0: state − 1 |
| 5 | timer = 0x1E, state = 6, phase = 0; then as 6 |
| 6 | alpha = (cosf(phase) + 1)·0.5; tick with `0x3551B8` (π/30); when timer ≤ 0: alpha = 0, state = 7 |
| 7, ≥ 8 | nothing |

The picture: with the cell's select slot id = u16 at `0x1E30B8(i)`: id ≥ 0x15 gives tex 0x19 and grey 0x80.
Else tex = 0x18 when `0x1E2DA0(0x1E2F50(id, 0))` is 0; otherwise tex = `0x24F108(0x1E2FC0(id))`, and a tex
of 0x14 becomes 0xF when `0x1E2DA0(0x1E2F50(0xF, 2))` ≠ 0.

The cell's matrices: identity at sp, `0x1D5A20(S, sp, S+0x80)`, `0x1D5958(S, S, S+0x90)`,
`0x1D57C0(sp, 0x397170, S)`, `0x1D57C0(S+0x40, 0x396F70, sp)`. With C = f32 `0x3551BC` (0.9333) and k = scale:

- Frame tile: hx = (k·54)·0.5, hy = ((k·56)/C)·0.5; four points at sp+0x80: (−hx, −hy), (hx, −hy), (−hx, hy),
  (hx, hy), each with z = 0, w = 1. `0x1D5D90(sp+0x40, S+0x40, sp+0x80, 4, 1)`; the corners' z words
  (sp+0x48, 0x58, 0x68, 0x78) = 0xF000; `0x1F2B60(0x1A, 0x22, sp+0x40, 0x80; 54.0, 56.0, alpha)`.
- Portrait: hx = (k·48)·0.5, hy = ((k·50)/C)·0.5, written into the cell at S+0xA0.. (x, y of the four points;
  their z and w are the cell's own); `0x1D5D90(sp+0x40, S+0x40, S+0xA0, 4, 1)`; z words = 0xF000;
  `0x1F2B60(tex, 0x21, sp+0x40, grey; 48.0, 50.0, alpha)`.

### 9.4 The portrait panels `0x1F3C28(p0*, p1*)` (verified 2026-12-16: listing)

Frame 0x160: a0 and a1 are kept at sp+0x90 and sp+0x94, the three bytes at `0x3568E0` at sp+0x80..0x82
(once, before the loop). For each player i = 0, 1 (record P = p0 or p1) with the panel block
B = `0x397530 + 0x190·i`: shown = 0, pic = 0. The picture comes from the player's state, s = s8(u8 P+0x20 − 2):

| P+0x20 | pic |
|---|---|
| 2, 3 | when `0x197BF0(i)` ≠ 0, as for 10; else none |
| 10 | shown = 1; pic = `0x24F0F0(0x1E2FC0(u32 P+8))`, and a pic of 0x14 becomes 0xF when `0x1E2DA0(0x1E2F50(0xF, 2))` ≠ 0 |
| 4–8, 14, 15 | shown = 1; pic = `0x24F0F0(0x1E2FF8(u32 P+0x10))` |
| 11 | when u8 `0x2A8C06` = 1: shown = 1, pic = `0x24F0F0(0x1E2FF8(s16 at (u32 0x2A9420 + 4i) + 0x48))` |
| 9 | u32 B+0x104 = −1 (no picture) |
| other | none |

pic ≥ 0x1C (unsigned) becomes 0. Then the panel matrix: identity at sp, `0x1D5A20(B, sp, B+0x80)`,
`0x1D5958(B, B, B+0x90)`, `0x1D57C0(B+0x40, 0x396F70, B)`, `0x1D5D90(sp+0x40, B+0x40, B+0xA0, 4, 1)`, the
corners' z words (sp+0x48, 0x58, 0x68, 0x78) = 0x300.

With F = u32 `0x3578F4`: when F & 0x100 and the state u32 B+0xF0 < 5 (signed), the state becomes 5. B+0xF4
is a timer, B+0xFC a phase, B+0x90 / B+0x98 the panel's x / z offsets, B+0x104 the shown picture, B+0x108 the
next one, B+0x10C / B+0x110 their alphas. X0 = −207.0 for player 0, +207.0 for player 1. "Tick" as in §9.3.
The rgb argument of the tile call is sp+0x80, or `0x24F120(B+0x104)` when shown ≠ 0 and B+0x104 ≥ 0.

| State | Step |
|---|---|
| 0 | when `0x1F7A50()` ≠ 0: state 1, then as 1 |
| 1 | when F & 4: B+0x98 = f32 `0x355184` (1250), phase = f32 `0x355188` (π), state 2, timer 0x1E, B+0x90 = 0 |
| 2 | B+0x90 = ((cosf(phase) + 1)·0.5)·X0; B+0x98 = (((cosf(phase + f32 `0x35518C`) + 1)·0.5)·500) + f32 `0x355190` (750); tick with `0x355194`; `0x1F3BE8(sp+0x40, sp+0x80; (cosf(phase) + 1)·0.5)`. When the timer ≤ 0: F \|= 0x40000, B+0x90 = X0, B+0x98 = f32 `0x355198`, B+0x104 = −1, B+0x108 = pic, B+0x10C = 1.0, B+0x110 = 0, state 3 |
| 3 | shown = 0 when `0x1F7A50()` is 0; `0x1F3AF0(shown, i, B+0x104, sp+0x40; B+0x10C)`; the tile with alpha 1.0. Then, when shown ≠ 0 and B+0x104 ≠ pic: if u16 at `0x1E30B8(u32 P+0)` < 0x15: B+0x108 = pic, B+0x10C = 1.0, B+0x110 = 0, state 4, timer 0xC, phase 0; else B+0x104 = pic |
| 4 | B+0x10C = (cosf(phase) + 1)·0.5; B+0x110 = (cosf(phase + f32 `0x35519C`) + 1)·0.5; `0x1F3AF0(shown, i, B+0x104, sp+0x40; B+0x10C)`, `0x1F3AF0(shown, i, B+0x108, sp+0x40; B+0x110)`, `0x1F3BE8(sp+0x40, 0x24F120(B+0x108); 1.0)`; tick with `0x3551A0`; when the timer ≤ 0: B+0x10C = 1.0, B+0x104 = B+0x108, B+0x110 = 0, state 3 |
| 5 | B+0x104 = pic, phase = f32 `0x3551A4`, timer 0x1E, state 6; then as 6 |
| 6 | `0x1F3AF0(shown, i, B+0x104, sp+0x40; 1.0)`, the tile with alpha 1.0; B+0x90 = −207 − ((cosf(phase) + 1)·0.5)·320 for player 0, ((cosf(phase) + 1)·0.5)·320 + 207 for player 1; tick with `0x3551A8`; when the timer ≤ 0: F \|= 0x1000000, state 7 |
| 7, ≥ 8 | nothing |

### 9.5 The cursors `0x1F4888(p0*, p1*)` (verified 2026-12-16: listing)

Frame 0x230. a0 and a1 at sp+0x140 / +0x144, sp+0x50 at sp+0x148; the nine bytes at `0x30FDB0` (`C0 40 40 | 40
40 C0 | 40 C0 40`: the colours of player 0, player 1 and "decided") copied to sp+0..8; `0x2A23C4(sp+0x50, 0,
0x10)` (memset), then f32 sp+0x5C = 1.0, so sp+0x50 is the point (0, 0, 0, 1). For each player i (record P,
cursor block B = `0x399790 + 0x190·i`, the grid cell positions G(n) = `0x3978E0 + 0x190·n`, that is S+0x90 of
§9.3):

1. When `0x1A8F70()` is 0: B+0x88 = `0x24F148`(B+0x88 + f32 `0x3551C0`) and B+0xE0 += f32 `0x3551C4`.
2. Nothing more when u16 P+0x20 = 0x090A, or when u8 P+0x20 is neither 2, 3 nor 10.
3. shown = 0. State u32 B+0xF0: 0 and F (u32 `0x3578F4`) & 0x80000: B+0x108 = B+0x104 = u32 P+0, state 1,
   then as 1. 1: shown = 1, B+0x108 = B+0x104 = u32 P+0, and the four words of G(P+0) are copied to B+0x90.
4. size = ((`0x297B30`(B+0xE0) − 1)·0.5)·8 + 72; hy = (size / f32 `0x3551C8`)·0.5, hx = size·0.5; B+0xA0..: the
   four points (−hx, −hy), (hx, −hy), (−hx, hy), (hx, hy) (x, y only). The cursor matrix: identity at sp+0x10,
   `0x1D5A20(B, sp+0x10, B+0x80)`, `0x1D5958(B, B, B+0x90)`, `0x1D57C0(sp+0x10, 0x397170, B)`,
   `0x1D57C0(B+0x40, 0x396F70, sp+0x10)`, `0x1D5D90(sp+0x70, B+0x40, B+0xA0, 4, 1)`; z words at sp+0x78,
   0x88, 0x98, 0xA8 = 0xF000.
5. The marker point: G(u32 B+0x108) copied to sp+0xB0; identity at sp+0x10, `0x1D5A20(sp+0xC0, sp+0x10,
   B+0x80)`, `0x1D5958(sp+0xC0, sp+0xC0, sp+0xB0)`, `0x1D57C0(sp+0x10, 0x397170, sp+0xC0)`,
   `0x1D57C0(sp+0x100, 0x396F70, sp+0x10)`, `0x1D5D40(sp+0x60, sp+0x100, sp+0x50, 1)`; then s32 sp+0x64 +=
   ((2i − 1)·0x16) << 4.
6. When shown ≠ 0: `0x1F2500(0, 0x22, sp+0x70, rgb; 72.0, 72.0, 1.0)` and `0x1F2430(pic, 1, s32 sp+0x60 −
   0x6C00, s32 sp+0x64 − 0x7200, 0x0FFFFFF0, 0x100, 0x100; 1.0)`, with rgb = sp+6 and pic = 0xE when s8 P+0x20
   = 10, else rgb = sp + 3i and pic = 8 for player 0, 9 for player 1.

### 9.6 The name plate `0x1F4DA8(X*, Y*, pic, colour; f12 alpha)` (verified 2026-12-16: listing)

Frame 0x160. a2 at sp+0x90, a3 at sp+0x94; the three bytes at `0x3568E0` are copied to sp+0x80..0x82 first.
Nothing more when a2 < 0 or a3 < 0. X is a frame (angles at +0x80, +0x84, +0x88, position at +0x90), Y a block
like the cursor's (angles at +0x80, position at +0x90, view matrix at +0x40, corners at +0xA0).

1. Identity at sp; `0x1D5BF0(sp, sp; X+0x80)`, `0x1D5C60(sp, sp; X+0x84)`, `0x1D5CD0(X, sp; X+0x88)`,
   `0x1D5958(X, X, X+0x90)`; identity at sp, `0x1D5A20(Y, sp, Y+0x80)`, `0x1D5958(Y, Y, Y+0x90)`,
   `0x1D57C0(sp, X, Y)`, `0x1D57C0(Y+0x40, 0x396F70, sp)`.
2. Six bands k = 0..5: for corner t = 0..3 the 16 bytes at `0x30FEC0 + 16·u32(0x310000 + 16k + 4t)` go to
   Y+0xA0+16t; `0x1D5D90(sp+0x40, Y+0x40, Y+0xA0, 4, 1)`, z words at sp+0x48, 0x58, 0x68, 0x78 = 0xF000;
   `0x1F2500(k = 0 or 5 ? 10 : 11, 0x21, sp+0x40, 0x24F120(colour); f32 0x3551CC, 38.0, alpha)`.
3. The name: corners from `0x30FF40` (four 16-byte points), project and z as above, `0x1F2E70(pic, 0x21,
   sp+0x40; 183.0, 22.0, alpha)`.
4. Corners from `0x30FFC0`, project, z; `0x1F2500(0xC, 0x21, sp+0x40, 0x24F120(colour); f32 0x3551D4, 38.0,
   alpha·f32 0x3551D0)`.
5. Corners from `0x30FF80`, project, z; `0x1F2500(0xD, 0x21, sp+0x40, sp+0x80; 166.0, 44.0, alpha·0.75)`.

`0x1F2E70(tex, flags, corners*; f12 u, f13 v, f14 alpha)` is the quad push of §9.1 for list 0x80 (count u32
`0x3568CC`, at most 4 records, textures from table 0x7F, tex < 0x18), colour bytes 0x80, frame 0x80.

### 9.7 The name plates' driver `0x1F5228(p0*, p1*)` (verified 2026-12-16: listing, jump tables at `0x30FDC0`
and `0x30FE00` read from the capture)

Frame 0xE0. For each player i = 0, 1 (record P; block Q = `0x399AB0 + 0x190·i`; frame X = `0x397260 +
0xF0·i`; words W0..W3 at Q+0x104, +0x108, +0x10C, +0x110), with pic = colour = go = fixed = 0:

1. By u8 P+0x20 (nothing else is done for other values):
   - 2, 3: when `0x197BF0(i)` is 0, nothing; else as 10.
   - 10: pic = `0x24F0D8(0x1E2FC0(u32 P+8))`, colour = `0x24F0F0(0x1E2FC0(u32 P+8))` (two calls), go = 1; when
     pic = 0x14 and `0x1E2DA0(0x1E2F50(0xF, 2))` ≠ 0, pic = 0xF.
   - 4..8, 14, 15: fixed = 1, then as 11 when it passes.
   - 11: only when u8 `0x2A8C06` = 1: go = 1, f = `0x1E2FF8(u32 P+0x10)`, pic = `0x24F0D8(f)`, colour =
     `0x24F0F0(f)`.
   - 9: W0 = W2 = −1.
   - 12, 13: nothing.
2. pic = 0 unless pic < 0x18 (unsigned); colour = 0 unless colour < 0x1C. Nothing more when go = 0.
3. By state u32 Q+0xF0 (nothing for 5 or more). F is u32 `0x3578F4`; plate(a, b; t) is
   `0x1F4DA8(X, Q, a, b; t)`; ease(x) = (`0x297988`(x) + 1)·0.5.
   - 0: only when F & 0x10: W3 = pic, W0 = −1, W1 = colour, W2 = −1, state 1.
   - 1: when F & 0x200: W0 = colour, W2 = pic, plate(pic, colour; 1), state 3. Else when fixed: plate(pic,
     colour; 1). Else when u16 at `0x1E30B8(u32 P+0)` ≥ 0x15: W2 = −1. Else plate(W2, W0; 1), and when W2 ≠
     pic: W1 = colour, W3 = pic, state 2, Q+0xF4 = 12, Q+0xFC = 0.
   - 2 (the swap; φ = f32 Q+0xFC): for player 0 with A = f32 `0x3551D8`, B = f32 `0x3551DC`, π = f32
     `0x3551E0`: X+0x84 = B − ease(φ)·A, then X+0x84 = `0x24F148`(that); plate(W3, W1; ease(φ + π)); X+0x84 =
     ease(φ + π)·A + B, then `0x24F148`(that); when s32 W2 ≥ 0, plate(W2, W0; ease(φ)). Player 1 likewise with
     A = `0x3551E4`, B = `0x3551E8`, π = `0x3551EC`, the signs swapped: first ease(φ)·A + B, then B −
     ease(φ + π)·A. (Each product is ((cos + 1)·0.5)·A, in that order.) Then when F & 0x200: state 3. Else when
     `0x1A8F70()` is 0: φ += f32 `0x3551F0`, Q+0xF4 −= 1; when s32 Q+0xF4 ≤ 0: W2 = W3, W0 = W1, X+0x84 = f32
     `0x3551F4` (player 0) or `0x3551F8` (player 1), state 1.
   - 3: Q+0xF4 = 0x1E, state 4, Q+0xFC = 0, then as 4.
   - 4: plate(W2, W0; ease(Q+0xFC)); when `0x1A8F70()` is 0: Q+0xFC += f32 `0x3551FC`, Q+0xF4 −= 1; when s32
     Q+0xF4 ≤ 0: state 5.

### 9.8 The three header sprites `0x1F57C8()` (verified 2026-12-16: listing, jump table `0x30FE20` read from
the capture)

Frame 0x40. Three blocks S = `0x397020 + 0x34·k` (k = 0, 1, 2): the seven sprite words at S+0..0x18, alpha f32
S+0x1C, state u32 S+0x28, timer s32 S+0x2C, phase f32 S+0x30. full = f32 `0x355200` for k = 0, else 1.0; ease =
(`0x297988`(S+0x30) + 1)·0.5, times full for k = 0 only. By state (7 or more: only the draw):

- 0: k = 0: S+0 = 4, S+4 = 6, S+8 = 0x1400, S+0xC = 0x4B0, S+0x10 = 0x0FFFFFF0, full = f32 `0x355204`. k = 1:
  7, 6, 0x1400, 0x1C0, 0x0FFFFFF0 and full = 1.0. k = 2: 6, 6, 0x1400, 0x1C0, 0x0FFFFFF0, S+0x14 = 0x2800 and
  full = 1.0. Then S+0x1C = 0, state 1, and on as 1.
- 1: only when F (u32 `0x3578F4`) & 1: S+0x2C = 0x1E, S+0x30 = f32 `0x355208`, state 2, and on as 2.
- 2: S+0x1C = ease; when `0x1A8F70()` is 0: S+0x30 += f32 `0x35520C`, S+0x2C −= 1. When S+0x2C ≤ 0: S+0x1C =
  full, state 3, F |= 0x10000.
- 3: when F & 0x200: state 4 (it is not run on this frame).
- 4: S+0x2C = 0x1E, state 5, S+0x30 = 0, and on as 5.
- 5: as 2 with step f32 `0x355210`; when S+0x2C ≤ 0: S+0x1C = 0, state 6.
- 6: nothing.

Then always `0x1F2430(S+0, S+4, S+8, S+0xC, S+0x10, S+0x14, S+0x18; S+0x1C)`.

### 9.9 The list-0x89 pushes `0x1F3170` and `0x1F3470` (verified 2026-12-16: listings compared with §9.1's)

Both write the 0xA0-byte quad record of §9.1 to list 0x89 (count u32 `0x3568D0`, at most 0x10 records), with
textures from table 0x88 (tex < 0x28) and colour bytes 0x80.

- `0x1F3170(tex, flags, corners*; f12 u, f13 v, f14 alpha)`, frame 0x80: the (u, v) of §9.1 (0.5 and u, 0.5
  and v).
- `0x1F3470(tex, flags, corners*; f12 a, f13 b, f14 c, f15 d, f16 alpha)`, frame 0x90: each of a, b, c, d that
  compares equal to 0 becomes 0.5. With W and H from TEX0 as in §9.1: u = a/W for vertices 0 and 2, b/W for 1
  and 3 (swapped when flags & 8); v = c/H for vertices 0 and 1, d/H for 2 and 3. When flags & 0x10, v is d/H
  for 0 and 1 and **a**/H (not c) for 2 and 3. The original does this: it divides f21 (a) there.

### 9.10 The stage panel `0x1F5B30(p0*, p1*)` (verified 2026-12-16: listing; jump tables `0x30FE40` (states) and
`0x30FE60` (parts) read from the capture)

Frame 0x180. R is the select record `0x36C410` (§9.2 helpers). Panel block T = `0x39A8C0`: state +0, timer +4,
phase f32 +8, alpha f32 +0xC, last position +0x10, the shown choice (id, picture, group, variant) at +0x14..+0x20,
the next one at +0x24..+0x30, the wipe direction +0x34, wipe edges f32 +0x38..+0x44, wipe (u, v) f32 +0x48..+0x54.

1. mode = `0x1E5220()` (R+0x94); nothing at all when 0. side = `0x1E5200()` (R+0x98); P = side ? p1 : p0; flag = 0.
2. The id: mode 2: id = `0x197A98()`, pos = n = 0. Else list = `0x1E51C0()`, n = `0x1E51A0()`, v = `0x1E50D0()`;
   pos = v when v > −1, else 0; pos = n − 1 unless pos < n; k = pos, and unless pos < n − 1, k = `0x1E51E0()` and
   flag = 1; id = u32 list[k]. Then id = 0 unless id > −1, and id = 0x10 unless id < 0x11.
3. var = `0x1E50F0()`; group = u32 `0x310064 + 0x14·id`; pic = u32 `0x310068 + 0x14·id + 4·var`.
4. The frame `0x397440`: +0x80 = f32 `0x355214`; +0x84 = f32 side ? `0x35521C` : `0x355218`; +0x88 = f32 side ?
   `0x355224` : `0x355220`; +0x90 = side ? 232.0 : −232.0; +0x94 = 155.0; +0x98 = f32 `0x355228`. Identity at sp,
   `0x1D5BF0(sp, sp; +0x80)`, `0x1D5C60(sp, sp; +0x84)`, `0x1D5CD0(0x397440, sp; +0x88)`, `0x1D5958(0x397440,
   0x397440, 0x3974D0)`.
5. When F (u32 `0x3578F4`) & 0x200 and s32 state < 3: shown = (id, pic, group, var), state 3.
6. By state (6 or more: nothing):
   - 0: state 1, alpha 1.0, shown = next = (id, pic, group, var); then as 1.
   - 1: when s8 P+0x22 ≠ 0: shown = (id, pic, group, var). Else when shown picture = pic: nothing. Else when flag
     or not s32 T+0x10 < n − 1: shown = (id, pic, group, var). Else the wipe starts: next = (id, pic, group,
     var); direction = old group = group ? (old var < var ? 3 : 2) : (old group < group ? 1 : 0); +0x3C = −125.0,
     +0x38 = 125.0, +0x40 = f32 `0x35522C`, +0x44 = f32 `0x355230`, +0x50 = 0.5, +0x4C = 249.0, +0x54 = 143.0,
     timer 12, state 2, +0x48 = 0.5, phase 0.
   - 2: with φ the phase and e(x) = ((`0x297988`(x) + 1)·0.5)·m: direction 0: +0x48 = e(φ + f32 `0x355234`) with
     m = 249, then +0x38 = cos(φ)·125. 1: +0x4C = e(φ) (m 249), then +0x3C = cos(φ + f32 `0x355238`)·125. 2: +0x50
     = e(φ + f32 `0x35523C`) (m 143), then +0x44 = cos(φ)·f32 `0x355240`. 3: +0x54 = e(φ) (m 143), then +0x40 =
     cos(φ + f32 `0x355244`)·f32 `0x355248`. Other directions: nothing. Then when `0x1A8F70()` is 0: φ += f32
     `0x35524C`, timer −= 1. When s32 timer ≤ 0: shown = next, state 1.
   - 3: timer 0x1E, state 4, phase 0, then as 4.
   - 4: alpha = (`0x297988`(φ) + 1)·0.5; the tick with f32 `0x355250`; when timer ≤ 0: alpha 0, state 5.
7. T+0x10 = pos.
8. Seven parts j = 0..6, B = `0x399DD0 + 0x190·j` (view matrix B+0x40, angles B+0x80, position B+0x90, corners
   B+0xA0..0xDF). For j = 2 first B+0x90 = f32 `0x310060 + 0x14·(T+0x14)`. Identity at sp, `0x1D5A20(B, sp,
   B+0x80)`, `0x1D5958(B, B, B+0x90)`, `0x1D57C0(sp, 0x397440, B)`, `0x1D57C0(B+0x40, 0x396F70, sp)`. proj(c) is
   `0x1D5D90(sp+0x40, B+0x40, c, 4, 1)` followed by the z words sp+0x48, 0x58, 0x68, 0x78 = 0x0FFFFFF0; push(tex,
   flags; u, v, a) is `0x1F3170(tex, flags, sp+0x40; u, v, a)`.
   - 0, the back and the picture: the four points at sp+0x80 (x0, −h), (x1, −h), (x0, h), (x1, h), z = w = 1.0,
     with h = f32 `0x355254`, x0 = side ? −128 : −130, x1 = side ? 130 : 128; proj(sp+0x80), push(0, 0x22; 255,
     149, alpha); proj(B+0xA0). When state ≠ 2: push(T+0x18, 0x21; 249, 143, alpha). In state 2: push(T+0x28,
     0x21; 249, 143, alpha), then B+0xA0..0xDF copied to sp+0x80 with x = +0x3C, +0x38, +0x3C, +0x38 and y = +0x40,
     +0x40, +0x44, +0x44 for the four points, proj(sp+0x80), `0x1F3470(T+0x18, 0x21, sp+0x40; +0x48, +0x4C,
     +0x50, +0x54, alpha)`.
   - 1, the name: proj(B+0xA0), push(T+0x1C, 0x21; 156, 21, alpha).
   - 2, the variant label: only when flag = 0 and `0x1E9EE8(T+0x14)` ≥ 2: proj(B+0xA0), push(T+0x20 + 0x23,
     0x21; 28, 27, alpha).
   - 3 and 4, the arrows: proj(B+0xA0); s = `0x297B30`(f32 `0x3578F0`) + 1; when s8 P+0x20 = 7 and
     `0x1A8F70()` is 0, f32 `0x3578F0` += f32 `0x355258`; push(0x26, j = 3 ? 0x22 : 0x2A; 41, 60, alpha·s).
   - 5 and 6, the variant arrows: when flag = 0 and `0x1E9EE8(T+0x14)` ≥ 2: proj(B+0xA0), s =
     `0x297B30`(f32 `0x3578F0` + f32 `0x35525C`) + 1; j = 5: when var > 0, push(0x27, 0x32; 30, 17, alpha·s); j =
     6: when var < `0x1E9EE8(T+0x14)` − 1, push(0x27, 0x22; same). Then (always) when s8 P+0x20 = 7 and
     `0x1A8F70()` is 0, f32 `0x3578F0` += f32 `0x355260`.

### 9.11 The select timer `0x1F6800(frames)`, its digits `0x1EFBB0` and the glyph packet `0x1EF7F0`
(verified 2026-12-16: listings; jump table `0x30FE80` read from the capture)

`0x1EF7F0(x, y, w, h, ch, flags; f12 alpha, f13 s)`, frame 0xD0, writes one textured sprite straight to the GS
packet buffer. When ch − 0x61 ≤ 0x19 (unsigned), ch −= 0x20. X0 = x + 0x6C00 (sp+0), X1 = x + w + 0x6C00 (sp+4).
Without flags & 0x10: Yb = y + h + 0x7200, Yt = Yb − int(float(h)·s); with it: Yt = y + 0x7200, Yb = Yt +
int(float(h)·s) (int is cvt.w.s: truncation). Then Yb −= 8. g = ch − 0x20, row = g / 6, col = g % 6 (signed); U0
= col·0x3C0 (sp+0x10), U1 = U0 + 0x3C0 (sp+0x20); Vt = row·0x3D0, Vb = Vt + int(s·976.0), swapped when flags &
0x10. a = int(alpha·64.0). q = `0x251088(1)`, then 22 u64 words at q:

| # | value |
|---|---|
| 0, 1 | 0xA1AB400000008001, 0xEEEEEEEEEE |
| 2 | u64 at `0x392600 + 8·t` with t = u32 `0x35688C`, first set to 0 unless t < 0x19 |
| 3, 4, 5 | 7, 0x61, 0x15 |
| 6 | (col·0x3C) << 4 \| (row·0x3D + 0x3D) << 34 \| (col·0x3C + 0x3C) << 14 \| 10 \| (row·0x3D) << 24 |
| 7 | 9 |
| 8 | by u32 `0x356894`: 2 → 0x48, 3 → 0x42, otherwise 0x44 |
| 9, 10, 11 | 0x43, 0x5000D, 0x48 |
| 12 | when u32 `0x35688C` = 0x17: the three bytes at `0x30FCC8 + 3·u32 0x356898` (bits 0, 8, 16) \| a << 24; else a << 24 \| 0x808080 |
| 13, 14 | 1, U0 \| Vt << 16 |
| 15, 16 | 3, X0 \| Yt << 16 \| u32 `0x356890` << 32 |
| 17, 18 | 5, U1 \| Vb << 16 |
| 19, 20 | 3, X1 \| Yb << 16 \| u32 `0x356890` << 32 |
| 21 | 5 |

(Shifts are of the sign-extended 32-bit values; `0x356890` is zero-extended.) Then `0x2510A8(q + 0xB0, 1)`.

`0x1EFBB0(x, y, frames; f12 s, f13 alpha)`, frame 0xC0: n = (frames / 60) % 100; `0x1EF420(0x18)`; for the two
digits with d = 10, then 1 (d = 1 unless d > 0): ch = n / d + 0x30, n %= d; `0x1EF7F0(x, y, 0x3C0, 0x3D0, ch, 0;
alpha, s)`, then the reflection `0x1EF7F0(x, y + 0x3C0, 0x3C0, 0x28A, ch, 0x10; alpha·f32 0x355160, s)`; x +=
0x340.

`0x1F6800(frames)`, frame 0x50, block at `0x397120` (state, timer, phase f32 at +8); a = 0, size = 0:

- 0: when F (u32 `0x3578F4`) & 2: state 1, phase f32 `0x355264`, timer 0x1E.
- 1: a = 1.0; `0x1EFBB0(0x10C0, 0x1640, frames; (cos φ + 1)·0.5, 1.0)`; size = int(((cos φ + 1)·0.5)·256)
  (cos again); when `0x1A8F70()` is 0: φ += f32 `0x355268`, timer −= 1; when timer ≤ 0: F |= 0x20000, state 2.
- 2: a = 1.0; `0x1EFBB0(0x10C0, 0x1640, frames; 1.0, 1.0)`; size = 0x100; when F & 0x200: timer 0x1E, phase 0,
  state 3.
- 3: size = 0x100; a = (cos φ + 1)·0.5; `0x1EFBB0(0x10C0, 0x1640, frames; 1.0, a)`; the tick with f32
  `0x35526C`; when timer ≤ 0: state 4.
- 4 or more: nothing.

Then `0x1F2430(0xD, 1, 0x1400, 0x1A00, 0x0FFFFFF0, size, size; a)` (cos is `0x297988`).

Reading the packet (GS facts; the field values are the table's above):

- The tag is PACKED with PRE: PRIM 0x356 (sprite, textured, alpha-blended, UV coordinates, context 2), NLOOP 1
  and ten A+D registers. In order: TEX0_2, TEX1_2 = 0x61 (bilinear), CLAMP_2 (region clamp to the 60×61 cell),
  ALPHA_2, TEST_2 = 0x5000D (alpha ≥ 0 and depth ≥: always passes here), RGBAQ, UV, XYZ2, UV, XYZ2.
- ALPHA_2: 0x44 is (Cs − Cd)·As + Cd (normal), 0x48 is Cs·As + Cd (additive), 0x42 is Cd − Cs·As (subtractive).
- The texture is the fonts 2–5 atlas (cells 60×61, 6 per row; text.md) through CLUT t: TEX0 is the descriptor
  `0x392600 + 8·t` that `0x1EF298` builds, one per CLUT. The select timer sets t = 0x18 with `0x1EF420(0x18)`.
- The screen offset is 0x6C00 in X and 0x7200 in Y: (2048 − 320)·16 and (2048 − 224)·16.
- Where the packets go (verified 2026-12-17: the two captures): `0x251088(1)` returns the write pointer u32
  `0x1D40E84`, an uncached-mirror address. It is 0x21CF6E80 in practice_mode (empty). In character_select it
  is 0x21CF7140, 0x2C0 bytes on: exactly four of these 0xB0-byte packets, the timer's two digits and their
  reflections. The buffer ends at 0x21D00E80, the bound `0x2510A8` checks.

### 9.12 The level fade `0x1F6A40()` and the slide-out bar `0x1F3970()` (verified 2026-12-16: listings)

`0x1F6A40`, frame 0x40, block at `0x397158` (state, timer, phase f32 at +8); G = s32 `0x357910`, L = f32
`0x357914`:

- 0: state 1, G = 0x2AA, phase f32 `0x355270`, timer 0x1E, L = 0.
- 1: L = (`0x297988`(phase) + 1)·0.5; when `0x1A8F70()` is 0: phase += f32 `0x355274`, timer −= 1; when timer ≤
  0: L = 1.0, state 2.
- 2: when F (u32 `0x3578F4`) & 0x400: state 3.
- 3: when `0x1A8F70()` is 0: G += 0x20.

Then `0x1FEA00(G)`, `0x1FEA10(G)`, `0x1FEA20(L)`.

`0x1F3970`, frame 0x40, block S = `0x3970C0` (state +0x28, timer +0x2C, phase f32 +0x30, y +0xC, alpha f32
+0x1C):

- 0: S+0xC = 0x1730, alpha 1.0, state 1.
- 1: when F & 0x400: timer 0x1E, phase f32 `0x35517C`, state 2.
- 2: e = ((cos + 1)·0.5)·160·16 (each a product in that order, cos `0x297988`(phase)); S+0xC = `0x29F110`(e) +
  0x1730; again with a fresh cos: u32 `0x3568D8` = `0x29F110`(e) + 0x1270; when `0x1A8F70()` is 0: phase += f32
  `0x355180`, timer −= 1; when timer ≤ 0: state 6.

Then `0x1F2360(5, 0, 0x1400, S+0xC, 0x200, 0x100, 0x100; alpha)`.

### 9.13 The select screen's draw driver `0x1F7288(p0*, p1*, frames)` (verified 2026-12-16: listing)

Frame 0x40. F is u32 `0x3578F4`, T the frame counter s32 `0x3578F8`.

1. When `0x197A28()` = 3 (the leaving submode) and F & 0x100 is clear: F |= 0x100 and T = 0.
2. When F & 0x100: only when T = 0, `0x250C78(0x2F, 0, 0, 0)` then F |= 0x600 (F read again after the call).
   Otherwise by T: 0 → F |= 6; 0xE → F |= 1; 0x14 → F |= 8; 0x18 → F |= 0x10.
3. When `0x1A8F70()` is 0: T += 1.
4. `0x1D5DF0(0x396FB0, 0x396FF0, 0x397000, 0x397010)`, then in order `0x1F3970()`, `0x1F3C28(p0, p1)`,
   `0x1F21B8()`, `0x1F42C8(p0, p1)`, `0x1F4888(p0, p1)`, `0x1F5228(p0, p1)`, `0x1F57C8()`, `0x1F5B30(p0, p1)`,
   `0x1F6800(frames)`, `0x1F6A40()`, `0x1F22A8()`.

So the screen's entrance is timed by T: bits 2 and 1 at once (timer, panels), bit 0 at 14 frames (headers), bit
3 at 20, bit 4 at 24 (name plates); on leaving, bits 0x200 and 0x400 start every fade-out.

### 9.14 The unlock checks behind `0x1E2DA0` (verified 2026-12-16: listings)

The entry table `0x30E100` (0x1C bytes per entry) holds s16 id at +0, s16 bit at +2 and a check routine at
+0x18, which `0x1E2DA0(k)` calls with k. The routines seen there:

- `0x1E2C80`: returns 0. `0x1E2C88`: returns 1.
- `0x1EC350(k)`, frame 0x40: `0x1EC0A0(0x1E2050(), 0x1E2FA0(k), 1 << 0x1E2F80(k))`, where `0x1E2050()` is
  `0x36C2B8` (the progress block), `0x1E2FA0(k)` the entry's s16 +0 and `0x1E2F80(k)` its s16 +2.
- `0x1EC0A0(base, id, mask)`: 1 when u8 (base + id + 0x60) & mask ≠ 0, else 0.

### 9.15 The backdrop video (verified 2026-12-17: listings; the character_select capture)

The select screen (mode 6) and the title (mode 1, PRESS P1 START BUTTON) draw a looping video: behind the
front lists in mode 6, under the title's overlay `0x1F03B8` in mode 1. The title's video holds the whole TEKKEN 4
logo. The main menu (mode 2) and the options (mode 3) draw nothing in this pass.

**Files.** `0x1FE520`, once u32 `0x35697C` ≥ 2, takes the stream and output buffer from the loaded-file table
(`0x205CE8(k)` = u32 `0x1B213C0 + 4k`). Mode 1 (title) uses files 0x77 (stream) and 0x78 (buffer); mode 6 uses
0x8A and 0x8B. It calls `0x226E88(stream, buffer, 0)` and sets `0x35697C` = 3. In the capture: stream 0xE5F740,
buffer 0xF47B40.

**Container** (the stream file):

- u32 count, then count × (u32 offset, u32 size). Each entry is at stream + offset; the capture has one, at
  +0x10.
- The entry starts with u16 mbw, u16 mbh, u16 frames and u16 step. The capture has 15, 11, 0x4B and 0x100:
  240×176, 75 frames.
- At entry + 0x10: u32 frames, then frames × (u32 offset, u32 size). Offsets are from that word.
- Each frame's data is 16-byte aligned.

**Player state.** At `0x1CCAA00`: +4 running, +8 the stream count, +0xC busy (−1), +0x2C the output format (0 =
RGB32). Stream k's record is `0x1CCAA80 + 0x54k`:

| Offset | Field |
|---|---|
| +0x28, +0x2C, +0x30 | mbw·mbh, mbw, mbh |
| +0x38 | output buffer |
| +0x3C | entry + 0x10 |
| +0x40 | position, 8.8 frames |
| +0x44 | frames << 8 (the start position too) |
| +0x48 | step |
| +0x4C, +0x50 | current data pointer, current size |

**Per frame.** `0x1FE668`, once `0x35697C` ≥ 3, calls `0x2272A0(0x80)`, waits on `0x227568` and sets
`0x35697C` = 4. `0x2272A0(speed)`, for each stream:

- position += (step·speed) >> 8, the shift rounding toward zero; position = 0 when it reaches +0x44.
- The frame is position >> 8. It reads that frame's (offset, size) and decodes it (`0x226FA8`).

With step 0x100 and speed 0x80 the video shows a new frame every two game frames and loops after 150. The capture
is at position 0x4A80: frame 74.

**Decode** (`0x226FA8`):

- DMA sends the frame to the IPU. The IPU is reset; the init (`0x291A78`) loaded the MPEG default intra matrix
  (in zigzag order, from `0x301A40`), a flat non-intra matrix of 16, and thresholds TH0 = TH1 = 0.
- FDEC peeks 32 bits; FDEC 8 consumes the first byte b, the frame header. IPU_CTRL = (b & 0xFB) << 16:
  - bits 0–1: intra DC precision
  - bit 4: alternate scan
  - bit 5: intra VLC format (table B-15)
  - bit 6: q_scale_type
  - bit 7: MPEG-1
- Then IDEC: command 0x10010000 (RGB32 out, QSC 1), plus bit 24 (DTD, a dct_type bit per macroblock) when
  b & 4. RGB16 uses 0x18010000; the 0x1C010000 variant adds dither.
- Every frame of the capture's stream has b = 0x60: B-15, non-linear quantiser scale, zigzag, 8-bit DC,
  MPEG-2.
- The output is mbw·mbh macroblocks of 16×16 RGBA32 (1 KiB each, row-major), in macroblock raster order.
- The capture's buffer holds frame 74 as the IPU decoded it: the reference for the decoder.

**Draw.** `0x250988` (main-loop step 5), in mode 6, calls `0x1FEA70(0x20, 0, 0xF0, 0xB0, 0x140, 0xE0)` and then
the lists `0x1F76D0`. Mode 1's call is `(0, 0, 0x280, 0x1C0, 0x140, 0xE0)`, followed by `0x1F03B8`.

`0x1FEA70(flags, psm, w, h, cx, cy)` returns early unless `0x227568()` = 1 and `0x35697C` ≥ 4. Otherwise:

- `0x1FE8C0` uploads the buffer to the VRAM block `0x2142D0(0xA)` in 16×16 macroblocks, raster order.
- Then `0x24F758` draws one sprite, textured from that block (TBW (w+63)/64, TW/TH log2 ceil, TCC):
  - centre (cx, cy)·16, z 0x100.
  - half sizes (w·16·Gx) >> 9 and (h·16·Gy) >> 9, with Gx = s32 `0x39B118`, Gy = s32 `0x39B11C` (8.8 scales:
    the level fade sets 0x2AA, ×2.664).
  - UV 0..w·16−8 and 0..h·16−8. Flags & 8 flips U, & 0x10 flips V.
  - Flags & 0x20: TEX1 bilinear. Flags & 3 = 0: no alpha blend (PRIM 0x316); otherwise PRIM 0x356 with an
    ALPHA register.
  - CLAMP clamp/clamp; TEST 0x5000D.
  - RGBA: R = G = B = min(s32 `0x39B120`, 0xFF), the level fade's L·128, so the picture fades in from black.

### 9.16 The title's overlay `0x1F03B8` (verified 2026-12-17: listings; the title_press_start capture)

From `0x250988` in mode 1, after the video. When `0x24F0B0()` is 0 (the pictures are not uploaded), it clears
u32 `0x35689C` and u32 `0x3568A0` and returns.

Otherwise it walks u32 `0x35689C` entries of 0x28 bytes from file 0x76 (`0x205CE8(0x76)`); the pictures are
0x20-byte records of file 0x75. When an entry's picture differs from the previous one, `0x24F320(picture)`
uploads it (`0x1DCF38(+0x18, +0x10, +0x14, 3)` when both sizes are below 0x4000). Then `0x24F450(picture,
entry)` draws it, as list 0x7B's sprites are drawn. It then clears `0x35689C`.

The capture holds two entries:

- picture 1 at (0x1480, 0x16E0): the namco logo.
- picture 3 at (0x1400, 0x1980): the copyright line.

PRESS P1 START BUTTON is not a sprite: it is the text printer's queue record (font 1, colour 6) at (173, 319).

## 10. From the main menu to the select (verified 2026-12-22: Ghidra, listing, diff tests)

G = `0x2A8BF8`, the game block. "Reset" below: `0x19AAA8()` (u32 `0x2AC868`), non-zero when a demo or replay runs.

### 10.1 The launch `0x1DD7F8(kind, pads)`

1. `0x1E2CC0`; G+0 = kind; bytes G+0x13, +0xE, +0xF, +0x10 = 0; G+0x2B = the FIGHTS option + 1; G+0x30, +0x34 = 0
   unless a replay runs; G+0x38..+0x40 = 0; G+0x24 = 8 (the ladder's length); the level, time and guard-damage
   options go to u32 `0x357D68`'s setter, `0x357D70` and `0x357D6C`; u32 `0x356080`, `0x356084` = 0.
2. Port 1 then 0, for each in `pads`: `0x1DE6A8` (the first port to `0x357D60`, the other to `0x357D64`).
3. VS (kind 3) sets `pads` = 3. Port 1 then 0: fighter +0x3C and +0x3E = port; the select's and the wins' words
   reset; `0x197BD8(port, playing)`; `0x197BA8(port, 1)`; the cursor's cell `0x1E4EE8`: 9 or 10, or the saved side
   cells u8 `0x36C2EB + port` when the CURSOR option is set.
4. Bytes G+4..+7, +0xB, +0xD = 1; G+8..+0xA = 0; G+0xC = the quick-select option; the step script (10.2) starts.
5. By kind (flags are bytes at G+):

| Kind | Cleared | Set | Also |
|---|---|---|---|
| 1, 10 | 4, 5, 7 | 0xA, 0xB | time 1, mode 4 (no select) |
| 2 STORY | 5, 0xD | | |
| 3 VS | 5 | 8, 0xA, 0xC | s16 +0x44 / +0x46 / +0x48 / +0x4A / +0x4C = 0, 100, 0, 100, 0; +0x50..+0x58 = −1 |
| 4 TEAM | 7 | 0x2B, 6, 8, 9, 0xA, 0xC | +0x44 = 0; 26 words +0xEC = 0; 4 words +0xDC = 26; +0xD8 = 0; without a replay bytes +0x75, +0x82 = 4 (team size) and 21 words +0x84 = 0 |
| 5 TIME ATTACK | 5..0xA, 0xD | 4; 0x2B = 2 | level 1, time 2, guard damage 0 |
| 6 SURVIVAL | 5, 6, 8 | 0x2B, 4, 7, 9, 0xA | as 5, plus the used-character lists at +0x54..+0x137 |
| 7, 8 PRACTICE, TRAINING | 5, 7, 8, 0xA | 0x2B | time 5; training sets `0x356084` = 1 |
| 9 TEKKEN FORCE | 5, 7, 8, 0xA, 0xD | | guard damage 0, ladder length 4 |

6. A replay: G+5 = 0 and mode 4. Time ≥ 5: `0x356080` = 1. For the select: `0x357828` = G+5, S+4 = 3, the random
   ladder `0x1E7240(G+0x24)` (table `0x30F2D0`, last fight always character 11), then `0x1DDE48`: mode 6, or 7
   when u8 G+0xC ≠ 0. TEAM and VS therefore always use mode 7 (`0x1E6BA0`), and so does any other mode with the
   quick-select option. Last, sound byte 0x60.

The sound byte queue: u32 `0x357A00` is its write pointer, u32 `0x357A04` its count.

### 10.2 The step script

`0x1DE808(_, script, line)` copies one line of a script to `0x36C140` as (code, value) pairs up to code 0x18. A
script is 0x38 bytes at `0x2B8E60`: count, line pointers, and the value lists of the codes 0x19 (+0xC) and 0x1D
(+0x14). The lines before the asked one consume their values. The counters end in u8 `0x357879` and `0x35787A`.

### 10.3 The select's files

- Requests `0x1F7410`: slots 0x50, 0x51, 0x53, 0x55, 0x52; `0x1F74D8` waits for all but 0x52 (the big portraits).
- `0x1F7538` builds the picture tables of files 0x79, 0x7E, 0x84, 0x87 (15, 24, 27, 40 pictures) with `0x24F220`, when
  `0x357AFC` = 1; then it is 2. The portraits' table (file 0x81, 28 pictures) follows once slot 0x52 is loaded
  (`0x1F7A70`), which sets u32 `0x3568D4`: the side panels wait for that word (§9.4 state 0).
- `0x1DD110` gives every picture of a table the same place in GS memory: one is uploaded at a time.
- `0x1F6B88` sets the draw state of §9; `0x1F7670` lets everything go after the pick.

### 10.4 The fighters' files

The select asks with u32 `0x3569A0 + 4·port` = 1. Each frame the main loop calls `0x202638` just before the resource
servicer: for a port with 1 or 2 it sets 2, applies `0x202000` to the list `0x311898` + 13·port, requests the files
of the fighter's file number (+0x48) unless `0x202510` says they are loaded, and clears the word. The select leaves
sub 2 when both ports' files are loaded (`0x2025C0`).

## 11. Screens not yet mapped

- The old `charsel`/`char2` dumps are attract fights (game kind 10, mode 4); the select screen is §8. The
  `main_menu` save is the attract **VS screen** (STEVE vs PAUL, `Get Ready for the Next
  Battle`), mode 4 with kind 1, not the main menu. Which records draw the select screen's portraits and cells, and where they are placed, is still unknown.
- Records 105/106, 103/238 and 1120: formats unknown.
- How the `2DL` blocks become queue entries (the load-time conversion): unknown. The per-frame draw is §9.
