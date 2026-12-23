# The fight frame spine (J4, job 9)

The per-frame order of the fight: the sub-mode 13 handler and the four phases of the fight update, each a
fixed sequence of subsystem calls. Facts read from the raw disassembly and verified by the whole-frame
diff test `fight_frame_spine` (`tools/diffharness/diff_frame.cpp`). Ported: `core/fight/frame.cpp`, where
every callee is a hook (`FrameHooks`), so the spine runs with ports or originals underneath.

Context: `main_loop.md` (mode 4, sub-mode table `0x30D320`, sub 13 = live fight). Fighters `P0 = u32@0x2A9420`
and `P1 = u32@0x2A9424`. The game-flow context `C = 0x2A8BF8`, whose first word is the round phase.
The round object is `R = 0x2DFBB8`, and `u32 R+4` is its current state record. "Closing" means
`R+4 ∈ {R+0x8C, R+0xCC}` (inferred: the end-of-round records). Arguments not listed are none.

## 1. Sub-mode 13, `fn @ 0x1DFE80(C)` (verified)

1. `s = fight_frame()` (§2).
2. When `s < 0x1D`, return 0.
3. Otherwise, by `u32 C+0` (table `0x30D2A0`, 11 entries), call the round-end handler with `C`:
   0 → `0x1E8B08`, 2 → `0x1E95D8`, 3 → `0x1E8E80`, 4 → `0x1E91B0`, 5 → `0x1E8C38`, 6 → `0x1E99E8`,
   7 → `0x1E8DE8`, 8 → `0x1E8D70`, 9 → `0x1E9808`. Entries 1 and 10 instead request sub-mode 0x14
   (`0x197A18(0x14)`). Values ≥ 11 do nothing.
4. Return 0.

## 2. One frame, `fn @ 0x19AA48()` (verified)

`play = head()` (§3), `movement(play)` (§4), `0x216BB8()` (through the one-call wrapper `0x19A790`),
`hits(play)` (§5). It returns `s16(0x1BB590())`, the game-flow state.

## 3. Head, `fn @ 0x19A3E8()` (verified)

1. `0x1A9100()`.
2. `o = u32 (u32 R+4)+0x20`, stored at `0x35607C`.
3. `play = (0x1A8F70(o) == 0)`.
4. `0x197A58(play)` (ported: `flow_set_play`, diff test `flow_set_play`), `0x222420(P0, P1)`
   (whose callee `0x2251D8` stores an f32 to `0x2CC7AC`, ported: `flow_set_f_2cc7ac`, diff test
   `flow_set_f_2cc7ac`; meaning unknown), `0x1BE1D0()`.
5. Return `play`.

## 4. Movement phase, `fn @ 0x19A460(play)` (verified)

`(a, b) = (P0, P1)` when `u8 P0+0x19D = 0` (P0 is human), else `(P1, P0)`. "Pair tail" =
`0x216928(P0, P1)`, `0x2164F0(a, b)`, `0x2164F0(b, a)`.

1. When `u32 C+0 = 7`: `0x1AE4A0()`, `0x20DE20()`.
2. **play = 0:** `0x2602C0(a)` when `0x25C028()` (demo) ≠ 0; pair tail; `0x1C2BD0()`; `0x198130(0)` when
   closing. Done. (One callee of `0x198130`, `0x26AC88`, clears the word `0x2E0750`; ported:
   `flow_clear_2e0750`, diff test `flow_clear_2e0750`; its sibling getter `0x26AC98` is ported:
   `flow_get_2e0750`, diff test `flow_get_2e0750`; meaning unknown.)
3. **Closing:** `0x2693F0(P0, P1)`; `0x1A6990()` when `u32 (u32 R+4)+0x20 ≠ 0`; `0x198130(0)`; `0x2433C0()`;
   pair tail. Done.
