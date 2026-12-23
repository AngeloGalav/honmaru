# Camera shot selector — fn @ 0x2172E0

The shot selector the camera director (`0x216928`, `docs/specs/camera_director.md`) runs as
`0x2172E0(A, B, flag)` with the two fighter pointers, flag 1 on the shot-build states
(`g ∈ {0,1,2}`) and 0 on the pad-2 state (`g == 3`). 1113 instructions, frame `0x1C0`. It
computes the camera yaw/pitch, places the camera around the fighter midpoint, keeps the
camera-block counters (`0x1CC98C0` family) and writes the final camera position/target pair to
the camera block and to `0x1CC9660`. Facts from `build/dis_2172E0_res.txt` (resolved
disassembly), read 2026-12-20; every delay slot below was checked against the raw words.

`A = a0` (→ `s7`), `B = a1` (→ `sp+0x9C`), `flag = a2` (→ `sp+0xA8`, mutable). `G = 0x1CC98C0`
(the camera block), `TBL = 0x2CA540` (the shot table). Fighter fields used: `s16@obj+0x3C`
(shot row index, via `flow_copy16_by_3c`), `u16@obj+0x168` (move id), `u8@A+0x19F`,
`s16@obj+0x14C`.

## 0. Frame layout (sp-relative)

| off | what |
| --- | --- |
| 0x00 | row A = `flow_copy16_by_3c(TBL, ·, A)` quad |
| 0x10 | row B = `flow_copy16_by_3c(TBL, ·, B)` quad |
| 0x20 | target source quad (slot-0 target or the `0x1CC98D0` copy) |
| 0x30 | position source quad (slot-0 position or the `0x1CC98C0` copy) |
| 0x40 | midpoint / lerped record |
| 0x50 | placement point (x, y, z, w) |
| 0x60 | q1 (normalized) |
| 0x70 | q2 (normalized; on the full path overwritten by q3n) |
| 0x80 | midpoint (simple path) / q3 (full path) |
| 0x90/0x94/0x98 | rot-offset x/y/z out words |
| 0x9C | B · 0xA0 atan2 yaw · 0xA4 yaw · 0xA8 flag |
| 0xAC | `&sp[0x10]` · 0xB0 `&sp[0x70]` · 0xB4/0xB8/0xBC `&sp[0x90/0x94/0x98]` |
| 0xC0 | −yaw · 0xC4 `&sp[0x20]` · 0xC8 `&sp[0x30]` · 0xCC `&sp[0x40]` · 0xD0 `&sp[0x50]` |
| 0xE0–0x1B0 | saved s0–s7, ra, fp, f20–f26 |

`gp` constants (`gp = 0x35CB70`), all read from RAM at run time:

| addr | value | used for |
| --- | --- | --- |
| 0x355564 | 0.06 | `f26` initial, `f26` reset |
| 0x355568/6C/70/78 | 1.13446 | the `cosf` threshold (≈65°) |
| 0x355574/7C | π | acos/angle scaling |
| 0x355580 | 0.261799 (15°) | the `cosf` threshold of the full path |
| 0x355584 | 2.6 | rate formula |
| 0x355588/8C | 5400 / 4500 | dist formula |
| 0x355590–0x3555B0 | π/32768 | 16-bit angle → radians |
| 0x3555B4 | 10430.4 | pitch atan2 → 16-bit turn |
| 0x3555B8 | 0.05 | pitch smoothing |
| 0x3555BC/C0 | 3750 / 3750 | ceiling gate |
| 0x3555C4 | 4.2 | ceiling rise |
| 0x3555C8 | −0.09 | layer-2 y term |
| 0x3555CC | 1.6 | move-21 weight multiplier |
| 0x3555D0 | 0.06 | `f26` reset (same value as 0x355564) |
| 0x3555D4/D8 | 0.003 / 0.002 | `f26` clamp toward `f1` |
| 0x356C38/3C | ±max float | floor sentinels |

## 1. Entry gates (always)

1. `f26 = f32@0x355564` (0.06). `jal flow_get_1cc9900` (the `sw a2 → sp+0xA8` is its delay
   slot). When `u32@0x1CC9900 != 0`: `u32 G[0x40] = G[0x40] − 1`.
