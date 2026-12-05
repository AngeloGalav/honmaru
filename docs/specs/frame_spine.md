# The fight frame spine (J4, job 9)

The per-frame order of the fight: the sub-mode 13 handler and the four phases of the fight update, each a
fixed sequence of subsystem calls. Facts read from the raw disassembly and verified by the whole-frame
diff test `fight_frame_spine` (`tools/diffharness/diff_frame.cpp`). Ported: `src/fight/frame.cpp`, where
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
4. `0x197A58(play)`, `0x222420(P0, P1)`, `0x1BE1D0()`.
5. Return `play`.

## 4. Movement phase, `fn @ 0x19A460(play)` (verified)

`(a, b) = (P0, P1)` when `u8 P0+0x19D = 0` (P0 is human), else `(P1, P0)`. "Pair tail" =
`0x216928(P0, P1)`, `0x2164F0(a, b)`, `0x2164F0(b, a)`.

1. When `u32 C+0 = 7`: `0x1AE4A0()`, `0x20DE20()`.
2. **play = 0:** `0x2602C0(a)` when `0x25C028()` (demo) ≠ 0; pair tail; `0x1C2BD0()`; `0x198130(0)` when
   closing. Done.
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

## 7. Unknown / to do

- The callees' roles are mostly inferred from their names in other specs. Several are ported
  (`0x1A6990` pickup, `0x25C028` demo, `0x1BB590`, …); the rest are the remaining J4 work.
- Swapping ported subsystems into the whole-frame test (hooks that call the port instead of the
  original) is the next step: each swap is then verified in real fight context.