4. Otherwise: the phase tick counter `u32@0x35601C` is incremented unless it is `0xFFFFFFFF`. Then:
   - demo (`0x25C028() ≠ 0`): `0x2602C0(a)`, `0x1B4198()`;
   - else, when `u32 C+0 = 0xA`: with `n` = the counter (after the increment), `k = u8 C+0x1E` and
     `alt = 0x197CC0() ≠ 0`, a fade request fires when `(k = 0 and n = (alt ? 0x5A6 : 0x6C9))` or
     `(k = 1 and n = (alt ? 0x718 : 0x884))`. The request is `0x250C78(0xB, 0, 0, 0)` when `0x1DFFF0(P0) ≠ 0`,
     else `0x250C78(0xB, 0xFF, 0xFF, 0xFF)`.

   Then, always: `0x269248(P0, P1)`, `0x19C1B0()`, pair tail, `0x2165A8()`, `0x1B4B40()`, `0x1A6990()`
   (pickup), `0x1A5720()`, `0x1C2B08(0)`, `0x1A4CE8()`, `0x1B0C00()` (per-fighter movement, juggle air
   step, `juggle_walls.md` §6), `0x1BFB28()`, `0x197EE0(u32@0x357784)`, `0x220D00()`.

**The round message `0x269248(P0, P1)`.** When `R+4 = R+0x60`, it builds a message in its stack frame:
- u16 4 at +0, u16 0x10 at +2, u32 0x30 at +4;
- one 0x14-byte record per fighter at `+8 + 0x14·(s16 F+0x3C)`, filled by `0x26A8C8`, which leaves the
  record's bytes +6..7 and +0x12..0x13 unwritten.

It passes the message to the round object's handler `u32 R+0x1C`. The unwritten bytes carry whatever the
original's stack held (verified: the first spine run differed only there, at `0x73794C`). T4R zeroes them.
The diff test zeroes that buffer in both runs.

### 4.1 Records with unwritten bytes (verified by trace)

Some routines build a record in their own stack frame, write only some of its bytes, and hand the whole
record on, sometimes into RAM. The unwritten bytes then carry whatever the original's stack held: values
left there by earlier calls. A native port cannot reproduce them and does not try. **T4R writes zero in
those bytes**, and they are unspecified.

The whole-frame test zeroes each routine's frame on entry, in both runs; the frame size is read from the
routine's prologue. The routines:

- **The round message** `0x269248` (above): bytes +6..7 and +0x12..0x13 of each fighter record.
- **The effect requests:** `0x23C178(kind, rec)` and `0x23BFF8`/`0x23F100` pass `rec` to `0x269180`, and
  from there `0x269AC8` copies 0x20 bytes of it into the round object's event log (entries of 0x28 bytes
  from `0x2DFD78`).
  - `rec` holds three ints at +0/+4/+8, three s16 at +0x10/+0x12/+0x14, and a float at +0x18 (read for
    some kinds).
  - Builders that fill only those fields leave +0xC..0xF, +0x16..0x17 and +0x1C..0x1F unwritten. Seen at
    `0x1C27E8` (+0x10..0x14 zeroed, +0xC and +0x16 not) and on the path `0x1C1240` → `0x241AD8`.
  - The routines covered are all the callers of `0x23C178` and `0x269180`: `0x1A4510`, `0x1A5DA8`,
    `0x1C1240`, `0x1C27E8`, `0x20CEA8`, `0x238AA0`, `0x240650`, `0x240F30`, `0x241278`, `0x241448`,
    `0x241640`, `0x241938`, `0x241AD8`, `0x241CA8`, `0x242040`, `0x25BD38`, `0x261460`, `0x269CE8`,
    `0x23BFF8`, `0x23F100`.
- **The move requests** `0x24E268(idx, src0, src1, val)` (frame.h `flow_request_24de80`): it builds a
  0xA0-byte request record on its stack, fills +0..+0x73 and copies all 0xA0 bytes into a node taken off the
  free list, so +0x74..+0x9F are unwritten. Seen at hit contact: `practice_mode` with right held for frames
  0–35 and square for 36–39 (`T4R_FRAME_PAD="2000@0-35;80@36-39"`), frame 46, `0x10FDD88` (original
  `0xC3AB0000`), through `0x1A6CA0` → `0x1A5DA8` → `0x1A4510` → `0x1AC100` → `0x24E268`.
