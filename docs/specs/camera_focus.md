# Camera focus slots — fn @ 0x1BA7A0 (+ fn @ 0x1BA670)

The per-frame camera focus assignment (2401 live hits): each fighter carries a view state object
at `u32 f+0xF0C` (view_probe.md); this routine decides which of them the camera *focuses* —
`slot+0x0C = 1` — up to per-round limits, and refreshes the view flag `slot+0x08` from a view
probe. Called from the contact list (`0x19A7B0`, frame_spine.md §5) — `core/fight/frame.cpp`
routes it through the dispatcher. Facts from the raw disassembly (read 2026-12-19; Ghidra's
dataflow agreed except where noted).

## 1. Globals and fields

| name | meaning |
| --- | --- |
| `u32@0x3560E0` | `fighter_count()` — the extra-fighter count (frame_data.md) |
| `u32@0x3560E4` | the demo-pass gate (fighter_setup.md §Tail: counter of active fighters) |
| `u32@0x3560E8` | the focus limit for the normal pass; `0x7FFFFFFF` selects the `0x1BA670` variant |
| `u32@0x3560EC` | the focus limit for the demo pass |
| `u32@0x3560F0` | the view gate — set to 1 here, cleared by round_flow.md's state handlers |
| `f32@0x35506C` / `f32@0x355070` | the probe height offset, normal / demo pass |
| `f32@0x3560F4` | the `0x1BA670` equality constant |
| `f32@0x357814` | the projection threshold (round config row, fighter_setup.md §Tail) |
| `0x1CC9800` | `camera_slot_ptr(1)` — camera slot 1's 4×4 matrix (camera.md §1) |
| `0x1CC9730` | `camera_slot_80_ptr(0)` — slot 0's +0x80 matrix |
| `u32 f+0x4C` | the fighter mode; "active" here means `0 < f+0x4C < 3` |
| `u32 f+0x50` | the move sub-state (`== 0xF` with flow 8 raises the probe) |
| `u8 f+0x19B` | the record-scan gate byte |
| `f+0x00/04/08` | the position (the probe point) |
| `f+0xE00..0E0F` | the root position quad (read with `lq`) |
| `slot = u32 f+0xF0C` | the view state object: `+0x04` copy of `+0x08`; `+0x08` view flag; `+0x0C` focus flag; `+0x50` projected height; `+0x58` demo y adjust |

`flow_get_357d5c()` = `0x197A98`; `demo_active()` = `0x25C028`; `view_point_test(point, m)` =
`0x201130` (view.h: transforms `{x,y,z,1}` by `m`, radius at `point+0x0C`; 0 outside, non-zero
inside/crossing); `vec_mat(out, m, in)` = `0x1D5750`.

## 2. fn @ 0x1BA7A0 — the main pass