2. `jal flow_get_1cc98fc`. When `u32@0x1CC98FC != 0`: `flag := 1` (`sp+0xA8 = 1`),
   `G[0x3C] = 0` (the `jal flow_set_1cc9900_5` delay slot), `u32@0x1CC9900 = 5`.
3. `flow_copy16_by_3c(sp+0x00, TBL, A)`; `flow_copy16_by_3c(sp+0x10, TBL, B)`;
   `sp+0xAC = &sp[0x10]`.
4. `sp+0xA0 = atan2_turn_16(Bx − Ax, Bz − Az)` (the `sw` rides the first `bnez` delay slot, so
   it happens on every path). `f12 = rowB.x − rowA.x`, `f13 = rowB.z − rowA.z`.
5. Path select: if `u32 TBL[0x288] != 0` → simple path. Else if `u32 TBL[0x1A8] != 0` → simple
   path. Else if `u32 TBL[0xC8] == 0` → **full path** (§3) with `v1 = u32 TBL[0x270]`. Else
   simple path. Both paths use `posPtr = &sp[0x30]` (`sp+0xC8`) and `tgtPtr = &sp[0x20]`
   (`sp+0xC4`).

## 2. Simple path (0x2173F0)

1. `camera_slot_10_copy(sp+0x30, 0)`; `camera_slot_640_copy(sp+0x20, 0)`;
   `flow_get_1cc9620_34(0)` (result dead).
2. Flag tweak: `t1 = flag`; when `((u32@0x2CA7B0 | u32@0x2CA6D0 | u32@0x2CA5F0) ^ 2) == 0`
   (i.e. the three words OR to exactly 2) `t1 = 1`; `sp+0xA8 = t1`.
3. `flow_midpoint_pair(TBL, sp+0x80, A, B, mode=1, doClamp=1)`.
4. `q1 = rowA − mid` at `sp+0x60`, `q2 = rowB − mid` at `sp+0x70`; zero `q1.y` (`sp+0x64`),
   zero `q2.y` (`sp+0x74`), `w = 1.0` at both `+0xC` (the second rides the first
   `normalize3_to` delay slot); normalize both in place. `f20 = dot3(q1n, q2n)` (horizontal
   dot).
5. Yaw block. Let `cosT = cosf(f32@0x355568)` etc. — the threshold float differs per branch
   (0x355568/6C/70/78, all 1.13446 shipped) and `acosT = acosf(f20)`.
   When `u8@A+0x19F == 0` (0x2174D4):
   - `f20 > 0`: if `cosf(0x355568) < f20`: `yaw = 0x11C7`. Else
     `yaw = 0x4000 − trunc(acosT · 65536 · 0.5 / π)` (π = `f32@0x355574`).
   - `f20 ≤ 0`: if `f20 < cosf(0x35556C)`: `yaw = 0x11C7`. Else
     `yaw = 0x4000 − trunc(acosT · 65536 · 0.5 / π)` (same formula via 0x217590).
   When `u8@A+0x19F != 0` (0x217554):
   - `f20 > 0`: if `cosf(0x355570) < f20`: `yaw = 0x91C7`. Else
     `yaw = 0xC000 − trunc(acosT · 65536 · 0.5 / π)`.
   - `f20 ≤ 0`: if `f20 < cosf(0x355578)`: `yaw = 0x6E39` (the `addiu v0, zero, 0x6E39` rides
     the `bc1t` delay slot at `0x2175DC`). Else
     `yaw = trunc(acosT · 65536 · 0.5 / π) + 0x4000` (note: **plus**; unreachable in practice —
     the shipped `cosf(0x355578)` is positive, so only NaN reaches it).
   Then `sp+0xA4 = yaw + sp+0xA0` (atan2 delta) — **not** masked to 16 bits.
6. → merge (§5).

## 3. Full path (0x217634)

1. Source select on `v1 = u32 TBL[0x270]` (the director tail reads the same field):
   - `v1 == 4`: `camera_slot_10_copy(sp+0x30, 0)`, `camera_slot_640_copy(sp+0x20, 0)`,
     `flow_get_1cc9620_34(0)` (dead).
   - else: `flow_copy_1cc98c0(sp+0x30)`; `flow_copy_1cc98d0(sp+0x20)`;
     `flow_get_f_1cc98e0()` (dead).
   Both: `sp+0xC8 = &sp[0x30]`, `sp+0xC4 = &sp[0x20]`.