- **`0x269180` itself:** when the round object's state record is `R+0x60`, it also logs a message of its own
  (u16 6, u16 4, u32 0xFC, u32 0), whose bytes +0xC..0xF are unwritten.

The traces that found them (`mid_fight2` image, with the pickup port swapped in, §6):
- frame 75: `0x2DFDA0`, through `0x1C2B08` → `0x1C27E8` → `0x1C1240` → `0x241AD8` → `0x23C178`;
- frame 133: `0x73F9D8`/`0x73F9E8`, through `0x1A6CA0` → `0x1A5DA8` → `0x1A4510` → `0x23C178` → `0x269180`.

Whether the game reads those bytes back is unknown. The event log may feed the replay.

### 4.2 The phase-7 end-pose setup `fn @ 0x1AE4A0()` (verified)

Runs in the movement phase when `u32 C+0 = 7` (game mode 7, meaning unknown), before `0x20DE20`.
`(a, b) = (P0, P1)`, swapped when `u8 P0+0x19D ≠ 0` (the §4 convention). Ported: `core/fight/frame.cpp`,
diff test `flow_phase7_end_pose`.

1. When `flow_wall_gate_2ae618_2af140()` (`0x1AD788`) ≠ 0: `u32@0x2C7A24 = u16(b+0x3E) & 1` (the setter
   `fn @ 0x20DD68`; `0x2C7A24` is the second word of the block at `0x2C7A20` that `0x20DE20` consumes),
   and `u16 b+0x40 = u16 b+0x42 = 9`.
2. Otherwise, with `id = u16 b+0x3E` (the current move): `u16 b+0x40 = u16@(0x2AEF78 + 0x63C + 2·id)`,
   `u16 b+0x42 = u16@(0x2AEF78 + 0x640 + 2·id)`.
3. When `u32@0x2AF210 = 0` it returns. Otherwise, for `f = a` then `f = b`: when `u8 f+0x278 ≠ 0` and
   `u8 f+0x27B = 0` it applies the end-pose vector tables `0x30A450`/`0x30A410` to move `u16 f+0x3E`;
   in every other case — including `u8 f+0x278 = 0`, whose branch skips the `+0x27B` test — the tables
   `0x30A420`/`0x30A400`. Then `u8 f+0x27B = 0`.

`fn @ 0x1AE420(id, table1, table2)` is the apply (its four small writers `0x207AC8`, `0x207AF0`,
`0x207AA0` and `0x207A70` are inlined in the port): copy the 12 bytes at `table2` to
`0x1B21850 + 16·id`; `u32@(0x357970 + 4·id) = 1`; then for `i = 0, 1, 2`:
`u32@(0x1B21870 + 12·id + 4i) = 1` and copy the 12 bytes at `table1 + 16i` to
`0x1B21890 + 0x30·id + 16i`.

The four tables are f32 vectors with a trailing 1.0: `0x30A400` starts (16, 16, 32), `0x30A410` starts
(32, 32, 64), `0x30A420` holds (32, 32, 64), (64, 64, 140), (140, 140, 140) and `0x30A450` holds
(140, 140, 140) three times. The blocks at `0x1B21850`/`0x1B21870`/`0x1B21890` and the flag at
`0x357970` are read on the render side (`0x207B80`, called from `0x1833D0`/`0x1839E0`; `0x207B08`
clears the flags). Per-move end-pose vectors, **inferred**.

## 5. Hit phase, `fn @ 0x19A7B0(play)` (verified)

1. **play = 0:** `0x260A20()` when demo; `0x1BA7A0()`; `0x25B330(0)`.
2. **Closing:** `0x1BA7A0()`; `0x25B330(0)`; `0x197E18()` and `0x1A67B0()` when
   `u32 (u32 R+4)+0x20 ≠ 0`; `0x2692E8()`.
