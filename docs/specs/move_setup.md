# Move setup — the remaining dedicated callees of `fn @ 0x1A25A8`

This file documents the seven dedicated callees of the move-setup step `fn @ 0x1A25A8` that the
`frame_data.md` "Move-setup leaves" section does not cover, plus one-line classifications of the
shared routines they call. Field vocabulary follows `docs/specs/frame_data.md`: `+0x4C` mode,
`+0x94` current frame, `+0xC0` move record, `+0x334` reaction record, `+0x338` reaction block,
`+0x7E`/`+0x0E` facing angle pair (u16, 1/65536 turn).

All facts verified by reading the raw disassembly at the address ranges given, 2026-12-04.
Delay slots always execute unless the branch is a `-l` (likely) form.

## fn @ 0x1A0D40(fighter, source, float t) → float — reaction yaw angle (verified, 0x1A0D40..0x1A0DE0)

Both call sites in `fn @ 0x1A25A8` pass `source = **(fighter+0x334)` (the reaction sub-record,
`0x1A30B8`/`0x1A30DC`); the first (`0x1A30B4`) passes `t = float(u16 fighter+0x318)`, the second
(`0x1A30E0`) passes `t = float(s16 fighter+0x94)` (current frame). The first call's float return
is kept in a callee-saved float for later use by the step.

1. `f20 = t` (delay slot of the `beqz` at `0x1A0D6C`, always runs). With `mode = lw fighter+0x4C`:
   mode ∉ {0, 6} → return `0.0f` (`bnez` at `0x1A0D74` → `0x1A0DC4`).
2. `fn @ 0x182820(fighter)` (speed smoothing, see Shared callees).
3. Blend `b = (t <= 0.0f) ? 0.0f : t − 1.0f` (`c.le.s` at `0x1A0D84`; the `<= 0` path sets
   `f20 = 1.0` at `0x1A0D94`, then the delay slot of the `jal` at `0x1A0DAC` subtracts 1.0).
4. `fn @ 0x184A98(source, &stack[0], fighter, b)` builds a parameter block; the function returns
   `fn @ 0x1844D8(&stack[0x20])` — the yaw angle (atan2 of a rotation matrix built from the block).

No fighter fields are written directly; everything goes through the two shared callees.

## fn @ 0x1A0DE0(fighter, source, flag, float t) — reaction position follow (verified, 0x1A0DE0..0x1A1184)

Call site `0x1A3898`: `source = **(fighter+0x334)` (reaction sub-record), `flag = u8 fighter+0x333`,
`t = float(s16 fighter+0x94) − 1.0f` (current frame minus one). Return value unused.

- mode `+0x4C` ∉ {0, 6} (`bnez` at `0x1A0E3C` → `0x1A1120`): mode < 8 → copy floats
  `+0xE00/+0xE08 → +0x00/+0x08`; mode ≥ 8 → nothing (the `beqz`/`xori` chain at `0x1A1120`).
  Same fallback as `fn @ 0x1A1350`.