2. `q1 = tgt − pos` at `sp+0x60`; `q2 = rowB − rowA` at `sp+0x70`; `q3 = rowA − rowB` at
   `sp+0x80`; zero the y and w words of all three (`sp+0x64/6C/74/7C/84/8C = 0` — the `0x84`
   zero rides the first `normalize3_to` delay slot, `0x8C` rides the second's… all before
   their callees). Then: `normalize3_to(q1, q1)`; `normalize3_to(q2, q2)`;
   **`normalize3_to(dst = sp+0x70, src = sp+0x80)`** — the third call's `a0` is still
   `sp+0x70`, so q3n **overwrites q2n** and `sp+0x80` stays the raw q3.
   `f20 = dot3(q1n, q3n)`; `f21 = dot3(q1n, q3raw)` (the second dot uses the un-normalized
   q3 — magnitude-dependent).
3. cos15 checks (`f22 = f32@0x355580 = 15°`, `cos15 = cosf(f22)`). `a3` is reloaded to
   `u16@A+0x168` on **every** route through this block — the `bc1tl` delay slot `0x217750` when
   the first gate passes, the plain-`bc1t` delay slot `0x217768` (runs always) when it fails —
   so the caller's a3 is dead and the move-19 hold (§3.5) always sees A's move id.
   - `f20 ≤ cos15` and `f21 ≤ cos15` and `u16@A+0x168 != 22` and `u16@B+0x168 != 22` and
     `u32 G[0x48] ≥ 60`: **flip test** — when `u8@A+0x19F == 1`: `sp+0xA0 += 0x8000`. No wrap
     test on this path. (Each gate `bc1tl`/`bc1t`/`beq` branches to the wrap test when its
     `>` form holds.)
   - otherwise: `a0 = wrap16(sp+0xA0 − G[0x2C])`; when `|a0| ≥ 0x7FFF − 0x3FFF` (the
     `addiu 0x3FFF; sltiu 0x7FFF` unsigned test: `unsigned(a0 + 0x3FFF) ≥ 0x7FFF`, i.e.
     `a0 ∉ [−16383, 16382]`): `sp+0xA0 += 0x8000`. The `u16@B+0x168 == 22` route branches to
     `0x2177A0` (past the `lui t1` at `0x21779C`) but its own delay slot `0x217780` sets `t1`
     anyway — the same wrap test.
   `wrap16` is the lui 0xFFFF/0x1 idiom: `a0 > 32768 → a0 −= 65536; a0 < −32768 → a0 += 65536`.
4. Rate limit (`t1 = sp+0xA0` — the load rides the `bc1f`/`b` delay slots, so it is set on
   every path):
   - `u32 G[0x48] < 60`: `rate = 0.0`.
   - else `f32 TBL[0x3C] > 800`: `rate = 1.0`.
   - else `rate = 1.0 + 2.6 · (1 − TBL[0x3C] / 800)` (2.6 = `f32@0x355584`).
   `rateInt = trunc(rate · 25 · 65536 / 360)` (rate ∈ [1, 3.6] → ≤ 15929; 1.0 → 4551 = 25°).
   `a0 = wrap16(t1 − G[0x2C])`: if `rateInt < a0`: `yaw = t1 − rateInt`; else if
   `a0 < −rateInt`: `yaw = t1 + rateInt`; else `yaw = G[0x2C]`.
5. Hold: when `TBL[0x3C] < 300` or `u16@A+0x168 == 19` (the reloaded a3) or `u16@B+0x168 == 19`:
   `yaw = G[0x2C]`. Then `sp+0xA4 = yaw & 0xFFFF`.
6. → merge (§5).

## 4. Merge (0x217994): `flag = sp+0xA8`; 0 → §6, else §5.

## 5. flag != 0 (0x21799C)

1. `flow_midpoint_pair(TBL, sp+0x40, A, B, 1, 1)`.
2. Initial distance `f21`: `TBL[0x38] < 2000` → 4000.0; else
   `(TBL[0x38] − 2000) · 4500 / 5400 + 4000` (0x35558C/88).
