# Contact — hit tests, damage and hit effects (J8.1)

The contact phase's two hit steps (`frame_data.md` "Where in the frame"): `0x1A6DC0` runs the
hitbox × hurtbox test for every attacker/defender pair, and `0x1A6CA0`, later in the same phase,
turns each fighter's hit slots into damage, KO flags and effect requests. The per-pair test
`0x1A5A48` (`hit_confirm`), the slot helpers (`0x1A4738`, `0x1A4858`, `0x1A4BD0`, `0x1A4AA8`, …)
and the reaction pick that follows are ported elsewhere (`frame_data.md`, `transitions.md`).

All facts were read from the raw disassembly, with delay slots and branch targets checked.
**Verified** means read at the addresses given and confirmed by the differential tests named in §5.

Fighter fields used here (stride 0xF20, `P0 = u32@0x2A9420`, `P1 = u32@0x2A9424`):

| Field | Meaning |
|---|---|
| `+0x4C` (u32) | fighter kind: 0 and 6 take damage normally; 3, 4 and 5 take the `0x220EB0` path (§3 step 11) |
| `+0x60` (u32) | opponent |
| `+0x170` (u8) | 10 = a state that the team checks below apply to (**inferred**: a tag/team state) |
| `+0x19B` (u8) | roster fighter is active |
| `+0x19D` (u8) | input source (0 = pad, 1 = CPU, `transitions.md`) |
| `+0x2E6` (u16) | team id: fighters with equal ids are not tested against each other in the guarded paths |
| `+0x254` / `+0x255` (u8) | hit this frame / hit by a special source (**inferred** from use) |
| `+0x264` (u8) | KO this frame; `+0x265` on the attacker: scored a KO |
| `+0x27A`, `+0x27C`, `+0x27D`, `+0x27E` | hit bookkeeping (§3) |
| `+0x298` / `+0x29A` (u16) | accumulated raw damage / this frame's applied total |
| `+0x338` (u32) | reaction block pointer (`frame_data.md` "Reactions") |
| `+0x544 + 0x30·i`, i = 0, 1 | the two hit slots. `+0x00` attacker, `+0x04..+0x23` effect record, `+0x24` u16 damage, `+0x26` s16 bonus, `+0x28` active, `+0x29` guarded, `+0x2A`, `+0x2B` clean, `+0x2F` (`frame_data.md` "Slot classification") |
| `+0x5A4` (u32) | the slot chosen for the reaction (`0x1A4AA8`) |
| `+0x6BC` / `+0x6C0` (s32) | health / its maximum, 16.16 fixed point |

The roster: `n = fighter_count()` (`0x1B9DF8`), roster fighter `i` = `fighter_at(0) + 0xF20·i`
(`0x1B9E08`). The loops step the pointer by 0xF20; they do not call `fighter_at(i)` again.

## 1. The hit-test driver — `fn @ 0x1A6DC0()` (verified)

`d = demo_active()` (`0x25C028`) is called at the start and again in every roster iteration.

1. `P0`, `P1`, `r = fighter_at(0)`, `n = fighter_count()`.
2. The main pair:
   - `d == 0`: `hit_confirm(P0, P1)`, then `hit_confirm(P1, P0)`.
   - `d != 0`: `hit_confirm(P0, P1)` when `P0+0x170 != 10`; then `hit_confirm(P1, P0)` when `P1+0x170 != 10`.