3. **Otherwise**, in this order:
   1. `0x1BA7A0()`, `0x25B330(0)`.
   2. `0x260A20()` when demo; `0x1B90B8(P0, P1)` when demo (a second, separate check).
   3. `0x1A4DE0()`, `0x1C2B08(1)`, `0x1B0D68()`, `0x1B4BC8()`, `0x1AEC50()`.
   4. `0x1A57E0()` when `0x216830() ≠ 0`.
   5. `0x242040()`, `0x1A6B90()`, `0x1A6DC0()`, `0x1B0DF0()`, `0x1A61F8()`, `0x1A6C18()`, `0x1A6CA0()`,
      `0x197E18()`, `0x1A67B0()`.
   6. `u32@0x356070 = u32@0x35606C`, then `0x226338()`.
   7. `0x2259D0(P0, P1, 0)` when `0x215E60(0x40, 0) ≠ 0`.
   8. `0x2259D0(P1, P0, 0)` when `0x215E60(0x40, 1) ≠ 0`.
   9. `0x226370(P0, P1)`.
4. Then:
   - for play = 0, `0x1A9B60(P0)` when `u8@0x2A8C08 = 0`;
   - otherwise (closing and the normal path alike), `0x1A9ED0(P0)` when `u8@0x2A8C08 = 0`.
5. Always: `0x247ED8(P0, P1)`, then `u32@0x357784 = 0`.

## 6. Verification

`fight_frame_spine` runs, frame after frame, from a mid-fight EE RAM image (the user's save state, named
by `T4R_FIGHT_STATE`; skipped without it):
- the original `0x1DFE80(C)`;
- then the same frame through the port's spine, with every hook calling the original in the interpreter.

It requires the whole RAM below the stack to match, and each frame starts from the original's result.

For the comparison to be fair, every hooked call starts at the stack depth the original uses (the frames:
`0x1DFE80` 0x20, `0x19AA48` 0x20, `0x19A3E8` 0x40, `0x19A460` 0x80, `0x19A790` 0x10, `0x19A7B0` 0x50).
Some subsystems store stack addresses in RAM (seen at `0x8A2E44`).

The GS, rumble, printf and CD calls are stubbed as in the whole-frame recipe (`docs/dev/DIFF_HARNESS.md`).

**Result (verified 2026-12-05):** 0 differing words over 5000 frames from each of the two mid-fight
images, and over 400 frames from `build/air_mem.bin` (mid-fight plus a launch). The runs reach the round
end: the handler `0x1E8B08` (entry 0) runs on 1826 and 3427 of the frames. `C+0` stays 0, since the
sub-mode change happens in the main loop, which the test does not run.

The runs never take the paths play = 0, closing, demo, the round fade, or the round-end entries other
than 0. Those are verified by reading only.

```sh
docker/dev.sh sh -c 'T4R_FIGHT_STATE=/work/build/mid_fight_mem.bin T4R_FIGHT_FRAMES=5000 \
  ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" fight_frame_spine'
```

### 6.1 Ports swapped into the whole frame (verified 2026-12-06)

The port run can replace originals with ports, so each port is checked in real fight context:

- **Spine-level swaps** (`T4R_FRAME_SWAPS`, default all): `0x25C028` demo, `0x215E60` demo bit, `0x1A6990`
  pickup (with the whole ported move-setup chain), `0x1A67B0` transition phase (requirement evaluator and
  effects ported) and `0x1BE1D0` round tick.
  - Each port's own outside calls run the originals, nested at the original's depth (frames read from
    the prologues).
  - The effect port's 16 outside calls (sound, sparks, spawns, camera, the scene transform `0x255B38`, …)
    are wired to the originals. Its defaults are no-ops, and the no-op transform loses scene state (seen
    at frame 2943 of `mid_fight2`).
