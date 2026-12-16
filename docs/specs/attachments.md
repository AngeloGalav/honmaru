# The movement phase's fighter step and attachment triggers (J8.1)

Two routines of the movement phase `0x19A460` (`frame_spine.md`). All facts were read from the raw
disassembly, with delay slots and branch targets checked. **Verified** means read at the addresses given
and confirmed by the differential tests in §3.

## 1. Per-fighter step — `fn @ 0x1B0C00()` (verified)

1. `n = fighter_count()` (`0x1B9DF8`), `r = fighter_at(0)` (`0x1B9E08`).
2. `fn @ 0x1B20B0()` (`flow_tick_lorenz_records`), then `attachment_triggers()` (§2).
3. `fighter_movement(P0)`, `fighter_movement(P1)` (`0x1AF168`, juggle_walls.md §6), then
   `fighter_movement(r + 0xF20·i)` for `i = 0 .. n−1`.

So `0x1AF168` (active-hitbox count, guard mask, air movement) only runs through this routine in the
movement phase. A frame that skips `0x1B0C00` loses the fighters' hitboxes. **Verified**: with
`T4R_FRAME_STUB=1B0C00`, the walk-in punch of contact.md §5 does not connect.

## 2. Attachment triggers — `fn @ 0x1B94E8()` (verified)

Each of P0 and P1 holds four **attachment entries** of 0xC bytes at `F+0x110`:

| Offset | Type | Meaning |
|---|---|---|
| +0x0 | u16 | the facing the trigger wants (0x10000 per turn, see below) |
| +0x2 | s16 | value handed to the object (stored at its transform +0x10, and passed to `0x19AFA8`) |
| +0x4 | u32 | the object (its `+0x6C` points at a transform record) |
| +0x8 | u32 | the move record that arms the entry; 0 = free |

Constants: `TWO_PI = f@0x355030`, `PI = f@0x355034`, `NEG_PI = f@0x355038`, `SCALE = f@0x35503C`
(65535.0).

1. `u32@0x3560D4 = 1` (the "sound not played yet" flag).
2. For `F` = P0, then P1, for each entry `E` (`k = 0 .. 3`, `E = F + 0x110 + 0xC·k`):
   1. Skip the entry when `E+8 == 0`, when `u8 (F+0xC0)+0x30 == 0`, when `(s16) F+0x94 != u8 (F+0xC0)+0x30`,
      or when `F+0xC0 != E+8`. In other words, it fires on the trigger frame (`+0x30`) of the armed record.
   2. Wrap the yaw `y = F+0x20` into `[0, 2π)` with PS2 single-precision arithmetic: when `PI < y`,
      `y' = y − TWO_PI`; else when `y < NEG_PI`, `y' = y + TWO_PI`; else `y' = y`. Then, when `y' < 0`,
      `y' = y' + TWO_PI`.
   3. `a = to_int((y' · SCALE) / TWO_PI)` (truncating). `delta = (s16)(a − 0x8000 − u16 E+0)`; when negative,
      `delta = ~delta`. Then `delta & 0xFFFF`.
   4. When `delta < 0x2390` (the fighter faces within about 50° of the wanted direction):
      1. `T = u32 obj+0x6C` with `obj = E+4`: `T+0x10 = (s32)(s16) E+2`, then the quad `T+0 = {0, F+0x20, 0, 1.0}`
         (built at `sp+0x30`, copied to `sp+0x20`, then stored).
      2. When `u32@0x3560D4 != 0`: `fn @ 0x226BE8(F, 1, 0x700D)` (a sound request), then `u32@0x3560D4 = 0`.
         So at most one sound plays per frame.
      3. `fn @ 0x19AFA8(obj, (s16) E+2)`.
   5. `E+8 = 0`, whether or not step 4 fired: the entry is disarmed on its trigger frame.

What the attached objects are is **unknown** (items or stage props are likely).

## 3. Verification

Diff tests `fighter_step` (0x1B0C00) and `attachment_triggers` (0x1B94E8) in
`tools/diffharness/diff_contact.cpp`, on the user's save states with the entries randomised (the
attached objects are zeroed scratch records with a transform pointer). Unported callees run as the
originals, nested. Deliberately broken ports caught: the facing threshold, the roster loop. The final
`y' < 0` wrap cannot be told apart by a test: adding 2π moves the 16-bit angle by 65535, which is −1
modulo 0x10000, so the result changes only at the threshold.