3. `yaw16 = sp+0xA4 & 0xFFFF`; `sy = yaw16 > 32767 ? float(yaw16 − 65536) : float(yaw16)`;
   `θ = sy · (π/32768)` (`f32@0x355590/94`). `sp+0x50 = midpoint quad`;
   `sp+0x50.x += f21·sinf(θ)`; `sp+0x50.z += f21·cosf(θ)` (the x store rides the `bnez` delay
   slot — always). `sp+0xC0 = −sp+0xA4`; `f20 = π/32768` (`f32@0x3555A0`).
4. Loop `s4 = 0,1` (two iterations):
   - `flow_lerp_pair_by_dist(TBL, dst = sp+0x40, target = sp+0x50, A, B, 1, 1)`;
   - `f21 = camera_shot_distance(TBL, M = sp+0x50, P = sp+0x40, A, B, fov = 50.0)`;
   - `sp+0x50 = sp+0x40` (the lerped record, `lq/sq` — the sq rides the `bnez` delay slot);
     `sp+0x50.x += f21·sinf(θ)`; `sp+0x58.z += f21·cosf(θ)` (both stores ride delay slots).
5. → tail (§7).

## 6. flag == 0 (0x217BD8)

1. `yaw16 = sp+0xA4 & 0xFFFF`; `flow_lerp_pair_by_dist(TBL, sp+0x40, sp+0x30, A, B, 1, 1)`;
   `f21 = camera_shot_distance(TBL, sp+0x30, sp+0x40, A, B, 50.0)`.
2. Same placement as §5.3 once (no loop): `sp+0x50 = sp+0x40` quad (delay slot),
   `.x += f21·sinf(θ)`, `.z += f21·cosf(θ)` (π/32768 from `f32@0x3555A4/AC`);
   `sp+0xC0 = −sp+0xA4`.
3. → tail (§7).

## 7. Common tail (0x217CFC)

1. Floor: when `u32@collision_off != 1`: `f1 = stage_max_height_floor_1_4(sp+0x50)` (the
   `mov.s f1, f0` rides the `b` delay slot); else `f1 = 0`.
   If `f1 == f32@0x356C38` (+max) **or** `f1 ≤ f32@0x356C3C` (−max): `f1 = f32 G[0x44]`;
   else `f32 G[0x44] = f1`.
2. Pitch: `f0 = atan2f(f1 + 1000.0 − sp+0x54, f21)` (`f13 = f21` is set before the jal,
   `f12 = f1 + 1000.0 − sp+0x54` rides the jal delay slot); `p = trunc(f0 · 10430.4)`
   (`f32@0x3555B4`); `a3 = wrap16(p & 0xFFFF)`; `a3 = negu(a3)` (integer); the `movz` fires when
   `slti a3, 0xAAB` is **false**, i.e. when `a3 ≥ 0xAAB`: `a3 = 0xAAA` — a **cap** at
   2730 ≈ 15°, not a floor (negative and small values pass through).
   - `flag != 0`: `u32 G[0x28] = a3`.
   - `flag == 0`: `G[0x28] = cvt_w(G[0x28] + (a3 − G[0x28]) · 0.05)` (`f32@0x3555B8`);
     `a3 = ` that value.