Frame 0xC0. `ctx = camera_slot_ptr(1)`; `u32@0x3560F0 = 1` (the store is the branch delay slot —
always). Return when `fighter_count() == 0` (the `beqz` at 0x1BA7E8; a negative count falls
through and every loop's `blez` skips it).

**When `u32@0x3560E8 == 0x7FFFFFFF`** run fn @ 0x1BA670 (§3) instead of loops 1–4, then continue
at the demo gate.

**Normal pass** (limit `L = u32@0x3560E8`, counter `c` starts 0 — one `s3` shared by loops 2 and
4 — height base `f32@0x35506C`), four loops over `fighter_count()` fighters at
`fighter_at(0) + 0xF20·i` — each loop calls `fighter_at(0)` itself and does nothing when the
count ≤ 0. Loops 1–3 skip active fighters (`0 < f+0x4C < 3`), loop 4 too:

1. **View refresh.** `slot+0x04 = slot+0x08`. Build the probe quad at the stack:
   `(f+0x00, f+0x04 + h, f+0x08, height)` with `height = 1000.0` (`lui 0x447A`); when
   `flow_get_357d5c() == 8` **and** `u32 f+0x50 == 0xF`: `height = 2000.0` (`lui 0x44FA`) and
   `y = f+0x04 + f32@0x35506C`, then `y += 200.0` (`lui 0x4348`) — in that order. When
   `demo_active()`: `y += f32 slot+0x58`. Then `p = view_point_test(quad, ctx)`:
   - `p == 0` → `slot+0x08 = 0`;
   - else: `quad.w = 1.0`; `r = quad · camera_slot_80_ptr(0)` (out at `sp+0x10`);
     `slot+0x50 = r.w`; `slot+0x08 = (r.w < f32@0x357814) ? 1 : 0`.
2. **Count the already-focused.** While `c < L`: for inactive fighters with
   `slot+0x04 != 0 && slot+0x08 != 0 && slot+0x0C != 0` → `slot+0x0C = 1`, `c++`.
3. **Clear stale focus.** For inactive fighters: when `slot+0x08 == 0` → `slot+0x0C = 0`; then
   (as the original codes it, a no-op write) when `slot+0x04 != 0 && slot+0x08 != 0 &&
   slot+0x0C == 0` → `slot+0x0C = 0`.
4. **Assign new focus.** While `c < L`: for inactive fighters with `slot+0x04 == 0 &&
   slot+0x08 != 0 && slot+0x0C == 0` → `c++`, `slot+0x0C = 1` (the store is the limit test's
   delay slot — set even on the break); when `c` reaches `L` the loop **breaks out of the
   function's normal pass** (to the demo gate).

**Demo pass** — when `u32@0x3560E4 != 0`: the same four loops with the conditions inverted (only
**active** fighters), limit `L = u32@0x3560EC`, a separate counter `s5` (starts 0) and height
base `f32@0x355070`. Loop 4's limit break returns from the function. The gate's own return
(`beqz` 0x1BAB18) restores `ra` in its delay slot (0x1BAB1C) — a compiler quirk, plain return.

Ghidra notes: the `slot+0x08` compare branches are inverted in its output (the raw `bc1f` targets
give `slot+0x08 = (r.w < thr) ? 1 : 0`, not `>=`), and loop 3's second write is genuinely a
no-op in the machine code.

## 3. fn @ 0x1BA670 — the unlimited variant

Frame 0x80. Loop over the fighters (skips active ones):

- when `f32@0x357814 == f32@0x3560F4` → `slot+0x0C = 1`;
- else when `u32 f+0x4C == 6` and `u8 f+0x19B == 0` → `slot+0x0C = 0`;
- else: quad = `lq f+0xE00` with `quad.w = 1.0`; `r = quad · camera_slot_80_ptr(0)`;
  `slot+0x50 = r.w`; `slot+0x0C = (r.w < f32@0x357814) ? 1 : 0`.

No `view_point_test`, no limit counter.

## 4. Port

`t4r::fight::camera_focus_update(std::span<u8>)` (`core/fight/camera_focus.cpp`) covering both
functions (0x1BA670 is internal: only 0x1BA7A0 calls it), dispatch entry
`P(0x1BA7A0, 0xC0, none, "camera_focus_update", …)`. The callees are all ported
(`camera_slot_ptr`, `camera_slot_80_ptr`, `view_point_test`, `flow_get_357d5c`, `demo_active`,
`fighter_count`, `fighter_at`, `vec_mat`); the port calls them directly (they are leaves or
pure getters — no dispatcher round-trip needed). Declines when a `f+0xF0C` slot pointer resolves
outside main RAM.

## 5. Verification (2026-12-19)

- `diff_camera_focus`: the original vs the port on the mid_fight capture with the fighter modes,
  slot flags, limits, gates, height bases, threshold, equality constant, flow word and demo mode
  randomized (count shrunk to 0 sometimes so the early return's delay-slot store is covered).
  PASS, 1200 samples, 0 mismatches.
- Mutants: 11 of 13 killed (heights, the +200.0 add, the threshold compare, the `slot+0x04` copy,
  the equality and mode-6 paths, the demo y adjust, the gate delay slot, the flow-8 test, the
  stale-clear write, the demo height base). Two equivalent survivors, both provably redundant in
  the machine code: loop 2's `slot+0x04`/`slot+0x08` tests are interchangeable (loop 1 just made
  them equal), and loop 4's limit `break` is redundant (every later iteration hits the
  top-of-loop `c < limit` continue).
