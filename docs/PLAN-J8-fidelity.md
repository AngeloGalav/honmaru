# J8 — Fidelity: look and move like the original

Written 2026-12-09, after Angelo: "it doesn't look at all like the original game ... it's everything, the
effects, the position of the things. It looks like a fangame rather than a port."

Decisions D15–D18 (plan §7) were accepted by Angelo on 2026-12-09: J8 numbering, new captures, the
proposed tolerances (3 px, 12/255 region mean, 1e-3 per bone), and porting the fighter init.

Convention as in `PLAN-2026-12-02.md`: **verified** = measured here (command given), **inferred**, **unknown**.
This plan claims nothing works; each job closes only on its criterion.

## 1. Why the build looks like a fangame (verified 2026-12-09)

The engine reached J6/J7 by building every screen to be *functional*. Where the original's presentation was
not decoded, the code filled the gap with something of its own and marked it "layout ours" or "stand-in".
Those gaps add up to the fangame look. Side-by-side against the `Screenshot.png` stored in every `.p2s`
in `saves/`:

| Area | What the build does | What the original does | Source |
|---|---|---|---|
| Title | sky stretched, logo, two printer-text `PRESS START` | sprite-bank pictures (record 103, undecoded) | menus.md §1 |
| Main menu | 8×8-style text list over record 118 | pictures + `2DL` layouts, sprite ids 100+i… | menus.md §2, §6 |
| Character select | flat grid, invented positions | 3D-angled panels, sky backdrop, `CHOOSE YOUR FIGHTER` banner, 1P cursor, countdown | `character_select` capture |
| VS / loading screen | none | `Get Ready for the Next Battle`, face pair, `VS` logo | `main_menu` capture (it shows this screen) |
| Fighters | one static pose; never move | animated stance, moves, reactions | HANDOFF 2026-12-09 |
| Fighter look | flat view-facing light, no shadow in the app, missing textures (Kazuya's dragon print), hard hair edges | VU1 lighting, soft shadows, full textures, blended hair | character_render.md, j5_fight_frame.md §4 |
| Stage | beach only has real camera; other stages an overview of the bounds; no sea/sky textures | per-stage director shots; per-frame water/sky textures; UV scroll | camera.md §6, water.md |
| Fight presentation | announcements over a still frame; no intro, no KO camera/slow-down | intro cinematic, round-start shot, KO replay | transitions.md |
| Effects | none | hit sparks, motion blur, flashes | unknown (not researched) |
| Sound | none in the app | music, voices, SFX | sound.md (decode done, not mixed) |

Fixed on 2026-12-09 (commits `4d2ec9f`, `faf8d04`): TIM2 CSM1 CLUT order, per-pixel textures with alpha test
and fog in the fight renderer, the beach's round-start camera and fighter placement.

## 2. Method

Same research loop as J4 (find → spec → implement → verify), with one rule added for this milestone:

> **No invented presentation.** Every element on screen (picture, position, colour, timing, camera) cites the
> record, table or routine it comes from. Where that is unknown, the element is listed in
> `KNOWN_DIFFERENCES.md` as missing, not approximated silently.

Verification is visual and numeric, against the captures:

- **Reference frames:** the `Screenshot.png` of every `.p2s` in `saves/` (extracted to `build/ref/`, never
  committed). Each capture's EE RAM also gives the exact state behind the frame: camera slots, fighter
  matrices, bone palettes (character_render.md §2.1), mode/sub-state, timers.
- **Same-state rendering:** the engine renders *the capture's* moment, not a lookalike. Camera, fighters,
  pose and screen state come from the capture's RAM (`--from-state <p2s>`, J8.0).
- **Score:** a comparison tool reports per-feature positions (px) and colour error (/255) per region,
  plus a side-by-side PNG. Tolerances (D17): positions within 3 px, region colour mean error within 12/255 at 640×448,
  per-bone matrices within 1e-3.

## 3. Jobs

Ordered by what moves the look most per unit of work, with dependencies. J8.1 and J8.5 can run in parallel
after J8.0.

### J8.0 — Reference harness (small, first)

- `tools/refframes`: extract every capture's screenshot, mode/sub-state and key RAM (camera slots, fighter
  bases and matrices, stage record) into `build/ref/<capture>/`.
- `t4r --from-state <p2s>` for the fight screen: stage, fighters, camera, pose (bone palettes) from the
  capture, so a frame can be compared like for like.