3. `flow_rot_offset_xyz(&sp[0x90], &sp[0x94], &sp[0x98], ax = a3, ay = the integer `negu` of the yaw (from `sp+0xC0`, not a float negate), facing = 0,
   h = f21)` (the `lw t0, 0xC0(sp)` is the jal's delay slot). `f22 = 0`.
4. Ceiling counter `G[0x30]` (`f20 = f32 TBL[0x38]`):
   - when `3750 < TBL[0x38]` (`f32@0x3555BC`) **and**
     `stage_layer_max_height(sp+0x50, 3) == −max` (`f32@0x356C3C`):
     `G[0x30] = min(G[0x30] + 1, 60)` (the `sw` rides the `bc1f` delay slot, then a `60` store
     replaces it when `G[0x30] + 1 ≥ 60`).
   - else: `G[0x30] = max(G[0x30] − 1, 0)`.
5. Layer-2 counter `G[0x34]`: when the collision word (`func_2155C0()`) `== 1`, or
   `stage_layer_max_height(rowA, 2) == −max`, or `stage_layer_max_height(rowB, 2) == −max`:
   `G[0x34] = max(G[0x34] − 1, 0)`; else `G[0x34] = min(G[0x34] + 1, 60)` (same delay-slot
   shape as `G[0x30]`).
6. Rise terms: `f23 = max(0, rise/15.5)`, `f24 = max(0, rise/4.2)` (`f32@0x3555C4`) where
   `rise = (G[0x30]/60) · (TBL[0x38] − 3750)` (only when `3750 < TBL[0x38]`, else both 0).
   Then `f23 = max(f23, G[0x34]·100/60·12)`, `f24 = max(f24, G[0x34]·100/60·(−0.09))`
   (`f32@0x3555C8`).
7. Yaw-diff energy: `d = wrap16(sp+0xA0 − G[0x2C])` (both directions, same idiom);
   `f1 = d > 0x11C7 ? float(d − 0x11C7) · 1.5 : 0` (`lui 0x3FC0` = 1.5 at `0x21811C`).
   - when `s16@A+0x14C == 0` and `s16@B+0x14C == 0`:
     - if `G[0x38] < f1`: when `G[0x38] < 780`: `G[0x38] = f1`; then if
       `f1 − G[0x38]_old > 15`: `G[0x38] = G[0x38]_old + 15` (the `swc1 f1` rides the
       `bc1fl` delay slot, so `f1` lands first on both sub-paths).
     - if `f1 < G[0x38]`: `G[0x38] = f1`; then if `G[0x38]_old − f1 > 5`:
       `G[0x38] = G[0x38]_old − 5`.
   - else (`s16@A+0x14C != 0` or `s16@B+0x14C != 0`): `G[0x38] = 0`; if `old > 5`:
     `G[0x38] = old − 5`.
   `f25 = f32 G[0x38]`; `f23 = max(f23, f25)`.
8. Final adjust: `sp+0x54 += f23`; `f0 = sp+0x44 + f24` (stored to `sp+0x44` by the
   `sub4_to` jal delay slot); `q = sp+0x50 − sp+0x40` (`vec::sub4_to(s6, sp+0x50, sp+0x40)`);
   `q = normalize3(q)`; `q = q · f21` (`quad_scale3`); `sp+0x50 = q + sp+0x40`
   (`add4_to`); `camera_quad_clamp(TBL, sp+0x50)`.
9. `f26` block — only when `flag == 0` (0x218290):
   - `f26 = max(f26, entry.f)` over the 7 entries at `0x317AB0` (u32 move id, f32 weight:
     21/0.09, 22/0.09, 14/0.18, 15/0.12, 16/0.09, 17/0.03, 18/0.015) whose id equals
     `u16@A+0x168` or `u16@B+0x168`.
   - when both move ids == 21: `f26 *= f32@0x3555CC` (1.6).
   - `f1 = f32 G[0x24]` rides the `beqz` delay slot at `0x21832C`, so it is loaded on **both**
     paths; only the `f26 = f32@0x3555D0` (0.06) reset at `0x218330` is gated on
     `u32 G[0x48] < 60`. (An earlier read called `f1` stale on the `≥ 60` path — the probe at
     `0x218334` shows it is `G[0x24]` there too.)
   - clamp: `f1 < f26 → f26 = f1 + 0.003`; `f26 < f1 → f26 = f1 − 0.002`
     (`f32@0x3555D4/D8`); equal → unchanged.
   - `camera_shot_blend(TBL, outA = s6, outB = sp+0x70, X = sp+0x50, Y = sp+0x40,
     Z = sp+0x30, W = sp+0x20, flag = 1, f12 = 0, f13 = 0, w = f26)` (the `t3 = 1` rides the
     jal delay slot); then `sp+0x50 = sp+0x60` (outA), `sp+0x40 = sp+0x70` (outB).
10. Stores (always): `flow_set_1cc98c0_quads_f(sp+0x50, sp+0x40, 50.0)`;
    `u32 G[0x2C] = sp+0xA4`; `flow_set_1cc9660_pair_word_f(sp+0x50, sp+0x40, w = 0,
    f = 50.0)` with `f32 G[0x24] = f26` riding its delay slot; when `u32 G[0x48] < 120`:
    `G[0x48] = G[0x48] + 1`. No return value.

## 7.1 Guest-frame side effects (the stale-stack contract)

The selector's frame bytes survive its return, and the still-unported `fn_0021B4B8` (frame
0x1E0, entered at sp 0x1FFFDD0 → base 0x1FFFBF0 on the director's stack; called from
`fn_002187B0` in the shot record's tail) reads several of them back as **float inputs**. The
port must leave the same bytes behind, byte for byte, or the unported consumer divides by a
stale zero and poisons the camera record (NaN at 0x2CA818/0x2CA848/0x1CC9668):

- The §7.1 floor callee `fn_002185D0` (frame 0x30, the jal 0x217D14, a0 = `[sp+0xD0]`) leaves
  its prologue saves: `sd s0` (= a0) at `[sp−0x30]`, `sd ra` (= 0x217D1C) at `[sp−0x20]`,
  `swc1 f20` at `[sp−0x10]`, `swc1 f21` at `[sp−0x08]`. The epilogue restores the registers
  but does not clear the slots. Probe-verified at the jal: sp 0x1FFFCB0, a0 = 0x1FFFD00,
  f20 = 0x367C0000, f21 = the distance (0x457A0000 on practice_mode).
- The §7 blend `fn_0021D9E0` (frame 0xA0, the jal 0x21838C, base = `sp−0xA0`) saves
  `f20..f24` at `[base+0x70..0x90]` (f23 at +0x88, f24 at +0x90) and `s0..s4`/`ra` at
  `[base+0x10..0x60]`. Its two `jal fn_0021CA58` (0x21DAE8/0x21DAFC, frame 0x20) leave the
  squared-difference quad at `[base−0x20..−0x14]` and the saved-ra pair 0x21DAF0/0x21DB04 at
  `[base−0x10]` — reproduced in `camera_shot_blend` (`core/fight/camera_shot_helpers.cpp`).
- Consumers in `fn_0021B4B8`: `[sp+0x10..0x18]` (0x1FFFC00–0x1FFFC08, the `fn_0021CA58`
  frame), `[sp+0xB0]` = 0x1FFFCA0 = the blend's **f24** save → `f13` (the `lwc1` 0x21B824),
  `[sp+0xB8]` = 0x1FFFCA8 = `fn_002185D0`'s **f21** save → `f15` (the `lwc1` 0x21B82C).
  `f13`/`f15` ride the `mul.s` 0x21B830/0x21B840 and the `div.s` chain 0x21B860–0x21B880;
  a zero divisor yields the NaN that lands at 0x2CA818 via the `swc1 f3, 0x68(s0)` 0x21BAB8.
- The port reproduces, at the call sites: `[sp−0x30]` = place + `[sp−0x2C]` = 0,
  `[sp−0x20]` = 0x217D1C + `[sp−0x1C]` = 0, `[sp−0x08]` = f21 (floor callee);
  `[sp−0x18]` = f23, `[sp−0x10]` = f24 (blend). `fn_002185D0`'s f20 save (`[sp−0x10]`) is
  overwritten by the blend's f24 save before any consumer, so it is not reproduced.
  Verified: `camera_director` PASS on every capture with the stack zeroed between the two
  runs (the diff test restores the full RAM, so the port cannot inherit the original's
  dirty stack).

## G-block fields written (0x1CC98C0 + off)

| off | meaning |
| --- | --- |
| 0x00/0x10 | final camera position / target quads |
| 0x20 | 50.0 |
| 0x24 | `f26` (move weight) |
| 0x28 | smoothed pitch (16-bit turn) |
| 0x2C | yaw (16-bit turn) |
| 0x30 | ceiling-block counter (±1, min 0, floor 60 on inc) |
| 0x34 | layer-2 counter (same shape) |
| 0x38 | yaw-diff energy (float) |
| 0x3C | 0 when `0x1CC98FC` was set |
| 0x40 | decrement when `0x1CC9900 != 0` |
| 0x44 | last valid floor height |
| 0x48 | shot-mode frame counter (inc to 120) |

## Traps found while decoding

- The third `normalize3_to` on the full path writes to `sp+0x70`, not `sp+0x80` (a0 is not
  reloaded) — q2n is overwritten by q3n and the second dot uses the raw q3.
- The rate-limit `t1 = yaw` load rides the `bc1f` delay slot at `0x217850`, so it runs on
  **both** rate paths (an earlier read called the >800 path's `t1` stale — it is not).
- The simple path stores `yaw + atan2delta` unmasked; only the full path masks `& 0xFFFF`.
- `f1 = G[0x24]` at the `f26` clamp rides the `beqz` delay slot `0x21832C` and is loaded on
  **both** `G[0x48]` paths; only the `f26 = 0.06` reset is gated (an earlier read called the
  `≥ 60` path's `f1` stale — it is not).
- The caller's `a3` is dead: the flip block reloads it to `u16@A+0x168` on every route
  (`0x217750`/`0x217768`), so the move-19 hold never sees the caller's value.
- The `G[0x38]` increase writes `f1` first via a delay slot, then overwrites with `old ± 15/5`
  when the gap is large — the net is `old + 15` / `old − 5`, not `f1`.

## Port

`t4r::fight::camera_shot_select(ram, a, b, flag, sp, call)` in
`core/fight/camera_shot_select.{h,cpp}`, dispatch entry `P(0x2172E0, 0x1C0, none, …)`;
`call` feeds the `flow_lerp_pair_by_dist`/`camera_shot_blend` NaN paths (0x298110). All
callees are ported. The port also reproduces the §7.1 guest-frame side effects at the floor
and blend call sites (the slots `fn_0021B4B8` consumes). Diff test `camera_shot_select`;
the §7.1 contract is verified by `camera_director` (full-stack restore, all captures).

## Mutant battery (34 mutants, 30 killed, 4 provably equivalent)

The battery flips one constant, comparison direction or delay-slot ride per mutant and
re-runs the diff test on `mid_fight` (plus `practice_mode`/`ko_match1` for the rare-path
ones). Killed: m01–m12, m14–m28, m31, m32, m34. The four survivors are provably
equivalent:

- **m13** (`rateInt < d` → `<=`): the branches differ only when `rateInt == d`; there the
  original stores `G[0x2C]` and the mutant `atan − rateInt ≡ G[0x2C] (mod 65536)`, and
  `yaw &= 0xFFFF` erases the difference (`rateInt ≥ 0` always, so the `d < −rateInt`
  else-if cannot fire instead).
- **m29** (`d − 0x11C7 > 0` → `>=`): at `d == 0x11C7` the taken side is
  `mul(from_int(0), 1.5) = +0.0 = 0u`, bit-identical to the not-taken `0u`.
- **m30** (weight loop `i < 7` → `6`): `f26 == 0.06f` at the loop (its only prior
  assignment) and entry 7 is `(18, 0.015f)`; `compare(0.06, 0.015) > 0` so the body never
  runs — dropping the iteration is a no-op (entry 6, `(17, 0.03f)`, is never applied
  either).
- **m33** (blend frame `sp − 0xA0` → `sp`): the blend's frame use is self-contained
  scratch in `[frame, frame + 0x10)` (sub → normalize → scale → read), its visible
  outputs (`out_a`/`out_b`, return) never touch the frame, both candidate frames sit above
  `kCompareEnd` (stack, not compared), and the caller's own slots start at `sp + 0x40` —
  no aliasing, no visible difference. **Caveat (2026-12-20):** equivalence holds only for
  this test's scope; in the director chain `fn_0021B4B8` consumes the blend's frame save
  slots (§7.1), so the frame choice does matter there — the `camera_director` diff test
  covers that contract.

The gate-equality scenarios (scen 5/6) needed a v-search because the EE multiply is not
IEEE: `mul(1.0, cos15) = cos15 − 1 ulp` (the carry-save tree drops a carry) while
`mul(cos15, 1.0)` is exact, so the dot chain `mul(v, 1.0)` → `mul(1.0, ·)` needs
`v = cos15 + 1 ulp` to land on `cos15` exactly.