- mode ∈ {0, 6}:
  1. `fn @ 0x182820(fighter)`.
  2. `fn @ 0x1847D0(source, &buf, fighter, t)` then `fn @ 0x182CC8(&buf, fighter)`: `buf` holds six
     floats (`+0x00..+0x18`); the caller copies `buf[0],buf[8],buf[0x10],buf[0x18]` to
     `buf[0x20],buf[0x28],buf[0x30],buf[0x38]` (`0x1A0E88..0x1A0EB0`). Call them `s20,s28,s30,s38`.
  3. Angle `A = float(−s16(u16 fighter+0xE)) * 9.587380e-05` (π/32768, float at `0x354BC0`,
     `0x1A0E6C..0x1A0EA0`) — the fighter's own facing in radians.
  4. With `c = cosf(A)` (`fn @ 0x297988`) and `b = sinf(A)` (`fn @ 0x297B30`) — each recomputed
     inline several times, no caching — the first-pass deltas are a 2-D rotation of two vectors:
     `f29 = s20·c + s28·b`, `f28 = s20·b − s28·c`, `f27 = (s30+s20)·c + (s38+s28)·b`,
     `f25 = (s30+s20)·b − (s38+s28)·c` (traced `0x1A0ECC..0x1A0F94`).
  5. Scratch targets: `buf+0x40 = fighter+0x00 + f29`, `buf+0x48 = fighter+0x08 + f28`
     (`0x1A0F28`, `0x1A0F34`), `buf+0x50 = fighter+0x00 + f27`, `buf+0x58 = fighter+0x08 + f25`
     (`0x1A0FA4`, `0x1A0FAC`, both delay slots — always stored).
  6. If `t == 0.0f` (`c.eq.s` at `0x1A0F9C`): `f26 = f24 = f22 = f5 = 0` and the second pass is
     skipped (`b` at `0x1A0FBC` → `0x1A10BC`). Otherwise `fn @ 0x1847D0(source, &buf, fighter,
     t − 1.0f)` + `fn @ 0x182CC8` and the same four formulas recompute `f26, f24, f22, f5` from the
     new `s20',s28',s30',s38'` (`0x1A0FC4..0x1A10B8`).
  7. Final position (`0x1A10BC..0x1A111C`), exact order of operations:
     - `flag == 0`: `fighter+0x00 = fighter+0x00 − (buf40 − fighter+0x14) + (f29 − f26)`;
       `fighter+0x08 = fighter+0x08 − (buf48 − fighter+0x1C) + (f28 − f24)`
       (mathematically `fighter+0x14 − f26`, `fighter+0x1C − f24`).
     - `flag != 0`: `fighter+0x00 = fighter+0x00 − (buf50 − fighter+0xE00) + (f27 − f22)`;
       `fighter+0x08 = fighter+0x08 − (buf58 − fighter+0xE08) + (f25 − f5)`
       (mathematically `fighter+0xE00 − f22`, `fighter+0xE08 − f5`).
     So the fighter is placed at its anchor (`+0x14/+0x1C` or `+0xE00/+0xE08`) minus the
     second-pass rotated offset; with `t == 0` the second pass is zero and the result is the anchor
     itself (up to float rounding of the add/subtract chain).

## fn @ 0x1A1188(fighter, other, flag) — snap to the opponent for a reaction (verified, 0x1A1188..0x1A1350)

Call sites `0x1A37A4/0x1A37C8/0x1A37EC`: `other` is the other fighter (`s3` of `0x1A25A8`),
`flag = (lw (reaction record)+0x28) & 0x80` — the delay slots at `0x1A37A8/0x1A37CC/0x1A37E4`
mask the flag word with `0x80` before the call runs, so the flag tested inside is bit `0x80` of
the reaction record's flag word. Return value unused.

- mode `+0x4C` ∉ {0, 6} (`bnez` at `0x1A11C0` → `0x1A1308`): mode < 8 → copy `other+0xE00/+0xE08 →
  fighter+0x00/+0x08`; mode ≥ 8 → nothing.
- mode ∈ {0, 6}, `flag != 0` (`beql` at `0x1A11C8` not taken): `fighter+0x00 = other+0x14`,
  `fighter+0x08 = other+0x1C`; return.
