# Fight HUD (J6)

Status: **first pass, 2026-12-08.** The fight-screen overlay: timer, health bars, damage trail, round-win
pips, name plates, the top text line, and the big announcement text (ROUND / READY? / FIGHT! / K.O. / result).
Facts were read with Ghidra (reading only, rule 1) and checked against the fight captures. Round states, the
timer and health rules are in `round_flow.md`; fonts and the text printer are in `text.md`.

Markers: **verified** (command, capture or Ghidra read), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py hud   "/game/SLUS-20328 (1.00).iso" build/flow/ko_match1_ee.bin
docker/dev.sh python3 -I tools/flow/t4flow.py state "/game/SLUS-20328 (1.00).iso" build/flow/ko_match1_ee.bin
```

(`build/flow/<capture>_ee.bin` = `eeMemory.bin` taken from `saves/fights/<capture>` with host `zipfile`.)

## 1. Pieces and where their state lives

| Piece | State | Drawn with | Status |
|---|---|---|---|
| Round timer (the big `47`) | `s32 0x356064`, frames left; shown as frames / 60, clamped 0–99 | record 1096 picture 0 (digit strip) | verified (`hud ko_match1`: 2830 → 47, screenshot shows 47) |
| Health bars | fighter `+0x6BC` health, `+0x6C0` max (fighters = `u32@0x2A9420/24`) | record 1096 picture 4 as a textured quad | verified (Ghidra `0x1F1628`) |
| Damage trail (the lighter chunk after a hit) | 128 slots × 0x80 at `0x392EB0`; previous percentages at `0x3578E8` (u32 × 2) | record 1096 picture 3 as a quad | verified (Ghidra `0x1F1260`, `0x1F13E8`) |
| Round-win pips | fighter `+0x8E` rounds won; animation per side at `0x392E70 + 0x1C·side` | record 1096 pictures 6/7 (+ 9 glow, 8 flash); Team Battle 15/16/18, flash 17 | verified (Ghidra `0x1F0F78`, `0x1F0B50`; `hud ko_match1`) |
| Name plates | fighter `+0x48` character id → plate index | record 1097 (24 plates, 128×18) | verified (Ghidra `0x1F1628`, slot binding) |
| Top line (`STAGE 1  00:27:38`, `CREDIT 0`, mode names, `WINS:n`, score) | game block `0x2A8BF8` | program text, font 1 (text.md) | verified (text queue in `ko_match1`, `round1_transition_match1`) |
| Announcement text (ROUND n, READY?, FIGHT!, K.O., …) | 16 slots × 0x74 at `0x392730` | record 1 font atlas (fonts 2/3) with one of the 25 CLUTs | verified (Ghidra `0x1EFD20`, `0x1EFFA8`, `0x1EF7F0`) |
| Time-out percentages (` 83%` / `100%`) | fighter `+0x6C8` | program text font 1 at (212, 74) / (372, 74) | verified (`state timeout_match3`) |
| Combo / counter-hit text | **none in arcade fights**: no such string or HUD call exists outside practice | — | inferred (string table `build/re/strings.tsv` has no COUNTER/HITS string; no HUD call found) |
| Practice `DAMAGE n (p%)` line | unknown owner | unknown (resource loads for kind 7, slots 0x6B/0x6D) | unknown |

Tekken 4 has **no recoverable health**: the only health word the HUD reads is `+0x6BC`. The "yellow chunk"
seen after a hit is the damage trail of §3.2, which only fades. (inferred: from the HUD reads; the colour comes
from picture 3)

## 2. Resources

`u32 0x01B213C0[i]` is a table of buffer pointers (getter `fn 0x205CE8(i)`; setter
`fn 0x205CD0(i, v)` — `u32@(0x1B213C0 + 4·i) = v`, ported: `buffer_table_set`, diff test
`buffer_table_set`; getter `fn 0x205CE8(i)` — returns `u32@(0x1B213C0 + 4·i)`, ported:
`buffer_table_get`, diff test `buffer_table_get`). The HUD uses:

| i | Content | Status |
|---|---|---|
| 0x45 | record **1096** loaded (resource slot 77) | verified (header match, `ko_match1`) |
| 0x46 | record **1097** loaded (slot 78) | verified (header match) |
| 0x47 | 19 × 0x20 picture entries for 1096: `{u64 TEX0, u64 TEX1-ish, u32, u32, u32, TIM2 picture header*}`; width/height are the picture header's `+0x14`/`+0x16` | verified (dump; entry 4 → 256×21) |
| 0x48 | 24 × 0x20 picture entries for 1097 | verified |
| 0x49 | sprite list, ≤ 0x30 entries × 0x28, count `0x3568A4` | verified (Ghidra) |
| 0x4A | name-plate list, ≤ 8 × 0x28, count `0x3568A8` | verified |
| 0x4B | quad list, ≤ 0x84 × 0xA0, count `0x3568AC` | verified |

Loading: fight sub-mode 8 (`0x1DF720`) calls `0x1F1C10`, which loads slot 77 → 0x45 and slot 78 → 0x46 (not
in kind 10), plus kind-specific extras (slot 0x6B; kind 7 slot 0x6D; kind 9 slot 0x6F). Sub-mode 9 (`0x1DF7B8`)
calls `0x1F1DF8`, which, once loading is done, uploads the pictures and fills the 0x47 (19) and 0x48 (24)
tables (`0x24F220`). (verified, Ghidra; sub-modes from main_loop.md)

**Record 1096** (19 TIM2 pictures, 4bpp unless noted; verified `t4flow.py hud`, pictures viewed):

| # | Size | Content |
|---|---|---|
| 0 | 360×32 | timer digits `0–9` then `∞` in two cells; cell 30×32 |
| 1 | 304×52 | health-bar frame |
| 2 | 256×21 | bar background (dark) |
| 3 | 256×21 | bar, white/cyan (damage trail) |
| 4 | 256×21 (8bpp) | bar, red→yellow gradient (health) |
| 5 | 80×39 | timer box |
| 6 / 7 | 24×14 | pip empty / pip lit |
| 8 | 152×57 (8bpp) | pip flash |
| 9 | 48×31 | pip glow |
| 10 / 11 | 304×49 | a caption line, Japanese / English ("Let's see what you've got.") — user unknown |
| 12 | 344×29 | small digits `0–9` (cell 34×29), used by `WINS` |
| 13 / 14 | 88×25 | `WIN:` / `WINS:` |
| 15 / 16 | 16×19 | Team Battle pip empty / lit |
| 17 | 112×56 (8bpp) | Team Battle pip flash |
| 18 | 32×40 | Team Battle glow |

## 3. The per-frame fill: `fn 0x1F1628` (verified, Ghidra)

Reached from the round tick `0x1BE1D0` (round_flow.md §2) → `0x1EB758` (unless the round state is 0x15 or the
main mode is 6/7); `0x1EB758` calls `0x1F1628` except in kinds 1/10 (attract), then `0x1EB5A8` (top line,
§5) and `0x1EADD8` (time-out percentages). It runs once per frame (guard word `0x3568B0`, cleared by the
drawer). In TEKKEN FORCE (`0x25C028() ≠ 0`) only the timer is queued, at y 0x198.

Coordinates are GS 1/16 pixel on the 640×448 frame; sprite (x, y) is the **centre**.

Queued every frame (picture, flags, x, y in pixels):

| What | Picture | Flags | x, y |
|---|---|---|---|
| timer box | 5 | 1 | 322, 34 |
| P0 frame | 1 | 2 | 171, 35 |
| P1 frame | 1 | 10 (mirrored) | 466, 35 |
| timer digits | 0 | 1 | 304 (+29 per digit), 34 |
| P0 bar background | 2 | 1 | 155, 36 |
| P1 bar background | 2 | 9 (mirrored) | 482, 36 |

### 3.1 Health bar

With W = bar picture width (256), Hb = its height (21), h = health, m = max: length
L = W if h ≥ m, 0 if h ≤ 0, else `trunc(h · 3808.0 / m) − 0xEE0 + W·16` (1/16 px). So a non-empty bar is
18 px plus 238 px × h/m. The quad is a parallelogram with a 14 px slant (`0xE0`), y from `(0x24 − Hb/2)·16`
to that + Hb·16 − 8:

- P0 grows to the left from the fixed right edge x = (W/2 + 0x9B)·16 = 283 px;
- P1 grows to the right from x = (0x1E2 − W/2)·16 − 8 = 354 px − ½.

UVs follow the visible part of the texture. The quad goes to list 0x4B with picture 4, flags 1, alpha
scale 1.0. Its four corners and UVs are kept per side at `0x396EB0 + 0x40·side` / `0x396F30 + 0x20·side`.

### 3.2 Damage trail

If the previous frame's percentage (`0x3578E8 + 4·side`) is above the current `+0x6C8`, `0x1F1260` takes a
free slot at `0x392EB0` (128 × 0x80) with **last frame's** bar quad, state 1, timer 15, alpha 1.0. Then the
previous percentage is updated. `0x1F13E8` (called each frame before the bars) queues every live slot as a
picture-3 quad (flags 3 = subtractive blend, see §4): state 1 for 15 frames, then state 2 for 30 frames while
alpha drops by 1/30 (`f32 0x355174`) per frame, then free. Counters freeze while the game is paused
(`0x1A8F70() ≠ 0`). (verified, Ghidra)

### 3.3 Round-win pips, `fn 0x1F0F78` (not in kinds 1, 7, 8, 10)

Per side, `{state, timer, count, flag, x, y, f32 phase}` at `0x392E70 + 0x1C·side`. `0x1F0F50(side)` sets the
flag when that side wins a round (round_flow.md §5.2).

- Every state draws the resting pips (`0x1F0B50`): N = rounds to win (`0x357D74`; Team Battle: its own count
  at `0x2A8C6C`); pip i at x = 0xFF − 23i (P0) / 0x17E + 23i (P1), y = 0x3B − i; lit pips (i < count) are
  picture 7 + glow 9 (flags 9/1 P0, 10/2 P1… mirrored on P0), others picture 6. Team Battle: pictures
  16+18 / 15, x 0x107 − 16i / 0x176 + 16i, y 0x3E, scale 2.0.
- State 0 → 1 when the flag is set (timer 30). State 1 waits 30 frames, then sets count = rounds won, the
  flash position (P0 x = 0xFF − 23(w−1) + 3, P1 x = 0x17E + 23(w−1) − 3, y = 60 − w), phase = π/4, state 2.
- State 2 queues picture 8 (flags 6 = additive, fixed alpha) at that position with alpha scale sin(phase)
  (Team Battle: picture 17, × 0.7); phase += π/40 per frame until ≥ π, then state 0 and the flag clears.
  (verified: `hud ko_match1` shows P0 in state 2, count 2, (235, 58), phase 2.513 = π/4 + 22·π/40.)

### 3.4 Name plates

Plate = `0x24F0C0(0x1E2FF8(fighter+0x48))`; if ≥ 0, record-1097 plate at (86, 57) for P0 and (557, 57) for P1,
flags 1. (verified, Ghidra; the plate-index mapping itself is not decoded.)

The record-1097 plate table is indexed by the **char id** (the same id as `rig+0x178`, character_render.md:
Kazuya 14, King 3), not the name index. Order read from the decoded plates (2026-12-08): 0 PAUL, 1 LAW,
2 LEI, 3 KING, 4 YOSHIMITSU, 5 NINA, 6 HWOARANG, 7 XIAOYU, 8 CHRISTIE, 9 JIN, 10 JULIA, 11 KUMA, 12 BRYAN,
13 HEIHACHI, 14 KAZUYA, 15 LEE, 16 STEVE, 17 MARDUK, 18 COMBOT, 19 PANDA, 20 VIOLET, 21 EDDY, 22 MIHARU,
23 PAUL. (`0x1E2FF8` maps the fighter's `+0x48` file index to this char id; the engine uses the char id
directly.) (verified: plates rendered and read)

### 3.5 Timer digits, `fn 0x1F0700`

Shows `∞` (cells 10, 11, step 28 px) when the timer hold `0x356080 ≠ 0` outside practice, or in practice
(kind 7) when `0x1AD4B0() == 0`, and not in TEKKEN FORCE. Otherwise two digits (cells = digits, step 29 px);
when `0x1AD4B0() ≠ 0` the value is `30 − u32@0x35601C / 60`. (verified, Ghidra; practice screenshot shows ∞)

## 4. Drawing: `fn 0x1F1EF0` (verified, Ghidra)

Called from `0x250988`, main-loop step 5 (main_loop.md). It flushes, in this order: the sprite list 0x49
(pictures 0 and 12 as cells via `0x24FA88`, others whole via `0x24F450`), the quad list 0x4B (`0x250048`),
then the name plates 0x4A. Each list is reset after drawing. The TEX0 is re-sent only when the picture
changes. Every primitive is a GS SPRITE (quads: a 4-vertex strip) with Z = 0xFFFFFF0, UV in 1/16 texels.

Sprite entry (0x28): `+0 picture, +4 flags, +8 x·16, +0xC y·16, +0x10 z, +0x14 sx, +0x18 sy (0x100 = 1:1,
half extents = w·s >> 9), +0x1C f32 alpha scale, +0x20 cell index, +0x24 cell w | h << 16`.

Flags: bits 0–1 blend (0 none, vertex alpha 0x40; 1 ALPHA 0x44 normal; 2 0x48 additive; 3 0x42
subtractive); bit 2 fixed alpha (FIX = scale·128) instead of vertex alpha scale·64; bit 3 mirror U; bit 4
mirror V; bit 5 forces bilinear filtering in TEX1. Vertex RGB 0x80,0x80,0x80. (verified, Ghidra
`0x24F378`, `0x24F450`)

## 5. Text on the HUD

- **Top line** `0x1EB5A8` (sub-mode > 0xC, not in replay playback or kinds 1/10): per side a code from the game
  kind (0 arcade: `0x1EB328`, 2, 4, 5, 6, 8, 9, 10…) selects one of 15 cases (table `0x30F6B0`) at x
  140 / 480: `STAGE %2d` or ` FINAL  ` plus `  %02d:%02d:%02d` (elapsed time from `G+0x40 + G+0x38`
  frames, `0x1EAF10`; `0x1E9C30` does the split — minutes `n/60/60`, seconds `(n/60)%60`,
  hundredths `(n%60)*100/60`, clamped to 99:59:99 at 100 minutes; ported: `flow_frames_to_time`,
  diff test `flow_frames_to_time`), `GAME OVER`, `PLEASE WAIT`, `TEAM BATTLE`, `TIME ATTACK`,
  `SURVIVAL`, `PRACTICE`,
  `STORY BATTLE`, `TRAINING`, `REPLAY`, `WINS:%n` (`0x1EB068`, + pictures 13/14 and 12 via `0x1F2100`),
  `SCORE %8D`. Printer `0x22BAF8`, font 1. (verified: Ghidra + text queue `STAGE 1 … 00:27:38`, `CREDIT 0`)
- **Time-out percentages** `0x1EADD8`: `%3d%%` for both sides at (212, 74) and (372, 74), font 1, colour 1
  for the leader, 3 for the other, 7 on a tie. (verified, `state timeout_match3`)

## 6. Announcement text: `fn 0x1EFD20` → slots `0x392730` (verified, Ghidra)

`0x1EFD20(x, y, colour, font, string, hold, f32 start_scale)` takes a free slot (16 × 0x74): state 1, 8
frames; scale goes from start_scale to 1.0 in 8 steps. The main-loop tail calls `0x1EFFA8`, which draws and
steps every slot: state 1 zoom (8 frames) → state 2 hold (`hold` frames) → state 3 zoom to the target scale
over 8 frames with alpha falling by 0.125/frame → free. Slots are cleared when the round is not running
(`0x197A48() == 0`). The draw (`0x1EFE50` → `0x1EF7F0`) lays out one glyph per character from the record-1
atlas (60×61 cells, 6 per row, lower case folded to upper), 27 px advance for font 2 and 52 px for font 3,
glyph size 30 / 60 px × scale, centred; the colour index selects one of the 25 CLUTs (text.md §5.1).

Callers (with the round states of round_flow.md):

| Text | When | x, y, colour, font, hold, start scale |
|---|---|---|
| `ROUND %d` / `FINAL ROUND` | state 4, c = 8 | 225 / 171, 186, 10, 2, 30, 1.25 |
| `READY?` | state 4, c = 8 | 164, 228, 10, 3, 30, 1.25 |
| `FIGHT!` | state 4, c = 0x70 | 164, 194, 7, 3, 30, 2.0 |
| `K.O.` / `TIME UP` / `DOUBLE K.O.` / `PERFECT` / `GREAT` | state 8 (and 0x13/0x14) at t = 2, `0x1BB7B0` | (640 − 52·len)/2, 194, 7 (TIME UP 14), 3, 60, 2.0 |
| `YOU WIN` / `YOU LOSE` / `DRAW` / `<name>` + `WINS` | states 0xA/0xB at t = 0x82, `0x1BB9F0` (text set by `0x1BB840` in state 9) | centred, 194 (one line) or 164 / 224, colour 5/6/13, 3, 120, 1.25 |

The result index is `0x1BB5E8()` of the result flags (round_flow.md §5.1); the table `0x30B998` gives
`{string, voice id, ?}`: K.O. 0x10CD, TIME UP 0x10D1, DOUBLE K.O. 0x10CE, PERFECT 0x10D0, GREAT 0x10CF.
(verified, table dump)

## 7. Engine notes

- The HUD is pure 2D over the 3D frame: records 1096/1097, the record-1 atlas and the program text. No RAM
  is needed to draw it; the state is the fight state above.
- Open: the plate-index mapping `0x1E2FF8`/`0x24F0C0`; the 0x47 entry fields besides TEX0 and the picture
  pointer; pictures 10/11; the practice overlay; the exact GS TEX0/TFX values per picture (read them from
  table 0x47 in a capture when porting).