- **Leaf ports** (`T4R_FRAME_LEAVES`, default all) are installed through the interpreter's HLE wherever
  the original is called inside the port run:
  - stage queries; the body steps (bone step, IK, layer clamp, wall segment, wall push application);
    facing; hitbox build; keyframe scale; fighter list;
  - the move-record indirection; the tracking leaves; round leaves; sinf/cosf/atan2f; fptoui.
  - the broad phase `0x1952B0` and the per-frame movement `0x1AF168` (juggle_walls.md §5.6, §6). The
    movement's own outside calls run the originals nested from the HLE stub (`Ee::call_nested`) at
    the original's depth.
  - the body against the stage `0x187808` (juggle_walls.md §7), given the original's stack frame; its
    motion sample `0x253E28` and asinf's error path run as the originals, nested.
  - the AI core `0x1C3E60` (ai.md): the whole per-frame decision for one CPU fighter, twice a frame
    in the attract demo. Its data-driven function-pointer calls (the prob/cancel slots at
    `AI+0xAC/0xB0/0xB4`) run the originals, nested below the ported handler chain at
    `entry_sp - 0x150`; the scratch buffer the core passes is the caller's stack. `T4R_AI_DIFF=1`
    runs original and port per call and prints the first differing words of each single call.

  Run counts in 5000 frames: up to 2.1 M calls per leaf (`0x25C028`), 1.5 M sinf, 1 M atan2f, 210 000 facing
  updates.

The test caught two harness errors while this was set up:
- the HLE mapping of `0x1A0360`, which takes the fighter, not the header;
- a stale mutant object in the private build.

A planted early return in the pickup, transition, round tick or facing port fails every frame.

**Result:** with everything swapped in, 0 differing words over 5000 frames on each of the three images.
With the AI core leaf in, 0 differing words over 300 frames on each of the nine fight captures, and
(verified 2026-12-07, after the `ai_queue_fill_2` bit-23 fix in ai.md "Second queue fill", which a 5000-frame
`mid_fight2` run caught) 0 differing words over 5000 frames on each of the two mid-fight images and
over 400 on the juggle image. A planted `+1` in the AI core's tick fails every attract frame.
`T4R_FRAME_SWAPS=none T4R_FRAME_LEAVES=0` runs the bare spine.

### 6.2 Round-transition, KO, replay and attract captures (verified 2026-12-06)

Nine more save states from Angelo (three human-vs-CPU matches, game mode `u32 C+0 = 0`, plus the
attract fight, `C+0 = 1` with both fighters CPU). Their EE RAM is extracted with `tools/pcsx2_state/p2s.py
raw <state> eeMemory.bin build/cap/<name>_mem.bin`. Each runs 3000 frames with every port swapped in:
0 differing words on all nine.

| Capture | Paths reached in 3000 frames (beyond the mid-fight ones) |
| --- | --- |
| round 1 / round 2 intro | the round intro `0x1BC888` ("ROUND n", "FIGHT!" text draws) |
| KO (round 1, match end), time-out | the round end, handler `0x1E8B08` on ~2750 frames |
| replay | **closing** (`0x2693F0`, `0x2692E8` every frame) |
| "you win" screen | the round end, one fighter's hit-phase call only |
| attract fight | `0x250C78` once (fade request); the round never ends in 3000 frames |

The round-intro captures caught a harness error (not a port error): the hook for the round tick's outside
calls passed `$f12` (the 7th argument of `0x1EFD20` and `0x251848`) as an integer, and the intro's text
buffer placeholder `kRoundStackBuffer` as a raw address. The hook now passes `$f12` as a float and maps
the placeholder to the intro's own `sp` (0x1BE1D0's frame 0x30 + 0x1BC888's frame 0x70), running those
calls below it.

Still not reached: play = 0, the demo-playback path (`0x25C028`, game mode 9 with `u32@0x357D38 = 4`; the
attract fight is mode 1, not 9), and the round-end entries other than 0 (keyed by the game mode `C+0`;
every match was mode 0). The sub-mode loader capture (`loading_screen_before_match_match2`, sub-mode 7)
is outside this test's scope.

## 7. Unknown / to do

- The callees' roles are mostly inferred from their names in other specs. Several are ported
  (`0x1A6990` pickup, `0x25C028` demo, `0x1BB590`, …); the rest are the remaining J4 work.
- Each new port joins §6.1's lists (a spine swap or a leaf) so it is checked in real fight context.
- Paths not reached from the twelve images (§6.2): play = 0, the demo-playback path (game mode 9), and the
  round-end entries other than 0 (other game modes). Which menu mode sets which `C+0` value is unknown
  beyond 0 (the human-vs-CPU matches) and 1 (the attract fight).
- Whether the game reads back the unwritten record bytes of §4.1 (the round object's event log) is unknown.