- mode ∈ {0, 6}, `flag == 0`:
  1. `fn @ 0x182820(fighter)`; `rec = lw fighter+0x334`, source `= lw rec+0x00` (reaction
     sub-record, delay slot `0x1A11E8`).
  2. `fn @ 0x1847D0(source, &buf, fighter, 0.0f)`; `fn @ 0x182CC8(&buf, fighter)`.
     `s20 = buf[0]`, `s28 = buf[8]`; `buf[0x30]/buf[0x38]` are set to `other+0x00/+0x08`
     (the other fighter's position, `0x1A1244/0x1A1248`).
  3. Angle `A = float(−s16(u16 other+0xE)) * π/32768` (constant at `0x354BC4`) — the **other**
     fighter's facing.
  4. `rot_x = s20·c + s28·b`, `rot_z = s20·b − s28·c` with `c = cosf(A)`, `b = sinf(A)`.
  5. Stores (`0x1A12A8..0x1A1304`, exact order):
     - `fighter+0x00 = other+0x00 − (other+0x00 + rot_x − fighter+0x14)`
     - `fighter+0x08 = other+0x08 − (other+0x08 + rot_z − fighter+0x1C)`
     - `fighter+0x2BC = 16` (s16 store, `0x1A12D8`)
     - `fighter+0x30C = (other+0x00 − fighter+0x00) * 0.0625` (float)
     - `fighter+0x310 = (other+0x08 − fighter+0x08) * 0.0625` (float)
     i.e. the fighter is placed at its anchor `+0x14/+0x1C` offset by the rotated reaction vector,
     and `+0x30C/+0x310` get 1/16 of the remaining offset (a drift/velocity seed — **inferred**).

## fn @ 0x1B1048(fighter) — slowdown/speed-mode scheduler (verified, 0x1B1048..0x1B1184)

Runs only when `lw fighter+0x4C == 0` (`bnez` at `0x1B105C` returns otherwise). Reads the move
record flag word `flags = lw (*(fighter+0xC0))+0x28` and three fighter fields: float `+0xEB4`,
u16 `+0xEB8`, s16 `+0xEBA`.

- `flags & 0x20` (`beql` at `0x1B1070` not taken): unless `+0xEB8 == 0` **and** `+0xEB4 == 3.0f`,
  set `+0xEBA = 4`, `+0xEB4 = 3.0f`, `+0xEB8 = 0`. Return.
- move record word `+0x4 & 0x04` set (the `lw 4(rec)` runs in the `beql` delay slot at
  `0x1B1074` — **not** the flags word) and `flags & 0x20000000` clear (`0x1B10B0..0x1B10C0`):
  unless `+0xEB8 == 0` and `+0xEB4 == 4.0f`, set `+0xEBA = 4`, `+0xEB4 = 4.0f`, `+0xEB8 = 0`. Return.
- otherwise (`+0x20000000` forces this branch even with bit 4 set): if `+0xEB8 != 0` or
  `+0xEB4 ∉ {1.0f, 2.0f}` → set `+0xEB8 = 0`, `+0xEB4 = 1.0f`, `+0xEBA = 4`, then call
  `fn @ 0x2A2538()` (LCG random) and store `fighter+0x2D2 = s16(ret % 60)` (signed `div`, `mfhi`,
  `0x1B1164..0x1B1170`). Else return.

So `+0xEB4` is a speed-mode float in {1, 2, 3, 4} (2.0 is only ever observed as a pre-existing
value, never written here), `+0xEB8` a u16 countdown gate, `+0xEBA` always 4, and `+0x2D2` a random
0..59 frame value drawn only on the 1.0 branch. No return value.

## fn @ 0x1B1550(fighter) — launch/knockback arc and reaction-block application (verified, 0x1B1550..0x1B19B4)

Called at `0x1A2FF8` right after the move clock was stored to `+0x15A` (and `+0x2C2`, `+0xA0`).
No return value. Reads (width): `s16 +0x15A` (call it A), `s16 +0x286` (B), `int32 +0x690` (read
via `lwc1`+`cvt.w.s`, i.e. an int), `float +0x644`, `s16 +0x158` (table index), `float +0xE04`,
`u16 +0x7C`, `u16 +0x7E`, `s16 +0x94` (current frame), `u32 +0xC8` (mode flags), `u16 +0x32C`,
move record `*(+0xC0)` word 0, reaction record `*(+0x334)` word 0 and `u8 record+0x1C`.

Two static u16[6] tables (file data, verified): `table1 @ 0x30A690 = {440, 550, 436, 436, 436, 436}`,
`table2 @ 0x30A6A0 = {37, 37, 37, 37, 37, 37}`. The routine copies both to its stack and indexes the copies with
`s16 +0x158`; an index outside 0..5 would read other stack bytes (the port reads the tables in place and
assumes 0..5, the tables' range; the writers of `+0x158` were not checked for it). The divides are R5900 `div`: a zero divisor gives
`n < 0 ? 1 : −1` (reachable in step 7 when `a2 = s2 + 4`).

1. `f20 = clamp( ((+0x644 + float(int +0x690))·0.125 + B·4 + 40) − (A−1)·7, −100, 100 )`
   (`0x1B1594..0x1B16B0`; clamps via `c.lt.s` + `bc1tl`/`bc1fl`; −100.0 = `0xC2C80000`).
   `s1 = trunc(f20)`.
2. `f21 = clamp( (B + 10) + (A−1)·7, 0, 100 )` (`0x1B1644..0x1B1678`). **The factor is 7.0**
   (`lui 0x40E0` at `0x1B15D4`), not 10 as an earlier reading had it (corrected 2026-12-04 by the diff test
   `fight_launch_arc`). The order is: `s = +0x644 + float(+0x690)`; `a1 = float(A) − 1`; `B·4`; `s·0.125`;
   `a1·7`; `(B + 10)`; `s + B·4`; `f21 = (B + 10) + a1·7`; `+ 40`; `f20 = … − a1·7`. Then `f21`: below 0 → 0,
   else above 100 → 100. Then `f20`: above 100 → 100, else below −100 → −100.
3. `s2 = table2[idx]` when that u16 > 0 (`bgtz` at `0x1B16C0`), else `u8 record(+0x334)+0x1C`
   (reaction total frames). With the shipped table `s2 = 37`.
4. `wall = (int) fn @ 0x189D18(fighter+0xE00)`: the stage **floor height** under the anchor point
   (`stage_floor.md`; the name `wall` is kept for the formulas below).
   `s4 = table1[idx] + wall`; `s5 = (int) float(+0xE04)`; `s3 = s4 − s5`.
5. `r = (int) sqrt(float(|s1² + |s3|·12|))` (32-bit wrapping integer arithmetic) — the word `460C0004` at
   `0x1B173C` is the FPU `sqrt.s f0, f12` (fmt S, funct 4), the hardware root. The SDK `sqrtf` error
   wrapper `fn @ 0x298110` is called only if the result is unequal to itself (`c.eq.s f0,f0` + `bc1t`),
   which the PS2 FPU never produces (no NaN), so it is unreachable.
6. Frame schedule (`0x1B175C..0x1B181C`, all signed): `a3 = max((s1 + r)/6, 1)`;
   `a2 = max(s2 − a3 + 1, 1)`. If `!(fighter+0xC8 & 4)` and `a2 > 1`: `a3 += a2 − 1; a2 = 1`.
   If `A == 1`: `a3 += 10; a2 = max(s2 − a3 + 1, 1)`. If `*moveRecord == *reactionRecord` (same
   id word) and `|s16(+0x94) − a2| < 10`: `v = max(+0x94 − 10, 1); a3 += a2 − v; a2 = v`.
7. Arc height `f20` refinement (`a0 = a3 + 1` from the delay slot at `0x1B17E4`):
   - if `s1·a0 − 3a0² + s5 < s4` (signed `slt`, `0x1B1840`) → `f20 = float((s3 + 3a0²) / a0)`
     (signed `div`, trunc toward zero).
   - with `a0' = s2 − a2 + 4`: if `a0' < a3` → `f20 = float((s3 + 3a0'²) / a0')`.
8. Stores, always (`0x1B1894..0x1B18B0`): `float +0x2F0 = f20`, `float +0x2F4 = f20`,
   `float +0x2F8 = f21`, `u8 +0x26F = 1`, `int +0x2EC = 0`, and **`s16 +0x148 = 255`** (delay slot
   of the `bnez` at `0x1B18AC` — unconditional). This is the only touch of `+0x148`/`+0x14A` in
   any of these seven routines; `+0x14A` is never touched here.
9. Then branch on `u16 fighter+0x32C`:
   - `== 0` (`0x1B18B4..0x1B1900`): `u8 +0x270 = 1`, `s16 +0x2B0 = 8`, `s16 +0x2AE = 255`,
     `float +0x300 = 78.0`, `float +0x304 = float(+0xE04)`, `int +0x2FC = 0`, `int +0x308 = 0`,
     `s16 +0x2B4 = s16 +0x2B2 = u16(+0x7C − 0x8000)`, `float +0x2E8 = f21`, and `+0x2B8` = the
     static record `0x30A680` (file bytes: u16 100, u16 50, u16 10, then zeros).
   - `!= 0` (`0x1B1904..0x1B1980`): `u8 +0x270 = 0`, `int +0x2FC = 0`, `int +0x300 = 0`,
     `int +0x308 = 0`, then the reaction-block application identical to `fn @ 0x1A13D0`'s "else"
     row: with `block = fighter+0x338`, `sub = lw block+0x00`: `+0x314 = sub`,
     `+0x2B8 = lw sub+0x08`, `+0x2AE = u16 sub+0x00`, `+0x2E8 = float(s16 sub+0x02)`,
     `+0x2B0 = u16 sub+0x04`, `+0x2B4 = +0x2B2 = u16(+0x7C − (u16(block+0x1C) − 0x8000))`, and the
     facing pair is turned: `+0x0E = +0x7E = u16(u16(+0x7E) − u16(block+0x28))`.

## fn @ 0x1B3D18(fighter) — pending opponent swap (verified, 0x1B3D18..0x1B3DE0)

- `rec = lw fighter+0x334`; `a3 = 0` (delay slot, always runs); when `rec != 0`,
  `a3 = (rec+0x28) & 0x7FFFFFFF & 0x00080000` — **bit 19**, the `lui 0x8` loads `0x00080000`
  (corrected 2026-12-04 by diff test: an earlier read called these tests dead, a second read
  mis-scaled the `lui` as bit 27). `rec == 0` → the `beqz` at `0x1B3D2C` lands on the global
  load at `0x1B3D4C` — normal flow with `a3 = 0`.
- `a3 != 0` (reaction record bit 19) → return without clearing (`bnel` at `0x1B3D78`).
- `g = lw global @ 0x3577FC` (gp−0x5374); `g == 0` → return (`0x1B3D50`).
- Move record flag word `(fighter+0xC0)+0x28 & 0x00080000` set → return without clearing
  (`bnez` at `0x1B3D70`).
- If `(fighter+0x324 & 0x3C00) ∈ {0x1C00, 0x1800}` → return **without clearing the global**
  (`0x1B3D8C/0x1B3D94`; `0x1800` is the throw-reaction class per `frame_data.md`).
- **Keep rule (corrected 2026-12-04 by raw re-read):** keep `g` iff `lbu g+0x19B != 0` **and**
  `u16 g+0x27E < 60` → `fighter+0x68 = g`. When `g+0x19B == 0` the `beqz` at `0x1B3DA0` jumps
  to `0x1B3DB0` with `v1 = 0` in its delay slot, forcing the re-pick. Else
  `fighter+0x68 = fn @ 0x1B3108(fighter)` (nearest-opponent pick). Both paths then
  `global 0x3577FC = 0`.
- No return value used.

## fn @ 0x1B9E50(fighter) → int — view probe (superseded)

**Superseded by `view_probe.md` (2026-12-04):** this routine is a camera view test, not a ground probe, and
the description below has four errors (listed there). Kept for history.


`fighter+0xF0C` points at a state object whose `+0x00` is an int state (0/2/3 seen here), `+0x14` a
u16 and `+0x58` a float. `s2 = fn @ 0x216640(1) = 0x1CC9800` (slot 1 of the static 0x150-byte array
at `0x1CC96B0`), used as a 4×4 matrix. The 16-byte stack point is
`{fighter+0x00, fighter+0x04 + 1150.0 (+200.0), fighter+0x08, height}` (floats at +0x00/+0x04/+0x08/+0x0C).

- mode `+0x4C == 6` (`0x1B9E7C..0x1B9EC0`):
  - `s32 +0x6BC > 0` → `*(+0xF0C) = 0`; return `+0x6BC`.
  - `u16 +0x15C != u16 (*(move record))+0x10` → `p = fn @ 0x201130(&point, s2)`; if `p == 0`
    → `*(+0xF0C) = 2`; return `*(+0xF0C) & 1` (see stale-register note below).
  - `u8 +0x19B != 0` → `*(+0xF0C) = 3`; return 1.
  - else fall through.
- Common (`0x1B9EC4..`): if `global 0x3560F0 == 0` → `*(+0xF0C) = 0`, return 0. If
  `fn @ 0x197DB8()` (global `0x357784`) `!= 0` → `*(+0xF0C) = 0`, return 0.
- Build the point: height `1008.0`; if `fn @ 0x197A98(1, &point) == 8` **and** `lw fighter+0x50 == 0xF`
  then height `2000.0` and `y = float(+0x04) + 1150.0 + 200.0`, else `y = float(+0x04) + 1150.0`
  (constants `0x355048`/`0x35504C` = 1150.0). If `fn @ 0x25C028()` (replay) then
  `y += float((*(+0xF0C))+0x58)`. Then `*(+0xF0C) = 0` in both cases (`0x1B9F74`).
- If `u8 fighter+0x191 != 0` (`0x1B9F84..`): `p = fn @ 0x201130(&point, s2)`; if `p != 0` → return
  (stale-register path below); else `*(+0xF0C) = 2`; then if mode == 5: if
  `(u16(+0x3E) − 20) % 5 == 0` → return 0, else `*(+0xF0C) |= 1` → return 1; if mode != 5:
  `*(+0xF0C) |= (*(+0xF0C) != 0)` → return 1.
- If `+0x191 == 0` (`0x1B9FF0..`): if `u16((*(+0xF0C))+0x14) == 1` → return `*(+0xF0C) & 1`;
  else `p = fn @ 0x201130(&point, s2)`; if `p == 0` → `*(+0xF0C) = 2`, return 0.
- Stale-register artifact (verified by register flow): on the paths where `fn @ 0x201130` returns
  non-zero the original branches to `0x1BA024` and evaluates `lw $v0, 0($a0)` with `a0` still
  pointing at the stack point, so the returned "state & 1" is the low bit of the fighter's
  `+0x00` float bits. Treat as unspecified in a port; the state stores are the real effect.

## Shared callees — classification (one line each; verified at the ranges given)

Small leaves of `0x1A25A8`, ported in `core/fight/setup.cpp` (diff test `setup_clears`, 2026-12-04):

- `fn @ 0x1A4C18(F)`: zero the three words at `F+0x104`.
- `fn @ 0x1B94B0(F)`: zero the first word of each of the four 12-byte rows at `F+0x118`.
- `fn @ 0x189798(F)`: zero `+0x04` of row `s16 F+0x3C` (stride 0x14) of the table at `0x1CE6C50`.
- `fn @ 0x1BB590()` returns `u32@0x357830` (game-flow state; ported: `flow_state`, diff test
  `flow_state`); `fn @ 0x197DC8()` returns `u32@0x35778C`.

- `fn @ 0x182820(fighter)` (0x182820..0x182A28) — per-frame speed smoothing: keeps
  `+0xDB0 → +0xDB8` blended over a 10-step ramp (`int +0xDC0`, saved float `+0xDBC`, prev float
  `+0xDB4`); plain lerp when `s16 +0x14C == 0` or the game-state global `0x357830`
  (`fn @ 0x1BB590`) ∉ {4,5,6,8,9,0xE,0xF,0x10,0x12,0x13,0x14}; otherwise blends with the context
  pointer `fn @ 0x1827F8` — `*(0x2A9420)` when `s16 fighter+0x3C != 0`, `*(0x2A9424)` when it is zero
  (the `movn` at `0x182808` clears the index; ported: `opponent_context_ptr`, diff test
  `opponent_context_ptr`) — using 0.8/0.2 weights
  (floats `0x355DA4..0x355DB0`, plus 1.15 at `0x355DB4`) and the `fn @ 0x1A03B0` move-id test
  (ids 0x562C/0x562E). Port (game logic), not inject.
- `fn @ 0x182CC8(buf, fighter)` (0x182CC8..0x182D24) — scales the 6-float parameter vector in
  place: elements 0,8,0x10,0x18 by `float(+0xDB4) + float(+0x100)`, elements 4,0x14 by
  `float(+0xDB8)`.
- `fn @ 0x184508(source, dst, row, count)` (0x184508..0x1847CC) — compressed keyframe row fetch
  (verified): writes `count` s16 values to `dst`. If `row + 1 >= u16[source]` it copies the raw
  block at `source+0x8C` verbatim. Else it copies the base row (`count` s16 at `source+2`), and
  for `row != 0` applies `((row-1) & 0xF) + 1` chained delta ops per element from a bitstream:
  group `g = (row-1) >> 4` (or `(row+14) >> 4` when `row < 1`, the `movn` at `0x1845C0`), stream
  start `source + 2*u16[source+0x116+2g]`. Per element a 16-bit control word gives the next
  element's control word as `+2*(word & 0x1FF)` (linked; the read pointer after the element
  jumps there) and 7 payload bits (`word >> 9`); more 16-bit words are appended to a 32-bit bit
  accumulator whenever fewer than 16 bits remain. Each op reads a 4-bit code: 0 = none; 1/2/3 =
  add `(-84/-20/-4 + (6/4/2-bit value)) << s1`; 4/5/6 = add `(1/5/21 + (2/4/6-bit value)) << s1`;
  7 = set to `sext12(value) << s1` (absolute, loads a word first if < 12 bits remain). A code
  >= 8 carries a second nibble `n` meaning "repeat this code n+1 times". `s1 = 4` when bit
  `element/3` of `0xFF00FFBC` is set, else 2; for count 6 that is always 2, for count 9 elements
  6..8 use 4. Added deltas truncate to s16. Diff test `keyframe_row_decode` (random garbage
  bitstreams, rows 0..32, counts 6/9).
- `fn @ 0x1844D8(vec)` (0x1844D8..0x184508) — builds a rotation matrix from the parameter vector
  (`fn @ 0x252C28`, Euler→matrix via `fn @ 0x1D4DB8`) and returns `atan2(−m[8], m[0])` through the
  SDK atan2 `fn @ 0x297EA8` — a yaw angle.
- `fn @ 0x1847D0(source, out, fighter, blend)` (0x1847D0..0x184A98) — samples the source's
  keyframe table at float `blend` into the 6-element parameter vector at `out` (verified).
  `fn @ 0x297A90` is SDK `modff` (not frexp): `f12 = fraction`, `*sp = integer part` as a float.
  Gate (`0x184818..0x184868`): with `mode = u32 fighter+0x4C` in [1, 7] and global `0x2DFBBC`
  neither `0x2DFC44` nor `0x2DFC84`, row `(int)blend` is taken directly; otherwise rows
  `int` and `int+1` are lerped `A*(1-frac) + B*frac` (A from `fn @ 0x184508` into scratch
  `0x2D96A0`, B into `0x2D9CA0`) — unless `frac < float 0x355AEC` (1e-5), which also takes row
  `(int)blend` directly. Elements land at `out+0,4,8,0x10,0x14,0x18` (+0xC is a hole, left
  untouched — same offsets `fn @ 0x182CC8` scales) with elements 2 and 5 negated. Ported as
  `t4r::fight::keyframe_sample` + `t4r::sdk::modff` (diff tests `keyframe_sample`,
  `sdk_modff`).
- `fn @ 0x184A98(source, out, fighter, blend)` (0x184A98..0x184D30) — same pattern but reads 9-s16
  rows at scratch+0xC (`0x2D96AC`/`0x2D9CAC`), turns some entries into angles
  (`s16·π·0.03125` through `fn @ 0x1D68C0`/`fn @ 0x1D5C60`, sin/cos lookups, π at `0x355AF4`), and
  composes the result block at `out+0x20` (`fn @ 0x252B88`, `fn @ 0x252D38`) — the block
  `fn @ 0x1844D8` later turns into the yaw.
- `fn @ 0x297988(f)` (0x297988..0x297A70) — SDK `cosf` (range reduction `fn @ 0x298F30`,
  polynomials `fn @ 0x299448`/`fn @ 0x299EF0`, π/4 threshold `0x3F490FD8`). Inject as libm.
- `fn @ 0x297B30(f)` (0x297B30..0x297C20) — SDK `sinf`. Inject as libm.
- `fn @ 0x2A2538()` (0x2A2538..0x2A2568) — LCG random: `state = *(0x304B94)+0x58` (initial state
  block pointer `0x3048A8`); `state = state·0x41C64E6D + 0x3039`; returns `state & 0x7FFFFFFF`.
- `fn @ 0x2A2528(v)` (0x2A2528..0x2A2538) — LCG seed setter: `*(0x304B94)+0x58 = v` (the state of
  the line above). Its return value (`0x30000000`) is incidental; callers ignore it. Ported:
  `sdk::rand_lcg_seed`, diff test `sdk_rand_lcg_seed`.
- `fn @ 0x189D18(point)` (0x189D18..0x18A224) — stage **floor** query (not a wall query): the highest
  plane height among the collision polygons whose x–z outline contains the point, from −max float.
  Specified and ported: `stage_floor.md`, `t4r::fight::stage_floor_height`.
- `fn @ 0x298110(f)` (0x298110..0x298224) — SDK `sqrtf` with domain-error reporting (string
  `"sqrtf"` at `0x3537E8`, error-mode global `0x353D2C` = 1). Inject as libm.
- `fn @ 0x1B3108(fighter)` (0x1B3108..0x1B33C8) — nearest-opponent pick: candidates are the
  list entry `(u16 fighter+0x3E + 1) & 1` of `0x2A9420`, then `fn @ 0x1B9E08(0) + k·0xF20` for
  `k = 0..count-1` (`fn @ 0x1B9DF8()`); the loop runs `count+1` times whenever `count >= 0`
  (so `count = 0` still tests the head entry). Gates: `u8 +0x19B
  != 0`, `s32 +0x6BC >= 1`, mode `+0x4C ∈ {0,6}`, `float +0x20C ≤ 2000`, `≠ fighter+0x68`, and
  not (`u16 +0x2E4 < 60` and
  `float +0xE04 − fighter+0xE04 ≥ 1000.0` and `float +0x20C < 1500.0` (float `0x354F84`)) —
  the `1500.0` test at `0x1B32D0` is live: its `addiu v1 = 1` is the `bc1tl` delay slot,
  nullified when the test fails (branch-likely). The reference angle is
  `s16(atan2(int dx, int dz) · 65536/2π)` (float `0x354F80`) from
  the fighter's anchor to `fighter+0x68`'s; each candidate's angle the same way (scale
  `0x354F88`); with `δ = s16(angle − ref)` the winner minimises `u16(δ < 0 ? ~δ : δ)` under
  `0x3FFF` — the absolute difference, negative deltas counted as `|δ| − 1` (the `~` sits in
  the `bltzl` delay slot, nullified when `δ ≥ 0`). Falls back to
  `fn @ 0x1B2F60` (same list and gates, no `2000` gate, rise-limit float `0x354F7C`, no angle: smallest `float +0x20C` below
  the global float `0x3560C8` = FLT_MAX, initial pointer `fn @ 0x25C0C0()`; its `count ≤ 0`
  path loops on the caller's `a1` — unspecified, the port returns the initial pointer). Port.
- `fn @ 0x197A98(a0, a1)` (0x197A98..0x197AA4) — 3-instruction stub: returns global int
  `0x357D5C` (a ground/physics state code; callers test `== 8`), ignoring its arguments (ported:
  `flow_get_357d5c`, diff test `flow_get_357d5c`).
- `fn @ 0x197DB8()` (0x197DB8..0x197DC0) — stub: returns global int `0x357784` (ported:
  `flow_get_357784`, diff test `flow_get_357784`).
- `fn @ 0x201130(point, matrix)` (0x201130..0x201190) — transforms the 16-byte `{x,y,z,w}` point by
  the 4×4 matrix at `matrix` (row stride 0x10, translation row +0x30, `w` forced to 1.0) and
  returns `fn @ 0x200F40` — the stage-box probe (box block `0x2C66A0`: centre `0x2C67F0`,
  half-extents `0x2C6820`, floor height `0x2C6870`) returning a 0/1/2 region code.
- `fn @ 0x216640(i)` (0x216640..0x216658) — static slot address: returns `0x1CC96B0 + i·0x150`
  (no allocation).
- `fn @ 0x25C028()` (0x25C028..0x25C064) — replay check: returns 1 iff global `0x2A8BF8 == 9` and
  `fn @ 0x1978A0() == 4`.

## Notes / surprises

- `fighter+0x148` is written **only** by `fn @ 0x1B1550`, unconditionally with 255 (s16), in the
  launch-arc store block; none of the seven routines touches `+0x14A`.
- `fn @ 0x1B3D18`'s record flag-word tests mask with `0x7FFFFFFF` then test `& 0x00080000`
  (`lui 0x8` = bit 19), live early-outs (see its section; an earlier read misread the `lui` as
  bit 31 and called them dead).
- `fn @ 0x1B9E50` reads a stale `a0` (the stack point) on the `fn @ 0x201130`-non-zero paths, so its
  return value there is the LSB of the fighter's x float; the state stores are the meaningful part.
- `cosf`/`sinf` are called 6–8 times with the same argument per frame in `fn @ 0x1A0DE0`/`0x1A1188`
  (recomputed, not cached) — a port may compute them once, but the diff tests should keep the SDK
  chain for exactness.
- The rotation angle in both position routines is `float(−s16(facing u16)) · π/32768`
  (floats `0x354BC0`/`0x354BC4`), i.e. the u16 facing is a 1/65536-turn angle, negated.
- `fn @ 0x1B1048` draws `rand % 60` into `+0x2D2` — the only random use here; the RNG state is the
  global block behind `0x304B94`.