- `tools/framecmp`: side-by-side + diff heatmap + per-region error.
- Inventory: which capture covers which screen/stage; list the missing ones (D16).

**Criterion:** every fight capture renders side by side with a score; the inventory is in this doc.
**Met 2026-12-09** (§6).

### J8.1 — Fighters move (the biggest single gap)

1. **Motion over time.** Playing the stance entries flips both fighters within ~40 frames (verified
   2026-12-09). Compare our decoded bone rotations frame by frame with the original's: run the original
   motion decoder (`0x1856B8`, skeleton.md §5.5) in the interpreter over frames 0..N of the same entry
   and diff. Fix the decode, the channel→bone map or the stance map (motion_entries.md §4), whichever
   is wrong.
2. **Pose from the capture.** With `--from-state`, the skinned fighters must match the capture's bone
   palette (EE RAM, rig +0x190) — numeric, per bone.
3. **Live fighters.** The J4 blocker: the live engine stubs the fighter tick's callees, so nothing moves
   (HANDOFF 2026-12-09). Wire the ported, diff-tested fight spine to real fighter objects initialised as
   the original does, so motion selection, input and AI drive the poses each frame. (Scope and approach:
   D18.)
4. Win/entrance/KO poses (motion_entries.md §5).

**Criterion:** (2) bone matrices within 1e-3 of the capture on every fight capture; (1) a stance loop
renders 600 frames without a flip and matches the interpreter's decode; (3) pad input makes P1 walk,
attack and connect in a headless scripted run; KO capture poses reproduce.

### J8.2 — Fighters look right

