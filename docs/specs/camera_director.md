# Camera director — fn @ 0x216928

The per-frame camera director (2401 live hits), called from the movement phase as `0x216928(A, B)`
with the two fighter pointers (callers `0x199A84`, `0x19A614/6C4/708`; the return value is unused).
Frame 0x90. It works on the camera flow table `0x2CA540` (camera.md §6) and may overwrite the
camera position at `0x1CC9660`. Facts from the raw disassembly (read 2026-12-19, 164 instructions).

## 1. Prologue (always, in this order)

1. `s3 = (flow_mode() ^ 6) == 0 ? 1 : (s32)u32@0x2A8BF8` — `flow_mode` is u32@0x357D38
   (main_loop.md); `0x2A8BF8` is the demo mode word.
2. `flow_cam_floor_by_side(0x2CA540, A)` then `(…, B)` (0x21D788, ported).
3. `flow_cam_record_write(0x2CA540, A)` then `(…, B)` (0x21D548, ported).
4. `flow_set_38_dist_3d(0x2CA540, A, B)` (0x21D868), `flow_set_3c_dist_xz` (0x21D8D0),
   `flow_set_40_abs_dy` (0x21D938) — all ported (camera.md §6).

## 2. Shot selection — only when `0 ≤ s3 ≤ 10`

`g = flow_get_1cc9620()` (0x1CC9620, ported):

- `g ∈ {0, 1, 2}`: `0x216880(A, B)`; `obj_store_0_call_218460_gate(0x2CA540, 0)` (0x21F500,
  ported); `flow_set_1cc9620(g + 1)`; `0x2172E0(A, B, 1)`; `0x21E678(0x2CA540, A, B)`.
- `g == 3`: when `pad_active_p2()` (u32@0x357D8C) first `0x2172E0(A, B, 0)`; then
  `0x21E678(0x2CA540, A, B)`.
- `g < 0` or `g ≥ 4`: nothing.

`s3 > 10` or `s3 < 0`: no shot selection — the tail still runs (`beqz` at 0x2169DC and `bltzl` at
0x2169E4 both branch to the tail; the `bltzl` delay slot is a plain `lw`, no trap).

## 3. Tail — the position overwrite (always reached)

`m = u32@(tbl + 0x270)` and `q = u32@(tbl + 0x274)` — camera flow table fields (meaning
**unknown**); `m` is reloaded on every path (0x2169E8/0x216A14/0x216A2C/0x216AEC), so a prologue
callee that rewrites the field mid-run does feed the tail. `F = flow_get_357d5c()` (0x197A98 =
`u32@0x357D5C`) is called for its return; `q` is read through the `jal`'s delay slot
(`lw $s2, 4($v0)` with the pre-call `$v0 = tbl + 0x270`); `w = u32@collision_off_addr()`
= u32@0x356C08 (stage_floor.md). The flag nest (0x216B0C–0x216B64, `$v1` = write flag) is ported
literally — it does not reduce to a short formula (the raw word at 0x216B2C is `bne`, and the
0x216B58 `beqz` delay slot sets the flag on the fall-through). With *F win* = `F ∈ {12..15}`:

- `w == 1` or `m ∈ {9, 10}`: no write.
- `m ≠ 7`: write ⟺ not *F win*.
- `m == 7`: write ⟺ (`q == 1` and `F == 10`) or (`q == 0` and `F ≠ 6` and not *F win*) or
  (`q ∉ {0, 1, 7}` and not *F win*).

So in a normal fight (`w = 0`, table fields off the special values) the overwrite runs every
frame — the director's position lands at `0x1CC9660` (camera.md §2.1).

When writing: `camera_slot_660_copy(sp, 0)` (copies `0x1CC9660` → `sp`); `0x21DDA8(0x2CA540, sp)`
(modifies the quad at `sp`); then the `lq`/`sq` pair copies `sp[0..16)` → `0x1CC9660`.
The meaning of `m`/`q` (the table fields `tbl + 0x270` / `tbl + 0x274`) is **unknown**.

## 4. Callees through the hook

| addr | args | size | role |
| --- | --- | --- | --- |
| `0x216880` | `(A, B)` | 164 B | pre-shot touch (unknown) — still unported |
| `0x2172E0` | `(A, B, flag)` | 4452 B | the shot selector — ported (`docs/specs/camera_shot_select.md`) |
| `0x21E678` | `(tbl, A, B)` | 532 B | camera shot record — ported (`docs/specs/camera_shot_record.md`) |
| `0x21DDA8` | `(tbl, quad)` | 180 B | camera height clamp — ported (`docs/specs/camera_height.md`) |

The ported ones dispatch to their ports; everything still unported below them (0x216880,
`fn_002187B0`, `fn_0021B4B8`, `fn_0021F050`, `fn_002185D0`, …) runs as original code through
the same hook.

## 5. Port and verification

`t4r::fight::camera_director(ram, a, b, sp, call)` (`core/fight/camera_director.cpp`), dispatch
entry `P(0x216928, 0x90, none, …)`. The ported callees are called
directly (`flow_cam_floor_by_side` gets `sp − 0x40`, its original frame below the director's);
the unported ones go through the `call` hook. Diff test `camera_director`
(`tools/diffharness/diff_camera_director.cpp`): the original vs the port on the user's fight
captures with the demo word, mode word, `0x1CC9620`, pad-2 word, collision-off word, flow word
and the table fields `+0x270/+0x274` randomized; the hook callees run as original code in the
interpreter (`call_nested`). The test restores the **full** RAM (stack included) between the
two runs, so the port cannot inherit the original run's dirty guest stack — the stale-stack
contract of `docs/specs/camera_shot_select.md` §7.1 is part of what this test verifies.

- **2026-12-20 fix:** the first port dropped the §2 `0x21F500(tbl, 0)` call (it was listed in
  §2 but never emitted). Invisible on captures where `tbl+0` is already 0; `tekken_force`
  enters with `tbl+0 = 2`, and the shot record's `mode == 0` tail gate depends on the clear
  (without it the record skips its tail and 8 table words diverge). The port now calls
  `obj_store_0_call_218460_gate(ram, kTbl, 0, call)` between `0x216880` and
  `flow_set_1cc9620`, matching the original's order (the jal 0x216A40).
- **Verified 2026-12-20:** PASS 1200 samples on every capture (all 19 fight captures plus the
  menu captures at 0 samples), including `tekken_force` after the two stale-stack frame-save
  reproductions in the selector port (`fn_002185D0`'s f21 slot, the blend's f23/f24 slots).
