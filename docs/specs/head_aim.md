# Head aim, eye look-at and arm IK — `0x18B5E8`

**Status: ported 2026-12-07, bit-exact.** `core/fight/headaim.cpp` reproduces the routine; the frame
spine (`tools/diffharness/diff_frame.cpp`, `--test fight_frame_spine` over `build/mid_fight_mem.bin`)
passes 30 frames with zero whole-RAM mismatches, and the per-call probe (`T4R_HEADAIM_DIFF=1`) shows
no RAM diff. §11 holds the corrections found at port time; where §2–§9 and §11 disagree, §11 wins.
Statements are **verified** by reading `build/re/disasm.s` (`fn_0018B5E8`, `0x18B5E8..0x18CAF4`,
1350 instructions) or by instruction trace unless marked **inferred**.

## 1. Identity

- `0x18B5E8(f)` — one argument, the fighter. Called once per fighter per frame from `0x183170`
  (the per-fighter visual step) at `0x18333C`, right after the bone-matrix pass (`0x1D5990` per
  bone) and before `0x1A8F70`. The return value is not used by the caller.
- It adjusts **pose only**: the per-slot aim state (§3), the fighter's `f+0x78` float, and the
  character rig's head/eye/arm bones. Nothing it writes feeds the fight logic (the spine runs the
  original here and stays bit-exact).
- `$fp` (callee-saved, the rig base throughout) = `lw(lw f+0xF08 + 0x18C)` — the character's rig
  object. Bone slots live at `$fp+0x40 … $fp+0xBB0`; each bone's world matrix is at `bone+0x40`
  (the `0x1D57C0` transform calls all pass `lw $fp+X + 0x40`).

## 2. Prologue facts (`0x18B5E8..0x18B730`)

- `slot = s16 f+0x3C` (the side/character index, 0 or 1). All per-slot state (§3) is indexed
  `slot * 4` from `0x357B28`.
- `flow = 0x1BB590()` (the game flow word). A local flag `s1` = 1 when flow ∈ {4, 5, 6, 8, 9,
  0xE, 0xF, 0x10, 0x12, 0x13, 0x14, 0x18}, else 0. `s1` gates the whole aim update: with `s1 = 0`
  the function skips to the tail (state counters still tick down).
- `notLive = 0x1A8F70() > 0` (paused/replay). Held in `sp+0x180`; several blocks take a reduced
  path when it is set (they skip the demo-only bookkeeping).
- The **aim target point** (a 16-byte vector at `sp+0x20`) is picked once:
  - demo (`0x25C028()` true) and `0x25C0F0(lw f+0x68) == 0` and `lw f+0x68 != 0` and
    `0 < u32 (lw f+0x68)+0x4C < 8`: target = the demo fighter's `lq +0xE00` (its position) with
    the third component raised by 400.0;
  - otherwise: target = `lq(lw(lw(0x1827F8(f) object)+0xF08 rig)+0x18C … +0x220)` — i.e. the
    opponent's rig head point (`0x1827F8(f)` is the per-side opponent pointer, `move_setup.md` §).