- Missing textures: find where the dragon print and the other absent textures live (second texture bank,
  the kind-0x19 character path, chrtk4.md §Texture binding), and the wrong-CLUT cases (King's tail).
- VU1 character lighting instead of the view-facing stand-in (character_render.md, the 0x58D/0x654
  programs).
- Ground shadows in the engine screen (fightshot has the approximation; j5_fight_frame.md §5b).
- Alpha: soft hair/fur edges (TEST_1 FB_ONLY + ALPHA_1 blend, not a hard discard).

**Criterion:** with `--from-state`, fighter regions within the D17 colour tolerance on `ko_match1`,
`round2_transition_match1` and one city capture; every fighter texture of the 22 characters non-black.

### J8.3 — Stages look right

- Per-frame textures: sea, wet sand, sky (water.md §4/§7), UV scroll (`fn 0x00181108`), layer order with
  the game's ZTST GEQUAL, per-batch ALPHA.
- Background strips textured (today they keep vertex colour because their disc-window textures are
  wrong).
- FOGCOL and the light rig per stage from the stage data, not the beach constants.
- Per-stage cameras: the director's shot tables (camera.md §6) replace the bounds overview; check the
  stage-number → record mapping (the boot flow's stage 2 renders as fragments, `build/boot_fight.png`).

**Criterion:** every stage renders its round-start shot; beach and city within tolerance of their
captures; no stage shows fragments or the overview camera.

### J8.4 — Fight presentation

- Round intro cinematic and round-start shot (transitions.md), KO slow-down and replay camera.
- HUD exactness: bar slant, damage trail, pip flash (hud.md open items), the top line's ladder stage
  number (today the stage id: `STAGE 5` on the beach where the capture shows `STAGE 1`), `CREDIT`.
- Announcer text (ROUND / READY? / FIGHT / K.O.) checked against the transition and KO captures.

**Criterion:** the transition, KO, timeout and you-win captures reproduce side by side within tolerance.

### J8.5 — Front end from the game's own data

1. Decode the screen sprite bank (record 103) and the `2DL` picture binding (menus.md §6: which picture a
   sprite id draws).
2. Spec each screen's draw routine, then port it: title (`fn 0x001E1208`), main menu (`fn 0x001E0AA0`),
   select (`fn 0x001E4A68` / `0x001E4680`), VS/loading, options, results/you-win.
3. Replace the 8×8 stand-in font everywhere with the game's text printer (text.md).

**Criterion:** `character_select`, `main_menu` (VS screen), `options_menu` and the loading screen reproduce
side by side within tolerance; title and real main menu need references (D16).

### J8.6 — Effects

Research first (nothing is known): hit sparks/particles, motion blur (GS feedback), screen flashes, guard
effects. Find the emitters from the hit path in the ported spine, the VU programs that draw them, and their
textures.

**Criterion:** a spec per effect; the KO capture's effects reproduce.

### J8.7 — Sound in the app

Mix what J5 decoded: stage music streams, announcer, hit/guard SFX, menu sounds, driven by the same calls
the original makes (sound.md).

**Criterion:** a headless fight run writes a WAV whose music and SFX timing follows the scripted events.

## 4. Order and exit

J8.0 → (J8.1 ∥ J8.5) → J8.2 → J8.3 → J8.4 → J8.6, with J8.7 anywhere after J8.1.3.

**J8 exit:** every capture in `saves/` reproduces side by side within the D17 tolerances, every residual
difference is in `KNOWN_DIFFERENCES.md` with its cause, and no screen element remains "layout ours".

## 5. Risks

- **J8.1.3 is the largest item** — it is the deferred J4 live wiring, and the most likely to slip.
- **Unresearched areas** (effects, sprite bank 103, record 105/106's unknown format) may hide more formats.
- **Missing references:** with no capture of the title or the real main menu, those screens can only be
  checked by reading the code (D16).

## 6. J8.0 results (verified 2026-12-09)

Tools: `tools/refframes/refframes.py` (export + `--inventory`), `t4r --from-state <dir>`,
`tools/refframes/framecmp.py`, `tools/refframes/run_all.sh`. Commands:

```sh
docker/dev.sh python3 -I tools/refframes/refframes.py build/ref saves/fights/* saves/old/* saves/main_menu \
    saves/character_select saves/options_menu saves/story_battle saves/practice_mode saves/survival \
    saves/team_battle saves/timeattack_fight saves/tekken_force saves/story_intro_law
docker/dev.sh sh tools/refframes/run_all.sh          # build/j8/<capture>_side.png + .txt
```

`--from-state` takes the stage, both fighter files, camera slot 0 (C/T through the view builder; checked
equal to the stored slot matrix to 1e-3 on three captures, and both fighters project to the same pixels),
the fighters' pose (S_k = B_k^-1 W_k from the rig, as t4r_fightshot) and the HUD values from the capture.
Verified: on `round2_transition_match1` both stances match the screenshot's silhouettes.

### 6.1 Capture inventory

| Capture | Mode (cur/pend/prev) | Sub | Kind | Files | Stage | Timer s |
|---|---|---|---|---|---|---|
| `attract_demo` | 4/14/1 | 13/31/9 | 1 | 56, 29 | 3 | 40 |
| `ko_final_round_match2` | 4/14/6 | 13/31/12 | 0 ARCADE | 56, 68 | 4 | 46 |
| `ko_match1` | 4/14/6 | 13/31/12 | 0 ARCADE | 56, 13 | 5 | 47 |
| `ko_round1_match2` | 4/14/6 | 13/31/9 | 0 ARCADE | 56, 68 | 4 | 47 |
| `loading_screen_before_match_match2` | 4/14/6 | 7/31/6 | 0 ARCADE | 56, 68 | 4 | 47 |
| `replay_match1` | 4/14/6 | 13/31/12 | 0 ARCADE | 56, 13 | 5 | 47 |
| `round1_transition_match1` | 4/14/6 | 13/31/9 | 0 ARCADE | 56, 13 | 5 | 60 |
| `round2_transition_match1` | 4/14/6 | 13/31/12 | 0 ARCADE | 56, 13 | 5 | 60 |
| `timeout_match3` | 4/14/6 | 13/31/9 | 0 ARCADE | 56, 68 | 2 | 0 |
| `you_win_screen_match1` | 4/14/6 | 13/31/12 | 0 ARCADE | 56, 13 | 5 | 47 |
| `main_menu` (replaced 2026-12-09: the mode menu) | 2/14/5 | 7/31/4 | 0 | 0, 0 | 0 | 0 |
| `character_select` | 6/14/2 | 2/31/1 | 0 ARCADE | 0, 0 | 0 | 0 |
| `options_menu` | 3/14/2 | 2/31/1 | 6 | 57, 4 | 5 | 57 |
| `story_battle` | 4/14/6 | 13/31/9 | 2 STORY | 57, 29 | 0 | 60 |
| `practice_mode` | 4/14/6 | 13/31/9 | 7 PRACTICE | 57, 5 | 0 | 99 |
| `survival` | 4/14/6 | 13/31/9 | 6 SURVIVAL | 57, 4 | 5 | 59 |
| `team_battle` | 4/14/7 | 13/31/9 | 4 TEAM | 57, 56 | 1 | 59 |
| `timeattack_fight` | 4/14/6 | 13/31/9 | 5 | 57, 69 | 0 | 58 |
| `tekken_force` | 4/14/6 | 13/31/9 | 9 | 57, 73 | 12 | 57 |
| `story_intro_law` | 4/14/6 | 28/31/27 | 2 STORY | 5, 68 | 0 | 57 |
| `old/mid_fight` | 4/14/6 | 13/31/9 | 0 ARCADE | 57, 13 | 5 | 43 |
| `old/mid_fight2` | 4/14/6 | 13/31/9 | 0 ARCADE | 4, 16 | 0 | 48 |

What the screenshots already cover (checked by eye 2026-12-09): fights on stages 0, 1, 2, 3, 4, 5 and 12,
round-start (`round1/2_transition`), KO with its hit spark (`ko_round1_match2`), time-up, YOU WIN
(`you_win_screen_match1`), the VS / "Get Ready for the Next Battle" screen
(`loading_screen_before_match_match2`), the mode menu (`main_menu`), the options menu, character select, a story intro and an attract
demo. **Not covered:** the title screen and stages 6 LABORATORY, 7 PARKING AREA, 8 UNDERGROUND, 11 HON-MARU
(requested from Angelo with idle-stance and mid-move states for J8.1, 2026-12-09).

The mode menu capture (mode 2 from 5, verified) shows: a `MODE SELECT` header bar with the logo, rows
with coloured markers, `ARCADE / TIME ATTACK` as one row with a submenu arrow, VS BATTLE greyed, no
THEATER row, a preview picture with the mode name, and a description box. The engine's menu has none of
this (J8.5).

### 6.2 Baseline scores (mean absolute error /255; D17 tolerance 12)

| Capture | whole | HUD band | P0 | P1 |
|---|---|---|---|---|
| `attract_demo` | 53.9 | 75.1 | 44.4 | 53.0 |
| `ko_final_round_match2` | 55.8 | 87.2 | 57.2 | 57.0 |
| `ko_match1` | 55.0 | 69.6 | 51.3 | 57.3 |
| `ko_round1_match2` | 59.6 | 95.5 | 60.9 | 45.0 |
| `loading_screen_before_match_match2` | 71.0 | 85.0 | 72.3 | 71.0 |
| `practice_mode` | 43.5 | 71.8 | 30.1 | 42.6 |
| `replay_match1` | 49.7 | 83.9 | 46.0 | 50.1 |
| `round1_transition_match1` | 42.7 | 80.9 | 42.0 | 47.4 |
| `round2_transition_match1` | 52.7 | 82.0 | 44.0 | 50.2 |
| `story_battle` | 56.0 | 81.2 | 42.7 | 50.0 |
| `story_intro_law` | 75.5 | 92.5 | – | 75.5 |
| `survival` | 40.5 | 73.4 | 36.9 | 36.6 |
| `team_battle` | 55.4 | 63.8 | 56.7 | 51.1 |
| `tekken_force` | 49.2 | 66.2 | 40.3 | 40.2 |
| `timeattack_fight` | 49.2 | 73.2 | 43.7 | 44.6 |
| `timeout_match3` | 49.4 | 71.4 | 43.7 | 43.2 |
| `you_win_screen_match1` | 46.1 | 76.7 | 38.0 | 29.8 |
| `old/mid_fight` | 45.5 | 67.7 | 45.9 | 49.1 |
| `old/mid_fight2` | 42.5 | 75.3 | 34.7 | 37.9 |

What the side-by-sides show (inspected: `round2_transition_match1`, `timeout_match3`, `ko_round1_match2`):

- **Geometry and pose agree**: fighters at the same pixels and in the same stance as the screenshots.
- **HUD band**: ours draws an opaque black panel behind the bars; the original shows the stage through it
  (J8.4).
- **Fighter colour**: wrong CLUTs on some costumes (Marduk's arm/shorts cyan/green instead of skin/purple),
  missing prints (Kazuya's dragon), flat light (J8.2).
- **Stage colour**: beach sand grey instead of bright, sea/sky absent; city glass railings drawn opaque;
  sky regions dark (J8.3).
- **Presentation**: the queued announcer text (`TIME UP`, `K.O.`, `ROUND 2 READY?`) and `CREDIT 0` /
  `INSERT COIN` are not drawn; the top line shows the stage id where the game shows the ladder stage
  (J8.4). The capture's text queue (`0x01CD07A0`, t4flow.py state) can feed `--from-state` there.
- Not measured yet: the per-feature pixel positions D17 asks for (the region scores are colour only).
