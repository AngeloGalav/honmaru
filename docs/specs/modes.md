# Game modes and flow (J6)

Status: **first pass, 2026-12-08.** This spec covers the top-level mode machine, the game kinds behind the main
menu, how a match's fighters and stage are chosen (select table, per-file table, arcade and Story ladders), and
the resolver that turns them into DATA.BIN records. `main_loop.md` has the per-frame loop; `menus.md` covers the
screens. Addresses are `SLUS_203.28`'s.

Markers: **verified** (with the command or capture), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py chars  "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py stages "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py strings "/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/flow/t4flow.py state  "/game/SLUS-20328 (1.00).iso" build/flow/<save>_ee.bin
```

The saves used are the PCSX2 states in the main tree's `saves/` and `build/pcsx2_dump/` (user's own, not in git).
Their `eeMemory.bin` is extracted with host `zipfile` (text.md).

## 1. The mode word

| Fact | Status |
|---|---|
| The current mode is the u32 at `0x00357D38`, followed by the pending and previous modes. Sub-states are at `0x00357D44` (current, pending, previous). | verified (`state`: `ko_round1_match2` = modes (4, 14, 6), subs (13, 31, 9)) |
| A screen requests the next mode with `fn 0x00197888(mode, sub)`. It takes effect at the next frame's dispatch (main_loop.md). | verified (Ghidra) |

## 2. Game kind `0x002A8BF8`

`fn 0x001DD7F8(kind, pad mask)` starts a game: it stores the kind, fills the per-kind flag bytes
`0x002A8BFC…0x002A8C05`, and requests the pre-fight mode (§3). (verified, Ghidra; the menu table is in menus.md §2)

| Kind | Game | Started from | Status |
|---|---|---|---|
| 0 | ARCADE | main menu | verified (`ko_match1`, `ko_round1_match2`: kind 0) |
| 1 | attract CPU fight | mode 1 (attract) | verified (Ghidra) |
| 2 | STORY BATTLE | main menu | verified (Ghidra) |
| 3 | VS BATTLE | main menu, needs two pads | verified (Ghidra) |
| 4 | TEAM BATTLE | main menu | verified (Ghidra) |
| 5 | TIME ATTACK | ARCADE's alternate button | verified (Ghidra) |
| 6 | SURVIVAL | main menu | verified |
| 7 | PRACTICE | main menu | verified |
| 8 | TRAINING | main menu | verified |
| 9 | TEKKEN FORCE -ASSAULT- | main menu, after memory-card states | verified |
| 10 | demo / theater fight | mode 0xB (ranking loop), THEATER | verified (`charsel`, `char2`: kind 10 in mode 4) |

**Correction for the J4 docs:** the "demo active" test there (`fn 0x0025C028`: kind == 9 and mode == 4) is
**TEKKEN FORCE active**, not a demo. Kind 9 is the TEKKEN FORCE row of the main-menu table. (verified, Ghidra +
`t4flow.py menu`)

## 3. Modes

| Mode | Handler | Role | Status |
|---|---|---|---|
| 0 | boot | sub-states 0–3. Runs the memory-card boot job (saves.md §4, start state 0x1E), then requests mode 5 | verified (Ghidra) |
| 5 | `fn 0x001E1208` | **inferred: the boot sequence before the title** (an earlier reading called this the title: the `title_press_start` capture is in mode 1, see below). After at least 0xB4 frames and the step descriptor's end, it fades out and calls `fn 0x00228580(1, 0, 1,0, 2,0)`: play movie 1, then go to mode 1 if there was no input or mode 2 if Start was pressed (inferred from the two (mode, sub) pairs) | verified (Ghidra) |
| 8 | `fn 0x00227BD8` | **movie player** (below) | verified |
| 1 | `fn 0x001E0728` | **title** (PRESS P1 START BUTTON). Verified 2026-12-17: the `title_press_start` capture has mode 1, and this handler starts and drives the title's backdrop video (`0x1FE3C8`, `0x1FE498`, `0x1FE520`, `0x1FE668`; menus.md §9.15). Idle, it goes on to the attract demo: `fn 0x001DD7F8(1, 0)`, a CPU vs CPU fight | verified |
| 2 | `fn 0x001E0AA0` | **main menu** (menus.md §2) | verified |
| 3 | | options (menus.md §3) | verified |
| 6 / 7 | `fn 0x001DDE48` requests; mode 6 handler `fn 0x001E4A68` | **character select, then the versus/loading screen** (sub-states in menus.md §8; the select is sub 2, verified by the `character_select` capture). Mode 7 if `0x002A8C04` is set, else mode 6. Both request mode 4 | verified (Ghidra); capture `loading_screen_before_match_match2` shows `STAGE 2` |
| 4 | | **fight** (J4) | verified |
| 9 | `fn 0x001EB908` | **results / name entry / ranking** (the `1ST`…`20TH`, `CHAMPION`, `NEW RECORD` strings) | verified (string xrefs) |
| 0xB | `fn 0x001FD6F0` | **records loop** in attract: cycles the record pages listed at `0x003103B8` (0xFF-terminated), then alternates the title (mode 5) and a demo fight `fn 0x001DD7F8(10, 0)` | verified (Ghidra) |
| 0xC | `fn 0x0026C178` | **unknown** | — |
| 0xD | `fn 0x00213518` | **theater**: movies via `fn 0x00228580(id, 1, 0xD,0, 0xD,0)`, and fights via `fn 0x001DD7F8(10, 0)` with the fight id in `0x002A8C16` | verified (Ghidra) |

### Movie player

`fn 0x00228580(movie, kind, mode A, sub A, mode B, sub B)` requests mode 8. **Movie m is record 47 + m**
(`fn 0x00215390` reads index row `m + 0x30`). Records 47–74 are MPEG video streams, each starting with the sequence header
`00 00 01 B3`, 18–179 MB. Record 59 is empty, so movie 12 is a gap. Row m of the 16-byte table at `0x0031D690`
holds the movie's parameters (layout unknown). When the movie ends, the player continues to (A, sub A) or
(B, sub B) depending on `0x01CCABD8`. (verified: Ghidra, and `t4flow.py survey … 45-80`)

**The player's object** is at `0x1CCAB40` (facts read from `0x227BD8`; the port `film_over`, `film_skips` has no diff test, the player
being hardware): +0 step, +4 kind, +0x68 the film, +0x74 no white after it, +0x7C the sides that may skip, +0x80 where to go after
it (mode, state), +0x88 when skipped, +0x90 when taken off, +0x98 how it ended (0, 1, 2). Kind 0 (the opening) is taken off by Start
(input.md); kind 1 is skipped by any face button or Start, kind 3 (endings) by a playing side's Start, from 20 ticks on.

**Story's scenes** (`0x2B8E60`, 0x38 bytes per character: the count of fights, a script for each; code 0x19 a scene, 4 the fight, 0x1D
a film): a prologue before the first fight, nothing before the others, an epilogue and the ending film after the last. Heihachi and
Jin have a ninth fight, with a second film (**verified** in the capture's RAM; `story_battle`).

### After a match

`fn 0x001E0018` routes on the game kind: kind 2 (Story) → mode 9, kind 1 (attract) → mode 0xB, kind 10 → back to
the caller (attract or theater), every other kind → main menu. (verified, Ghidra)

**Arcade ending:** `fn 0x001E0580` calls `fn 0x00228580(ending, 3, 4,0x1E, 4,0x1E)`, where `ending` is the byte
at `gp−0x52EF` (inferred: the player character's ending movie). (verified call; argument meaning inferred)
The byte is written only by `fn 0x001DEA00`, which pops a 2-byte pair from the mode step-script (pointer
`gp−0x6900`): first byte = next sub-state, second = this parameter — so the movie id is a script parameter of
the arcade flow, not a per-character table read. (verified: only two `sb -0x52EF(gp)` sites in the program,
both in that family)

**FMV stream facts (2026-12-08):** each movie record begins directly with an MPEG **sequence header**
(`00 00 01 B3`): width 640, height 448 (the 12-bit fields `0x280`/`0x1C0`), aspect 4:3, frame_rate_code 3,
followed by a `sequence_extension` (`00 00 01 B5`) — MPEG-2, 4:2:0, interlaced (`progressive_sequence` = 0),
Main Profile at the PS2's 640×448. Playback is through the IPU (`libmpeg`/`libipu`, plan §2). A decoder is
open decision **D14** (plan §7); until then the engine shows an ending placeholder (mode_screen ENDING phase).
(verified: sequence headers of records 47–74, movie 12 = record 59 empty)

### Arcade path, boot to ending (verified per step above; end to end not yet run)

mode 0 boot → 5 title → (movie 1 → 1 attract fight ↔ 0xB records) … Start → 2 main menu → ARCADE:
`fn 0x001DD7F8(0)` → for each of the 8 ladder slots: 6/7 pre-fight → 4 fight → continue / game over → after slot
7, ending movie via 8 → 9 results/name entry → 2.

## 4. Characters

### 4.1 Select table `0x002BA620` (verified, `t4flow.py chars`)

21 select slots × 12 bytes: `{u32 *costume files, s16 costume count, u16 unlocked count, u16 name file, u16 _}`.
`fn 0x001E2F50(c, costume)` returns the **character file n** = `files[costume]`.

| c | Name | Files | c | Name | Files |
|---|---|---|---|---|---|
| 0 | PAUL | 0, 1 | 11 | KUMA | 44, 45 (45 = PANDA) |
| 1 | LAW | 4, 5 | 12 | BRYAN | 48, 49 |
| 2 | LEI | 8, 9 | 13 | HEIHACHI | 52, 53 |
| 3 | KING | 12, 13 | 14 | KAZUYA | 56, 57 |
| 4 | YOSHIMITSU | 16, 17 | 15 | VIOLET | 60–63 (62, 63 = LEE) |
| 5 | NINA | 20, 21 | 16 | STEVE | 64, 65 |
| 6 | HWOARANG | 24, 25 | 17 | MARDUK | 68, 69 |
| 7 | XIAOYU | 28–31 | 18 | COMBOT | 72, 73 |
| 8 | CHRISTIE | 32–34 | 19 | MIHARU | shares slot 7's list; name file 31 |
| 9 | JIN | 36–39 | 20 | EDDY | shares slot 8's list; name file 34 |
| 10 | JULIA | 40, 41 | | | |

### 4.2 Per-file table `0x0030E100` (verified, `t4flow.py chars`)

112 files × 0x1C: `{u16 c, u16 costume, u32 name index (text.md §2.1), s32 ids at +8/+0xC/+0x10, s32 story index
at +0x14, fn *unlock at +0x18}`. The `+0` char id getter is `fn 0x001E2FA0(i)` (reads `s16@(0x30E100 +
0x1C·i)`) — ported: `file_char_id`, diff test `file_char_id`.

- Unlock functions: `0x001E2C88` returns 1 (always), `0x001E2C80` returns 0 (never), and `0x001EC350` tests a
  progress bit (`fn 0x001EC0A0(0x0036C2B8, c, bit)`).
- The files that are always available are PAUL, LAW, KING, YOSHIMITSU, HWOARANG, XIAOYU, CHRISTIE, KAZUYA, STEVE
  and MARDUK. These are Tekken 4's ten starting characters (inferred match). The others unlock through progress
  bits.
- Files 76–111 are TEKKEN FORCE fighters (FORCE soldiers and PAUL/KAZUYA variants), never selectable.
- **Character file n → records 319 + 6n … 324 + 6n**; the model is record 321 + 6n (resolver type 2, §6).

The per-player file is the int[2] at `0x003578A0` (setter `fn 0x001E50A0`, getter `fn 0x001E5070` —
the getter reads `u32@(0x3578A0 + 4·n)`, ported: `flow_player_file`, diff test `flow_player_file`),
mirrored as
u16 at `0x00357F80`. Captures (`t4flow.py state`), all verified:

| Save | P1 | P2 |
|---|---|---|
| `ko_match1` | 56 KAZUYA (model 657) | 13 KING costume 1 |
| `ko_round1_match2`, `timeout_match3` | 56 KAZUYA | 68 MARDUK (model 729) |
| `attract` | 56 KAZUYA | 29 XIAOYU |

## 5. Stages and ladders

### 5.1 Stage ids

Stage s loads records **991 + 4s … 994 + 4s** (resolver type 1); for example, the beach (5) is 1011–1014, and
1011 is its sound bank. (verified: `state` prints the loaded stage, and the records match the J5 stage work)

The BGM name list at `0x00313030` (`{u32 id, char *name}`, verified with `t4flow.py strings`): 0 SELECT 1P,
1 SELECT 2P, 2 NEW CHALLENGER, 3 AIRPORT, 4 BUILDING, 5 MALL, 6 JUNGLE, 7 SHINJUKU, 8 BEACH, 9 LABORATORY,
10 PARKING AREA, 11 UNDERGROUND, 12 ARENA, 13 HEIHACHI (DEMO), 14 HON-MARU, 15 NAME ENTRY, 16 CONTINUE?,
17 GAME OVER, 18 STAFF ROLL, 40 PROLOGUE, 42 RESULTS.

| Stage | Name | Status |
|---|---|---|
| 0–8 | BGM s + 3: 0 AIRPORT, 1 BUILDING, 2 MALL, 3 JUNGLE, 4 SHINJUKU, 5 BEACH, 6 LABORATORY, 7 PARKING AREA, 8 UNDERGROUND | rule inferred; 2 MALL, 3 JUNGLE, 4 city (Shinjuku), 5 BEACH verified by screenshots |
| 11 | HON-MARU (BGM 14), arcade's last stage, Heihachi | inferred |
| 9, 10, 16 | used only by Story ladders | unknown names |

### 5.2 Arcade ladder (`fn 0x001E8950`; verified, Ghidra + saves)

- **8 fights.** The opponents are built by `fn 0x001E76B8`:
  - The fixed list at `0x003566D8` (`gp−0x6498`, entries `{slot, select c, costume mask}`) holds a single entry:
    **(7, 13 HEIHACHI, mask 1)**, so Heihachi is always the eighth opponent.
  - The excluded list at `0x003566E0` is empty.
  - Every other slot gets a random select entry, never 19 or 20, the player's own slot, or one already used,
    with a random unlocked costume.
  - The result is stored at `0x0036C5A0` as `{c, costume}` × 8.
- The stages are built by `fn 0x001E7240(count)`. Slot i draws from a candidate list at `0x0030F2D0`, skipping
  stages already used and stage 9; the last slot is stage 11. The result is stored at `0x0036C578`.

| Slot | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Candidates | 0 2 5 | 3 4 | 3 4 8 | 0 2 5 | 1 6 | 3 8 7 | 1 6 | 11 |

Captures (`t4flow.py state`):

| Save | Stages | Opponents |
|---|---|---|
| `ko_match1` | 5 4 3 2 1 7 6 11 | KING/1, MARDUK/0, PAUL/1, CHRISTIE/0, YOSHIMITSU/0, XIAOYU/0, HWOARANG/1, HEIHACHI/0 |
| `timeout_match3` | 2 4 3 5 1 7 6 11 | first: MARDUK/0 |

In every capture, the loaded stage and P2 equal the ladder entry for the current match. (verified)

An alternate fixed list at `0x003566E8` holds (0, 18 COMBOT, 3), (1, 11 KUMA, 3), (2, 14 KAZUYA, 3),
(3, 13 HEIHACHI, 2). Its use is **unknown** (inferred: a special or unlock ladder).

### 5.3 Story ladders (`fn 0x001E9438`; verified, `t4flow.py stages`)

The table at `0x002B8E60` has 23 entries × 0x38, indexed by the per-file story index (§4.2):
`{+0 fight count, +0x18 list, +0x20 fixed opponents {slot, c, costume mask}, +0x28 fixed stages {slot, stage, _},
+0x30 excluded c}`. The ladder is built by `fn 0x001E73E8`, `0x001E76B8` and `0x001E7C10` into **the same arrays as Arcade**:
stages at `0x0036C578` and `{c, costume}` at `0x0036C5A0`, with room for 9 entries. A costume mask bit k
selects costume k. (verified, captures below; earlier drafts named `0x0036C5E8`, which is the word after the
9th entry and holds (−1, −1, 1, 0) in Story, meaning unknown)

| Save | Character (story index) | Stages | Fixed entries seen |
|---|---|---|---|
| `story_battle` | KAZUYA (15), 9 fights | 0 3 8 2 6 7 1 **9 16** | slot 6 JIN/1 (mask 3), slot 7 HEIHACHI/1 (mask 2), slot 8 JIN/3 (mask 8); P2 = slot 0 XIAOYU/1 on stage 0 |
| `story_intro_law` | LAW (1), 8 fights | 2 3 8 0 6 7 1 **11** | slot 7 HEIHACHI/0; slot 8 still holds the previous run's entry |

(verified, `t4flow.py state`; the table matches `t4flow.py stages` entries 15 and 1)

- Typical entry: 8 fights, Heihachi at slot 7 on stage 11.
- Rivals and extra fights:

| Story index (character) | Fights | Fixed opponents (slot: character) | Fixed stages (slot: stage) |
|---|---|---|---|
| 0 PAUL | 8 | 6: KUMA, 7: HEIHACHI | 7: 11 |
| 3 KING | 8 | 6: MARDUK, 7: HEIHACHI | 7: 11 |
| 6 HWOARANG | 9 | 7: HEIHACHI, 8: JIN | 5: 8, 7: 11, 8: 7 |
| 9 JIN | 9 | 6: KAZUYA, 7: KAZUYA, 8: HEIHACHI | 7: 16, 8: 16 |
| 14 HEIHACHI | 8 | 7: KAZUYA | 7: 9 |
| 15 KAZUYA | 9 | 6: JIN, 7: HEIHACHI, 8: JIN | 7: 9, 8: 16 |
| 16, 17 LEE / VIOLET | 9 | 7: HEIHACHI, 8: COMBOT | 7: 11, 8: 9 |
| 18 STEVE | 8 | 6: NINA, 7: HEIHACHI | 6: 10, 7: 11 |

  The full list, with the other rivals and the excluded entries, is printed by `t4flow.py stages`.

### 5.4 How the ladders are built (verified 2026-12-22: Ghidra, listing, test `ladder_builders`)

G = `0x2A8BF8`. The select's decide step calls the kind's builder with (G, the player's file). All do nothing when u8
G+0xE ≠ 0 (a ladder is running). Otherwise u32 G+0x34 = 1, G+0x30, +0x38, +0x3C, +0x40 = 0, and `0x1DECD8(G)` notes who
plays: u8 G+0x27 their number, +0x28 their mask, +0x29 the lead's port, +0x2A the other port.

- **Arcade `0x1E8950`:** opponents with the fixed list `0x3566D8` and no barred slots; stages `0x1E7240` (menus.md §10.1).
- **Story `0x1E9438`:** story s = u32 `0x30E114` + 0x1C·file, entry `0x2B8E60` + 0x38·s. The fight count goes to u8
  G+0x24. Fixed opponents +0x20, barred slots +0x30, fixed stages +0x28; the list +0x18 fills the bytes `0x36C5E8` (one
  per fight, 0xFF = none).
- **Tekken Force `0x1E9728`:** opponents with the fixed list `0x3566E8` (four entries), stages 12, 13, 14, 15.

Opponents `0x1E76B8`: each fixed entry {place, slot, costume mask} takes a random costume the mask allows. The other
places take, in order, a random slot among 0..18 that is open (bit of u32 `0x35789C`), not the player's own, not barred,
not fixed and not used yet; its costume starts at random and moves on until it is unlocked and not in the list
`0x3566C8` (three {slot, costume mask} pairs), else 0.

Stages `0x1E73E8` (story): the fixed ones, then for each of the first 7 other places a random one from the place's pool
at `0x30F2D0`, never 9 or 11, never one already used.

### 5.5 Practice (capture)

`practice_mode`: kind 7, mode 4: P1 KAZUYA file 57 vs P2 LAW file 5 on stage 0. The ladder arrays are not
rewritten. (verified, `t4flow.py state`) Practice's menu text is record 9 (text.md §7).

### 5.6 Tekken Force (verified capture, meanings inferred)

`tekken_force` (kind 9): the ladder arrays hold stages **12, 13, 14, 15** and the entries COMBOT/1, KUMA/0,
KAZUYA/0, HEIHACHI/1. The current fight is P2 = COMBOT file 73 on stage 12, i.e. entry 0. Inferred: stages 12–15
are the four Tekken Force levels (records 1039–1054), and the four entries are their bosses. The queued text
`Force Trainee 00` (font 6, priority 0xA0) is the level's HUD.

## 6. The resolver: (kind, file) → record (verified, Ghidra + saves)

`fn 0x00196F98(file, kind)` returns an index **row**; record = row − 1. The table at `0x00309760` holds 71 rows
`{a, b, type, self}`:

| Type | Row |
|---|---|
| 0 | a + file |
| 1 (stages, kinds 0–17) | 992 + a + 4·file |
| 2 (characters, kinds 18–30) | 320 + a + 6·file |
| 3 | 0x77 + a + 3·file |
| 4 | 1110 + file |
| 5 | 1102 + file |
| 6 | 1100 + file |

There are special cases for the Tekken Force kinds 0x19/0x1A and for kinds 7/9 with 0x13. Resource slots are in
`0x002C1148` (menus.md §4); the load requests are at `0x01CC8800` (0x28 bytes each). The captured request sizes
match: request row 0x290 has 61,332 bytes = record 655. (verified)

## 7. Attract demo (bonus)

- The attract fights are **live CPU vs CPU fights**, not recorded inputs:
  - mode 1 starts kind 1 and mode 0xB starts kind 10, both through `fn 0x001DD7F8` with pad mask 0 (verified,
    Ghidra);
  - the `attract` capture shows KAZUYA (56) vs XIAOYU (29) on stage 3 (JUNGLE) with `INSERT COIN` queued (verified,
    `state`).
- Which fighters and stage an attract fight picks is **unknown** (inferred: random, like the arcade ladder).
- No DATA.BIN record is a demo-input stream (ruled out for the records bound by the front-end slots). The
  THEATER fights (kind 10 with an id in `0x002A8C16`) may replay saved data; unknown.

## 8. Unknown / next

- Team Battle (kind 4) and Survival (kind 6) rules: the team size (8 per team, read from flags), and how
  Survival's opponents are chosen. The captures show only the current fight (`team_battle`: KAZUYA 57 vs
  KAZUYA 56 on stage 1; `survival`: KAZUYA vs LAW 4 on stage 5), and neither mode rewrites the ladder arrays.
- Time Attack's ladder. The `timeattack_fight` capture fights ladder entry 0 (MARDUK/1 on stage 0) of a fresh
  arcade-shaped ladder (stage 0 in slot 0's candidates, stage 11 last), so it is inferred to use the arcade
  builder.
- Mode 0xC.
- The ending movie byte (`gp−0x52EF`) and the movie table's row layout.
- Progress bits: which win unlocks which file.
