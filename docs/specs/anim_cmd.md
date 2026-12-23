# Animation commands, reaction sounds and the end-pose apply (J8.1)

The three routines of the hit-phase tail (`frame_spine.md` §5.3 steps 7–9 and the render side), decoded from
the disassembly of `SLUS_203.28`. Facts only; **verified** = read from the disassembly/static data (the
commands given), **inferred** where said. Ports: `core/fight/frame.cpp`, diff tests `anim_cmd_step`,
`reaction_step`, `end_pose_apply`.

## 1. Static data (verified from the ISO, identical in every capture)

- Jump table `u32[9] @ 0x31CB10` (the `jr` of `0x2259D0`'s command loop, index = `cmd >> 12`):
  `0x225F00, 0x225C34, 0x225B34, 0x225BA4, 0x225C10, 0x225C1C, 0x225F00, 0x225C34, 0x225EC8`.
- Sound-id tables, u16 (gp-relative loads; `gp = 0x35CC70`):
  - `0x356F28`: `6015 6015 6014 6014 | 7256 7257 7258 7259 725A 725B | 0 0 700C 7026 | 7027 0 700D 7028 |
    700E 0 0 0 | 7010 7029 0 0 | 700C 7026 7027 0 | 700D 7027 0 0 | 700E 7028 0 0 | 7010 7029`
    (the `0x2256B0` id table at `0x356F30 + 4·rand_pick(4)`, the `0x2248A0` id table at
    `0x356F38 + 4·rand_pick(2)`, and the rand-picked ids `0x356F40..0x356F7A` of the impact-sound block §3).
- Reaction queue `0x1CCA948`: six counters and two u16 ids — `u32 @0x1CCA948/4C/54/58` (counters),
  `u16 @0x1CCA950/5C` (ids). `0x226338` (ported: `flow_clear_1cca948_pair`) zeroes all six words;
  `0x226370` decrements the counters and reads the ids; `0x2259D0` (mode 9, §2) writes `{1, 1, cmd}` into the
  12-byte record `0x1CCA948 + 12·s16(f+0x3C)`.
- `0x226DE0(i)` returns `0x31CC00 + 0x28·i` (a flow-record pointer; verified in the interpreter:
  `a0 = 6` → `0x31CCF0`). Its fields read here: `+0x06` u16, `+0x14/0x16/0x18/0x1A` u16, `+0x1C/0x20/0x24` u32.
- `0x2254F8(a0)` (unported, called "outside"): `rec = 0x2CCE70 + 12·a0`; returns 1 when `s32@rec ≥ 0`, else
  copies `u32@(rec+4)` to `u32@rec` and returns 0. `a1` is unused.
- `0x1B21790 + 0x50·id` — the end-pose block `0x207B80` consumes (§4): `+0x00` u32 pointer to a 16-byte output
  record; `+0x04` u32 pointer to an array of `0x30`-byte records (written at `+0x00..0x1C`); `+0x08` u32
  pointer to an array of `0x30`-byte records (read/written at `+0x20..0x28`); `+0x0C` u32 pointer to an array
  of `0x40`-byte bone records (read at `+0x20..0x20`, written at `+0x30..0x38`, `u16 +0x3E`); `+0x14` u32
  count of the `+0x08` array; `+0x18/0x1A/0x1C` inline u16 per-`fp` counts (every count read inside the
  `fp` loop is at `B + 0x18 + 2·fp` — the `bc1t` delay slot at `0x207F1C` reloads `v1 = B + 0x18`); `+0x20 + 4·fp` u32
  pointer to a u16 array (per-`fp` bone indices). (**inferred** layout from the accesses)
- Blocks written by `0x1AE420` (`frame_spine.md` §4.2): flags `u32[3] @ 0x1B21870 + 12·id`, vectors
  `f32[4][3] @ 0x1B21890 + 0x30·id`, 12-byte record `@ 0x1B21850 + 16·id`, apply flag `u32 @ 0x357970 + 4·id`.

## 2. `fn @ 0x2259D0(f, other, flag)` — the animation command processor (verified)

Called as `0x2259D0(P0, P1, 0)` / `0x2259D0(P1, P0, 0)` per frame (`frame_spine.md` §5.3), and as
`0x2259D0(f, other, 1)` from `0x226370` (§3). No caller reads `v0`. With `mode = u32@0x2A8BF8`,
`side = s16 f+0x3C`, `st = u32 f+0x44`, `stream = u32@(u32 f+0xC0) + 0x20` (a u16 command stream):

1. `0x186BC8(side)` is called first (result kept for §2.5's `lw sp+0x14`); `u32 f+0xF04 = 0`.
2. Gate A (only when `mode ≠ 7`, `u8 f+0x264 ≠ 0`, `flag = 0`): with `r = 0x226DE0(st)`, when
   `s16(r+6) > 0`: `x = 0x20E038(s16(r+6))`, `0x2256B0(f, (x | 0x4000) & 0xFFFF, 0)`, `u32 f+0xEF8 = 1`,
   and the "played" flag (below) is set.
3. Gate B (only when `mode ≠ 7`, `flag = 0`, `other ≠ 0`, `u32(other+0x6BC) = 0`, `u8(other+0x257) ≠ 0`):
   the "played" flag `sp+0x10 = 1` and `0x2248A0(0x7010 or 0x7013, side, 0x10F)` — `0x7013` when
   `0x2001A0(u8@(u32 f+0xC0 + 0x2C)) ≠ 0`.
4. Command loop over the stream at `s3` (skipped when `stream = 0` or the first word is `0xFFFF`): at most 3
   commands (`s7` counts them), stop at `0xFFFF`. Each command is a u16; `op = cmd >> 12` (must be < 9, else
   just count it), `a1 = cmd & 0xFFF`.
   - case 1 and 7 (`0x225C34`): `s7++` always. When `u8 f+0x258 = 0` or `sp+0x10 ≠ 0`: nothing else.
     Otherwise, when `flag = 0`: if `mode = 9` write the reaction record
     `{u32 = 1, u32 = 1, u16 = cmd}` at `0x1CCA948 + 12·side` and stop; else with `v = u8(other+0x256)`:
     `v = 0` → the §2.6 block at `0x225CD8`; `v ≠ 0` → when `u32(other+0xEFC) ≠ 0` and
     `(u32(other+0xEF4) & 2) ≠ 0`: `0x2256B0(other, u16@(0x356F30 + 4·0x20E038(4)), 0xA)`, else
     `0x2248A0(0x7016, s16(other+0x3C), 0x10F)`.
   - case 2 (`0x225B34`): when `s16 f+0x94 = 1`, `u8 f+0x266 ≠ 0`, `u32 f+0x6BC ≠ 0`, `u32 f+0xF00 = 0`,
     the played flag `s5 = 0`, `flag = 0` and `u32 f+0xEF8 = 0`: `0x2256B0(f, cmd, 1)`, then with
     `r = 0x226DE0(side)`, `u32 f+0xF00 = s16(r+0x14)` (the `lh` at `0x225BA0` and the `b` landing on
     `0x225EFC`; no sound). `s7++`.
   - case 3 (`0x225BA4`): the same seven gates; then `0x2256B0(f, cmd, 2)` (`a2 = 2` at `0x225BFC`) and
     the played flag `s5 = 1` (the call's delay slot). `s7++`.
   - case 4 (`0x225C10`): `0x2248A0(cmd, side, 0x10F)`. `s7++`.
   - case 5 (`0x225C1C`): `0x2256B0(f, cmd, 3)`. `s7++`.
   - case 8 (`0x225EC8`): `a1 = 0` → `u32 f+0xF04 = 1`; `a1 = 1` → nothing; `a1 ≥ 2` → `u32 f+0xF00 = 1`.
     `s7++`.
5. §2.6 block (`0x225CD8`, reached from case 1/7 with `v = 0`): when `(u32(other+0xEF4) & 2) ≠ 0` and
   `u32(other+0xEFC) ≠ 0`: `0x2248A0(u16@(0x356F38 + 4·0x20E038(2)), s16(other+0x3C), 0x10F)`. Otherwise,
   when `cmd ∈ {0x700C, 0x700D, 0x700F}`: the impact-sound block §3 with `X = f`; else
   `0x2248A0(cmd, s16(other+0x3C), 0x10F)`.
6. Tail (after the loop): `0x224BA8()` when `u8 f+0x254 ≠ 0`. Then the first rand block (`0x225F64`,
   skipped when `flag ≠ 0`, the played flag `s5 ≠ 0`, `u32 f+0xEF8 ≠ 0`, `u8 f+0x257 = 0` or `other = 0`).
   The `0x225F70` delay slot zeroes `s3`, the stream cursor, so the `s5 = s3` handoffs below leave
   `s5 = 0`. The block's gate `v1`: `u32 f+0x4C = 6`, or `= 0` with
   `(u32@(u32 f+0xF08 + 0x170) ^ 0x63) ≠ 0`; when `s32 f+0x44 ≥ 0x17` or `v1 = 0` the block leaves `s5 = 0`.
   Only with `v1` set is the global `u32@0x35601C` read (the `0x225FA4` delay slot), and
   `(u32@0x35601C & 3) = 0` also leaves `s5 = 0`. Otherwise with `r = 0x226DE0(st)`:
   `n = s16(r+0x18)`, `base = u32@(r+0x20)` when `s16(other+0x152) < 0x14`, else `n = s16(r+0x1A)`,
   `base = u32@(r+0x24)`; `n ≤ 0` leaves `s5 = 0`, else `0x2256B0(f, u16@(base + 2·(((0xFF & 0x2A2538()) * n)
   >> 8)), 6)` and `s5 = 1` (`0x225FF4` sets `s3 = 1`, `0x22601C` hands `s5 = s3`).
   Then the second block (`0x226020`): when `s5 = 0`, `u32 f+0xF00 = 0`, `s16 f+0x152 ≠ 0`,
   `u8 f+0x170 ≠ 0x0A`, `s16 f+0x14C = 0` and `u8 f+0x25F ≠ 0` — every gate failure lands on the
   `u32 f+0xF04` check at `0x226118` (the delay slots and the `0x226114` `lw` all leave `v0 = f+0xF04`).
   Inside: when `s32 f+0x44 ≥ 0x17` or the same gate `v1` fails, `u32 f+0xF00 = 0` (the `0x2260A4` delay
   slot zeroes `v0`); else when `0x2A2538() & 1 = 0`, `u32 f+0xF00 = 0`; else with `r = 0x226DE0(st)`
   (re-read `f+0x44`) and `n = s16(r+0x16)`: `n ≤ 0` → `u32 f+0xF00 = 0`; else
   `0x2256B0(f, u16@(u32@(r+0x1C) + 2·(((0xFF & 0x2A2538()) * n) >> 8)), 7)` and
   `u32 f+0xF00 = s16(r+0x14)` (`0x226108`).
7. When `u32 f+0xF04 = 0` (checked after every path above lands at `0x226118`):
   - when `s16 f+0x94 = u8@(u32 f+0xC0 + 0x1D)`: when `s16 f+0x94 = 1`: `u8 f+0x262 ≠ 0` → the
     `0x2240B8`/`0x2248A0` pair (`0x2240B8(f, 0x225530(f, 6), (u32 f+0xEF4 >> 3) & 1)` then
     `0x2248A0(result, s16 f+0x3C, 0x10F)`); `u8 f+0x262 = 0` → the `u8 f+0x18B` block below. When
     `s16 f+0x94 ≠ 1`: `flag = 0` → `0x2248A0(0x1017, side, 0x10F)`; `flag ≠ 0` → `0x2254F8(0xD, side) = 0`
     → the bone-count check below, else `0x2248A0(0x1017, side, 0x10F)`.
   - when `s16 f+0x94 ≠ u8@(u32 f+0xC0 + 0x1D)`: `u8 f+0x262 ≠ 0` → the pair; else the `u8 f+0x18B` block.
   - the `u8 f+0x18B` block: `(u8 f+0x18B) & 2 = 0` → stop; else with `w = u32@sp+0x14` (the `0x186BC8`
     result): `(w & 3) = 0` → the pair; `u8 f+0x263 ≠ 0` → stop; `(u8 f+0x18B) & 4 = 0` → the bone-count
     check; `(w & 0x40) = 0` → the bone-count check; else when `flag ≠ 0` and `0x2254F8(f, 0) ≠ 0` stop
     (the original really passes the fighter pointer as `a0` here), else
     `0x224038(0x225530(f, 6))` + `0x2248A0(result, s16 f+0x3C, 0x10F)`.
   - the bone-count check (`0x226244`): `v1 = u8@(u32 f+0xC0 + 0x30) - 1`; when `s16 f+0x94 ≠ v1` or
     `u8 f+0x266 = 0`: skip; else when `flag ≠ 0` and `0x2254F8(3) = 0`: skip; else when
     `(u32 f+0xEF4 & 8) ≠ 0` and `s16 f+0x94 < 9`: `0x2248A0(u16@(0x31CB38 + ((0x2A2538() >> 5) & 6)),
     s16 f+0x3C, 0x10F)`; else `0x2248A0(u16@(0x356F28 + 2·((0xFF & 0x2A2538()) >> 7)), s16 f+0x3C, 0x10F)`.
8. Always: when `s32(u32 f+0xF00) > 0`: `u32 f+0xF00 -= 1`.

## 3. The impact-sound block (verified; shared shape)

With fighter `X` and `r = 0x2001A0(u8@(u32 X+0xC0 + 0x2C))` after a `0x20E038(0xA)` call (result to the
stack, unread): when `r = 0`: `v = s16(X+0x152)`; `v < 0xD` → `0x700F`; `v < 0x17` → `0x7012`;
`v > 0x20` → `0x7011`; else `0x7013`. When `r ≠ 0` and `(u32(X+0xEF4) & 8) ≠ 0`: `v = s16(X+0x152)`;
`v < 0xD` → `rand_lcg()`, `q = rand >> 6`: `q = 0` → rand → `u16@0x356F58`; `v < 0x21` → rand →
`u16@0x356F48`; else rand → `u16@0x356F50`. Else (`(EF4 & 8) = 0`): `v < 0xD` → rand →
`u16@(0x356F60 + 2·((rand >> 6) & 2))`; `v < 0x17` → rand → `u16@0x356F68`; `v < 0x21` → rand →
`u16@0x356F70`; else rand → `u16@0x356F78`. Then `0x2248A0(id, s16(X+0x3C), 0x10F)`.

## 4. `fn @ 0x226370(a0, a1)` — the reaction processor (verified)

Runs only when `u32@0x2A8BF8 = 9` (else straight to `0x226338()`). No caller reads `v0`. With
`other = (0x1BB590() = 0x15) ? (u8@0x2A8C21 ? a0 : a1) : (u8@0x2A8C21 ? a1 : a0)`:

1. When `u8(a0+0x19B) ≠ 0`: when `u32@0x1CCA948 > 0`: if `u8(a1+0x256) = 0` go to step 2; else when
   `u32(a1+0xEFC) ≠ 0` and `(u32(a1+0xEF4) & 2) ≠ 0`:
   `0x2256B0(a1, u16@(0x356F30 + 4·0x20E038(4)), 0xA)` and `u32@0x1CCA948 -= 1`; else
   `0x2248A0(0x7016, s16(a1+0x3C), 0x10F)` and `u32@0x1CCA948 -= 1`.
2. When `u32@0x1CCA94C > 0` and `u8(a1+0x257) ≠ 0`: `id = u16@0x1CCA950`; when `(u32(a1+0xEF4) & 2) = 0`
   or `u32(a1+0xEFC) = 0`: when `id ∈ {0x7000, 0x700C, 0x700D, 0x700F}`: the §3 block with `X = a0`, and
   `u32@0x1CCA94C -= 1`; else `0x2248A0(id, s16(a1+0x3C), 0x10F)` and `u32@0x1CCA94C -= 1`. Else
   `0x2248A0(u16@(0x356F38 + 4·0x20E038(2)), s16(a1+0x3C), 0x10F)` and `u32@0x1CCA94C -= 1`.
3. When `u8(a1+0x19B) ≠ 0`: steps 1–2 mirrored with `a0`/`a1` swapped and the queue at `0x1CCA954/58`
   (id `u16@0x1CCA95C`).
4. Then for `i = 0 .. 0x1B9DF8()-1` with `f = 0x1B9E08(i)` and `rec = 0x1CCA948 + 12·s16(other+0x3C)`:
   when `u32(f+0x4C) = 6`: `u32(f+0xEF4) = 0`, `0x2259D0(f, other, 1)`; then the step-1/2 pair again with
   the counters at `rec+4`/`rec` and id `u16@(rec+8)`, `X = f`, other side `s16(other+0x3C)`.
5. `0x226338()`.

## 5. `fn @ 0x207B80(id, quad)` — the render-side end-pose apply (verified)

Returns immediately when `0x1978A0() = 6` (`flow_mode`, `u32@0x357D38`). With `B = 0x1B21790 + 0x50·id`,
`q` = the 16 bytes at `quad`, `n = u32(B+0x14)`, `A = u32(B+0x08)`, `n1 = u32(B+0x00)`, `n2 = u32(B+0x04)`,
`T = u32(B+0x0C)`:

1. For `i < n`: `d = q − (A + 0x30·i + 0x10)` (three `sub.s`), `f4 += rsqrt(1, |d|²)` stored at
   `A + 0x30·i + 0x20` (the sum re-reads the stored word).
2. When `f4 = 0`: for `i`: `A+0x30·i+0x24 = 1.0 / float(n)`. Else: `A+0x30·i+0x28 = (A+0x30·i+0x20) / f4`,
   `f1 = Σ` (re-read), then `A+0x30·i+0x24 = (A+0x30·i+0x28) / f1`. The `f4 = 0` branch is only
   reachable when `n ≤ 0` (the first loop never ran): the PS2 FPU saturates, so every
   `rsqrt(1, |d|²) > 0` and a sum of positive values cannot be 0 — and then the zero pass writes
   nothing either. (**verified** by fuzzing: the branch fires only with `n = 0`.)
3. Zero the 16 bytes at `n1` (unconditionally, `0x207DB0`); then for `i < n`: `n1 += (A + 0x30·i) ·
   (A+0x30·i+0x24)` (the `0x1D4DB8` scale by the f32, then the `0x1D4CF8` add); `u32@(n1 + 0xC) = 1.0`.
   The whole accumulation is overwritten by step 6 (which rewrites `n1`), so it is unobservable —
   ported literally anyway.
4. For `fp = 0, 1, 2`: with `cnt = u16(B + 0x18 + 2·fp)` (inline counts; the `bc1t` delay slot at
   `0x207F1C` reloads `v1 = B + 0x18`, so every count read in the loop is at `B + 0x18 + 2·fp`) and
   `IDX = u32(B+0x20 + 4·fp)`:
   - when `cnt ≠ 0`: for `j < cnt`: `bone = T + 0x40·u16@(IDX + 2·j)`;
     `bone+0x30 = rsqrt(1, |q − (bone+0x20)|²)`; `f4 = Σ` (re-read); `t0 = cnt`.
   - when `f4 ≠ 0`: for `j`: `bone+0x34 = bone+0x30 / f4`; `f1 = Σ` (re-read); then for `j` with
     `u16(bone+0x3E) − 1 = fp`: `bone+0x38 = bone+0x34 / f1`. When `f4 = 0` (same saturation argument as
     step 2: only with `cnt = 0`, or `t0` residue) the branch writes `bone+0x38 = 1.0 / float(t0)` for
     every `j < cnt` — with `cnt = 0` that loop writes nothing.
   - zero the 16 bytes at `n2 + 0x30·fp` and the 16 bytes at `n2 + 0x30·fp + 0x10`; then for `j < cnt`
     both quads accumulate the same f32 `f = bone+0x38`: `n2 + 0x30·fp += (bone+0x00…0x0C) · f` and
     `n2 + 0x30·fp + 0x10 += (bone+0x10…0x1C) · f` — the second scale multiplies `bone + 0x10`, not
     `bone` (the `0x208148` delay slot runs before the callee reads `a1`).
   - `0x1D4E90` (normalize xyz, w = 0) at `n2 + 0x30·fp + 0x10`.
5. For `i < 3`: when `u32@(0x1B21870 + 12·id + 4i) ≠ 0`: copy 12 bytes from `0x1B21890 + 0x30·id + 0x10·i`
   to `u32(B+0x04) + 0x30·i` and clear the flag word.
6. When `u32@(0x357970 + 4·id) ≠ 0`: copy 12 bytes from `0x1B21850 + 16·id` to `n1` and clear the flag;
   else copy 12 bytes from `u32(B+0x08)` to `n1`.
7. `0x207630(id, quad, 2)`.

Helpers: `0x1D4DB8(dst, src, f)` scales a 16-byte float vector by an f32 (`dst = src·f`, `lqc2`/`sqc2`
with the 16-byte alignment mask); `0x1D4CF8(dst, src)` adds two vectors (`dst += src`); `0x1D4E90(v)`
normalizes `v.xyz` in place and sets `w = 0` (ported: `vec::normalize3_to`).