3. For each roster fighter `R` (`i = 0 .. n−1`, `R = r + 0xF20·i`):
   1. `d = demo_active()`.
      - `d == 0`: `hit_confirm(P0, R)`, `hit_confirm(P1, R)`.
      - `d != 0`: when `R+0x19B == 0`, go to the next roster fighter (skip 3.2 and 3.3). Otherwise, for
        `S` = P0 then P1: `hit_confirm(S, R)` when either
        - `S+0x170 != 10` and `S+0x19D == 0`, or
        - `S+0x170 == 10`, `S+0x19D == 1` and `S+0x2E6 != R+0x2E6`.
   2. When `R+0x4C == 6`: `hit_confirm(R, P0)` if `P0+0x19D == 0`, else `hit_confirm(R, P1)`. Then, when
      `R+0x170 == 10`, for each roster fighter `Q` (`j = 0 .. n−1`, `j != i`), `hit_confirm(R, Q)` when all
      of these hold:
      - `Q+0x170 != 10`;
      - `Q+0x19B != 0` and `(s32)Q+0x6BC >= 1`;
      - `(u32 (Q+0xC0)+0x28) & 0x40000 == 0` (the current record's flags);
      - `R+0x2E6 != Q+0x2E6`.
   3. When `R+0x4C != 6`, nothing more for `R`.

## 2. The damage driver — `fn @ 0x1A6CA0()` (verified)

1. `n = fighter_count()`.
2. `P0+0x265 = 0`, `P1+0x265 = 0`, then `+0x265 = 0` for each roster fighter.
3. `P0+0x29A = P0+0x298 = 0`, the same for P1, then for each roster fighter (u16 stores).
4. `fighter_damage(P0)`, `fighter_damage(P1)`, then `fighter_damage(R)` for each roster fighter (§3).

`fighter_at(0)` is called once before each of the three roster loops.

## 3. Per fighter — `fn @ 0x1A5DA8(F)` (verified)

The 0xD0-byte frame holds a 12-byte effect record at `sp+0` (step 10). Locals: `A` (the attacker,
starts as `F+0x60`), `sum` (s32, starts 0), `hp0` (starts 0).

1. `base = damage_health_adjust(F)` (`0x1A46C0`). `F+0x27A = 0`.
2. For slot `i = 0, 1` (`S = F + 0x544 + 0x30·i`), when `S+0x28 != 0`: `A = u32 S+0`,
   `flow_classify_hit_slot(F, A, S)` (`0x1A4738`), `fighter_store_slot_damage(F, S)` (`0x1A4BD0`).
3. When `F+0x254 != 0`:
   1. `F+0x5A4 = fighter_pick_better_hit_slot(F)` (`0x1A4AA8`), then `copy_680_to_68c(F, A)` (`0x1B0D48`).
   2. `F+0x27E = 0` (u16).
   3. When `F+0x255 != 0`: `H = P0` if `P0+0x19D == 0`, else `P1`.
      `F+0x338 = u32 (u32 (moveset_record_alt(H, 0x8020) + 0x18) + 8)`.
      Otherwise: `F+0x338 = u32 (move_hit_condition(A, F, u32 A+0xC0) + 8)` (`0x1A4298`).
4. For slot `i = 0, 1`, when `S+0x28 != 0`:
   1. `A = u32 S+0`; `hit_apply_damage(F, A, S)` (`0x1A4858`); `fighter_store_slot_damage(F, S)`.
   2. `F+0x298 += u16 S+0x24` (u16 arithmetic). `sum += (s16) S+0x26`.
   3. When `sum == 0` and `A+0x197 != 0`: `F+0x27A = 1`.
   4. When `demo_active()`: `demo_throw_link(F, A)` (`0x1B2B40`); then, when `F+0x255 != 0`, `sum = 1`.
5. Health, only when `F+0x4C` is 0 or 6 (otherwise go to step 6 with `hp = F+0x6BC`):
   1. `hp0 = F+0x6BC`. `total = base + sum`.
   2. The damage is applied unless `u32@0x356074 != 0`, `u32@0x356084 != 0` or `flow_state() == 0x15`
      (`0x1BB590`). When applied: with `demo_active()`, `F+0x6BC −= total << 16` only when `F+0x6BC > 0`;
      without it, always.
   3. `F+0x29A = total` (u16); `F+0x298 += base` (u16).
   4. When `base != 0` or `sum != 0`: `fighter_copy_140_to_144_if_demo(F, A)` (`0x1B3DE0`).
   5. When `F+0x254 != 0`: `F+0x166 = sum` (u16).
   6. `F+0x164 += base` (u16). `hp = F+0x6BC`.
6. Clamp: when `hp < 0`, `F+0x6BC = 0` and `hp = 0`. Then, when `F+0x6C0 < hp`, `F+0x6BC = F+0x6C0` and
   `hp = F+0x6C0` (signed compares).
7. When `hp == 0` and `hp0 != 0`: `F+0x264 = 1` and `A+0x265 = 1`.
8. When `F+0x6BC <= 0`:
   1. When `u16 F+0x27E != 0xFFFF`: `F+0x27E += 1`; when the new value is ≥ 0x3C, `F+0x27C = 1`.
   2. When `u8 F+0x27D < 0x7F` and `(s16) F+0x29A != 0`: `F+0x27D += 1`.
9. When `F+0x264 != 0` and `u8 (u32 F+0x5A4)+0x2A != 0`: `F+0x256 = 0`, `F+0x257 = 1`.
10. When `F+0x4C` is 0 or 6 and `F+0x254 != 0`:
    - `demo_active()` and `F+0x255 != 0`: the record `{to_int(F+0xE00), to_int(F+0xE04), to_int(F+0xE08)}`
      (three s32, truncating conversions of the floats) at `sp+0`; `effect_request(2, sp)` (`0x23C178`).
      The record's bytes +0xC..+0x1F are not written (`frame_spine.md` §4.1: T4R writes zero there).
    - Otherwise: `hit_effects(F, u32 F+0x5A4, (s16) sum)` (§4).
    Then return.
11. When `F+0x4C` is 3, 4 or 5 and `F+0x254 != 0`: `fn @ 0x220EB0(A)`.

## 4. Hit effects — `fn @ 0x1A4510(F, S, d)` (verified)

`d` is sign-extended from 16 bits. `rec = S + 4`. The 0xC0-byte frame holds a matrix at `sp+0x10` and an
effect record at `sp+0x50`.

1. When `S+0x2B != 0` or `F+0x264 != 0` (a clean hit, or the KO hit):
   `m = max((s16) S+0x24, d)` (signed). `effect_request(0, rec)`, `effect_request(1, rec)`. When `m ≥ 0x15`:
   `fn @ 0x23BFF8((s16) (u32 F+0x60)+0x3C, rec)`, then `effect_request(2, rec)`. Then
   `flow_move_request(S)` (`0x1AC100`) and return.
2. Otherwise, when `S+0x29 != 0` (guarded): `effect_request(5, rec)`, `effect_request(6, rec)`,
   `flow_move_request(S)`, return.
3. Otherwise, when `S+0x2F != 0`:
   1. `v = ` the 16 bytes at `0x30A1B0` (a vector) at `sp+0`.
   2. `rot_y_transpose_write(sp+0x10, F+0x20)` (`0x1D6918`, the float at `F+0x20` in `$f12`), then
      `vec_mat_to(sp, sp+0x10, sp)` (`0x1D5750`).
   3. The 32 bytes `rec..rec+0x1F` are copied to `sp+0x50`. Then the s16 at `sp+0x60`, `+0x62`, `+0x64` are
      replaced by `to_int` of the floats at `sp+0`, `+4`, `+8` (truncating).
   4. `effect_request(7, sp+0x50)`, `effect_request(8, sp+0x50)`, `flow_move_request(S)`.
4. Otherwise nothing.

`effect_request` is `fn @ 0x23C178(kind, rec)`, not ported yet. It and `0x23BFF8` feed the round
object's event log (`frame_spine.md` §4.1).

## 5. Verification

- Diff tests in `tools/diffharness/diff_contact.cpp`, on the user's save states (`T4R_FIGHT_STATE`,
  skipped without one), with the fields above randomised. Unported callees run as the originals, nested,
  and all RAM below the stack is compared:
  - `contact_hit_pairs` (0x1A6DC0): `hit_confirm` is replaced by a logger on both sides, and the
    sequence of (attacker, defender) pairs is compared. A frame boundary has no live hit/hurt boxes, so
    the RAM comparison of `contact_hit_tests` alone would not see a wrong pair.
  - `contact_hit_tests` (0x1A6DC0, RAM), `contact_damage` (0x1A6CA0), `fighter_damage` (0x1A5DA8),
    `hit_effects` (0x1A4510).
  - Each was run against deliberately broken ports: the team check, a pair guard, the record-flag and
    health guards of the inner loop, the `+0x265` clear, the `+0x27D` / `+0x27E` limits, the 0x15 damage
    gate and the rotated s16 order were all caught. (2026-12-16, practice_mode and mid_fight2.)
- The whole frame, with a real hit: `T4R_FRAME_PAD="2000@0-35;80@36-39"` on `practice_mode`. P0 walks in
  and punches; at frame 46 P1 enters reaction 0x25A and its health drops 10813440 → 10485760. The port
  matches the original for 300 frames.