- A second point `sp+0x70` = the 16-byte point returned by `0x1D5990(sp+0x40, $fp+0x1B0)` (the
  fighter's own head bone). The `add.s` pair at `0x18B750..0x18B76C` is dead: the store is
  overwritten by the transform's delay-slot store.
- `0x182A28(f, $fp, sp+0x40)` returns the smoothed eye/face point (`sp+0x30`).

## 3. Per-slot state block, `0x357B28 + slot*4` (stride 4 words each field)

All fields are arrays indexed by `slot << 2` from the gp base. Verified uses:

| Address | Type | Use |
| --- | --- | --- |
| `0x357B28` | s32 | hit-tracking countdown. Set to 6 when a hit reaction is active (`0x18C0AC`, `0x18C5EC`); decremented by 2 per frame and clamped at 0 (`0x18B9AC..0x18B9CC`); read as "> 0 → keep tracking" (`0x18C108`, `0x18C55C`, `0x18CA8C`). `0x18B260` divides it by 6.0 as a blend weight. |
| `0x357B30`, `0x357B38` | f32 pair | third smoothing block's (yaw, pitch) current values |
| `0x357B40` | s32 | third block's direction code (1..4), only overwritten while the stored value < 3 |
| `0x357B48`, `0x357B50` | f32 pair | second smoothing block's (yaw, pitch) current values |
| `0x357B58` | s32 | second block's direction code (1..4), same < 3 guard |
| `0x357B60` | f32 | angle fed to `0x252B88` (quaternion from axis) at `0x18BABC` |
| `0x357B68` | s32 | countdown decremented by 1 at `0x18BBB0` when the head is being re-aimed |
| `0x357B70` | f32 | the arm target angle written at `0x18BDF0` |
| `0x357B78` | f32 | blend rate multiplied into the arm delta (`0x18C208`, `0x18C738`) |
| `0x357B80` | s32 | first smoothing block's direction code (1..4), same < 3 guard |
| `0x357B88`, `0x357B90` | f32 pair | head yaw: wrapped (target − `f+0x7E` yaw) and its previous value |
| `0x357B98`, `0x357BA0` | f32 pair | head pitch: `asin(−rig+0x174)` and its previous value |

- `0x357BA8` is **not** per-slot: a global "aim override" flag. This function clears it on every
  full exit (`0x18CAE8`); `0x18CAF8(a0)` (a two-instruction setter called from `0x198DD0`,
  `0x1AD968`, `0x20DE20`) sets it. When non-zero, the smoothing blocks skip the "snap when the
  target jumped" early-outs (`0x18C3DC`, `0x18C908`, `0x18C08C`, `0x18C5C0`).

## 4. Head aim (`0x18B79C..0x18B828`, non-demo path)

- yaw target = `atan2f($fp+0x170, $fp+0x178)`; store `wrap(yaw − cvt(s16 f+0x7E))` into
  `0x357B90` and `wrap(that − previous)` into `0x357B88` (`0x251940` = wrap to [−π, π]).
- pitch target = `asin(−$fp+0x174)` (`0x297DA8`); same previous-difference pattern into
  `0x357BA0` / `0x357B98`.
- The demo path (`0x18B838..0x18B828` via `s1`-true) instead derives the target from the move
  record: `lw f+0xC0` (record) with flag word `+0x28 & 0x2000_0000`, `lw f+0x6BC > 0`,
  `u8 rec+0x30`, `s16 f+0x94` vs `u8 rec+0x31` and `u8 rec+0x1C − 0x11` / `− 0x7` windows — the
  same record-window idiom as the wall reaction (`juggle_walls.md` §5.7). A demo-only extra gate
  `0x25C570()` and `0x25C020()+0x1DD4 <= 0x79` force the flag off on stage 12 (`0x18B8C8..0x18B8F4`; corrected 2026-12-22, test `force_waves`).

## 5. The three smoothing / direction-code blocks

Three near-identical blocks smooth a (yaw, pitch) pair toward the target and classify the
direction into a code 1..4 (front/back/left/right):

1. **Arm block** `0x18BCD0..0x18BE5C` — atan2 of the target offset, thresholds `0x355C34/0x355C38`
   (∓160°) for the code; writes `0x357B70` (target angle), smooths `0x357B70`'s stored value with
   rate `min(rate, 1)` (rate from `0x357B78`… inferred), writes the code to `0x357B80` only while
   the stored code < 3.
2. **Head block** `0x18C0D8..0x18C550` — two atan2 calls (the second with `sqrt` of the squared
   horizontal distance in the delay slot — that `sqrt.s` result is overwritten by the atan2 return
   and is dead), thresholds `0x355C40..0x355C4C` (∓160° twice), pitch clamps `0x355C50..0x355C5C`
   (±40°) and `0x355C60..0x355C68` (+5°, −32.5°, +15°), smooths `0x357B48/0x357B50`, code to
   `0x357B58`.
3. **Torso/second block** `0x18C5A0..0x18CA78` — same shape with thresholds `0x355C6C..0x355C78`
   and clamps `0x355C7C..0x355C94`, smoothing `0x357B30/0x357B38`, code to `0x357B40`.

Each block ends by calling the rig setter for its pair: `0x18B260(bone, slot, yaw, pitch)` or
`0x18B320(bone, slot, yaw, pitch)` (see §7), and re-reads the stored pair to feed the next frame.

## 6. Constants and tables

- Tuning floats `0x355C0C..0x355C94` (values from `build/mid_fight_mem.bin`): π/2 (`0x355C0C`,
  `0x355C30`), π/6, −π/6, π/12, 10° (`0x355C10..0x355C1C`), ε = 9.587380e−05 (`0x355C20`,
  `0x355C28`, `0x355C2C`, `0x355C3C`), √2/2 (`0x355C24`), ∓160° = ∓2.792527 (the direction-code
  thresholds), ±40° = ±0.698132 (pitch clamps), +5° = 0.087266, −32.5° = −0.567232,
  +15° = 0.261799 (pitch offsets).
- Per-character arm floats at `0x2D8270 + 20 * slot` (pair, stride 20): passed as `f12`/`f13` to
  the two `0x186D78` bone-twist calls (`0x18BF94`, `0x18BFF8`).
- Per-slot clamp pair at `0x1D42760 + 8 * slot` (`+0x00`, `+0x04`): the min/max offsets subtracted
  from the arm angle at `0x18BDA4..0x18BDD4`.
- Global vectors (8-byte loads) at `0x32A1A0`, `0x32A1A8` (used at `0x18B9D8`) and `0x32A1C0`,
  `0x32A1C8` (used at `0x18BB84`). **Verified 2026-12-07:** fixed constants, not camera —
  `0x32A1A0 = (0, 1000, 0, 1)` and `0x32A1C0 = (0, 0, 2000, 1)`.

## 7. Callee map

| Address | Role (known from) |
| --- | --- |
| `0x1D57C0(dst, bone+0x40, src)` | matrix·row transform (`juggle_walls.md` §) |
| `0x1D5990`, `0x1D5750`, `0x1D4D38`, `0x1D4CF8`, `0x1D4D18`, `0x1D4E90`, `0x1D4F58`, `0x1D58A8`, `0x1D58F0` | vector/matrix helpers (`juggle_walls.md` §matrix helpers) |
| `0x1D6918(dst, rad)` | Y-rotation matrix (`juggle_walls.md`) |
| `0x252B88`, `0x252C28`, `0x252D38`, `0x252FE0`, `0x252F28` | quaternion helpers (`juggle_walls.md`, `move_setup.md`) |
| `0x251940` | wrap angle to [−π, π] |
| `0x297EA8` | atan2f (`sdk_libm.md`) |
| `0x297DA8` | asinf (`juggle_walls.md`) |
| `0x2A23C4` | memset |
| `0x186D78` | bone twist leaf (spine port exists) |
| `0x18DE08`, `0x18DCC0` | local-matrix-from-world helpers (`juggle_walls.md`) |
| `0x18B260(bone, slot, yaw, pitch)` | build a quaternion from (yaw, pitch), blend it toward the bone by `state0x357B28/6.0`, write the bone matrix (`0x252C28`) |
| `0x18B320(bone, slot, yaw, pitch)` | same via Y/X rotation matrices (`0x1D6918`, `0x1D5CD0`) and π/2 (`0x355C0C`) |
| `0x1827F8`, `0x182A28` | opponent pointer, eye point smoothing (`move_setup.md`) |
| `0x1A8F70`, `0x25C028`, `0x25C020`, `0x25C0F0`, `0x25C570`, `0x197A98`, `0x1BB590` | flow/demo gates (`ai.md`, `frame_data.md`) |

## 8. What it writes

- The §3 state block, and `0x357BA8 = 0` on every full exit.
- `f+0x78` (f32): the final head yaw written at `0x18C074`.
- Rig bones via `0x18B260`/`0x18B320` (head/eye slots `$fp+0x1B0`, `$fp+0x240` region) and via the
  arm IK block (`$fp+0x790..0xBB0` bone slots, `0x1D57C0`/`0x186D78`/`0x18DE08`/`0x1D58F0`).

## 9. Reading traps already found

- `460D0344` is `sqrt.s $f0, $f13` (the EE puts the source in the `ft` field with the precision
  bit; Rabbitizer prints it as `c1`); in both blocks it sits in the delay slot of an `atan2` call
  whose return overwrites `f0` — dead code.
- The `add.s` at `0x18B750..0x18B76C` is dead (§2).
- The direction-code stores are guarded by "stored code < 3" (`slti`/`bnel`), so a code of 3 or 4
  latches until the countdown path resets it.

## 11. Port-time corrections (2026-12-07, verified by instruction trace and bit-exact diff)

- **Structure order** (trace-verified): prologue `0x18B5E8..0x18B78C` (`sp+0x170 = f`, `sp+0x174 =
  slot`, `sp+0x180 = pause` — stored in the `jal 0x1A8F70` delay slot; eye/mat/FK block, the FK
  `0x182A28(f, $fp)` result quad lands at `sp+0x30` via the call's delay-slot copy); the **angle
  block `0x18B790..0x18B830` runs only when not paused** (the §4 yaw/pitch stores); the **flag
  block `0x18B834..` runs on both paths** (not demo-only as §4 read it): it computes the track flag
  → `sp+0x178` and the second flag → `sp+0x17C`. `sp+0x17C` is zeroed at `0x18B904` on every path —
  the `sw $v0, 0x17C($sp)` at `0x18B82C` is dead (delay slot of a taken branch).
- **Track-off targets** (`0x18B9D0..`): `sp+0x10 = vec_mat(fp+0x1F0 copy, (0, 1000, 0, 1))` and
  `sp+0x20 = vec_mat(fp+0x280 copy, (1000, 0, 0, 1))` (the vector starts as the `0x32A1A0` quad,
  word 1 zeroed at `0x18BA30`, word 0 set to 1000.0 in the copy's delay slot). The countdown
  `0x357B28`: the `-2` at `0x18B9B8` is followed by the `bltzl` delay-slot store of 0 — **always
  0** when not paused.
- **The eye-row clobber (the trap that hid the last diff):** `0x1D5990` copies 64 bytes, so the
  source matrix's fourth quad lands at `sp+0x70..0x7F` — the eye row. The original then puts the
  FK quad back at `sp+0x70` (`sq` at `0x18BA14`, and in the `jal 0x1D5750` delay slot at
  `0x18BA50`) **before the callee reads the matrix**, so both track-off `vec_mat`s use the matrix
  with its translation row replaced by the eye point (`sp+0x30`). The port must mirror this.
- **`0x1D5750(a0, a1, a2)`**: `a0 = v·M` with `M = [a1]`, `v = [a2]` — `r_l = Σ_j v_j·M[j][l]`,
  i.e. the matrix rows are the basis vectors (column-major style), not `M·v`.
  **`0x1D57C0(a0, a1, a2)`**: `a0 = [a2] × [a1]` row-major (VU0 `vmulax/vmadd*`, all 64 bytes).
- **Bone-chain pointers**: the rig's parent pointers make the FK chain self-referential:
  `[fp+0x110] = fp`, `[fp+0x1A0] = fp+0x90`, `[fp+0x2C0] = fp+0x1B0`, … so the FK writes
  `fp+0xD0 = [fp+0x90]·[fp+0x40]`, `fp+0x160 = [fp+0x120]·[fp+0xD0]`, `fp+0x1F0 =
  [fp+0x1B0]·[fp+0x160]`, `fp+0x280 = [fp+0x240]·[fp+0x1F0]`. The head quaternion chain
  (`0x18BE60..`) rewrites `fp` (`quat_axis((0,-1,0), 0x357B70) · mat_quat(fp) → 0x252C28`) and
  then recomputes the same chain — so `fp+0xD0 = [fp+0x90]·bone(0x110)`, **not** `[fp]·bone(0x110)`
  (only `fp+0x40` uses the new root).
- **Stage blocks**: stage 1 (`0x18C0D0..`) uses target `sp+0x10`, matrix `sp+0x40` = `fp+0x160`
  copy (loaded at `0x18C070`), eye `sp+0x70` = FK quad; `cd ≤ 0` takes the raw path (`0x18C508`)
  which stores `0x357B48/50/58` unconditionally and skips the setter; the force path sets
  `0x357B28 = 6`, rate 1.0, gate 1; the normal rate is 0.125. Stage 2 (`0x18C59C..`) mirrors it
  with target `sp+0x20`, stored `0x357B30/38/40`, setter `0x18B320`, bone `fp+0x240`.
- The §5 block list maps to: arm block = `0x18BCD0..` (writes `0x357B70/78/80`), head block =
  stage 1 (`0x357B48/50/58`), torso block = stage 2 (`0x357B30/38/40`).

## 12. Port

- `core/fight/headaim.cpp` (`t4r::fight::head_aim`), hooks struct `HeadAimHooks` (one `call` hook;
  nested callees: `0x182A28`, `0x1D6918`, `0x18DE08`, `0x251940`, `0x297DA8`, `0x297EA8`; the rest
  are reimplemented from `vec4.h` helpers). The scratch is the original's frame (`caller sp −
  0x270`) because `sp+0x178` carries the track flag between frames through the stack.
- Diff probe: `T4R_HEADAIM_DIFF=1` runs original and port per call and prints every RAM word diff
  plus the frame-slot and rig-matrix dumps.
