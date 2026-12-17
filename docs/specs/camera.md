# Camera: slots, view matrix, projection (J5)

Status: **verified on two captures** - `build/mid_fight_mem.bin` (fight, camera far from origin) and
`build/pcsx2_dump/eeMemory.bin` (the `fight4.p2s` save state). Each fact is marked **verified** (with how),
**inferred** or **unknown**. Scratch probes: `build/cam1.py`…`cam6.py` (gitignored).

## 1. Camera slots (verified)

`fn_00216640(slot)` returns `0x1CC96B0 + slot * 0x150` (27 callers; ported: `camera_slot_ptr`,
diff test `camera_slot_ptr`); `fn_00216658(slot)` returns `0x1CC96F0 + slot * 0x150` — the
slot+0x40 focal-length field (ported: `camera_slot_focal_ptr`, diff test
`camera_slot_focal_ptr`), and `fn_00216670(slot)` returns `0x1CC9730 + slot * 0x150` — slot+0x80
(meaning unknown; ported: `camera_slot_80_ptr`, diff test `camera_slot_80_ptr`). Slot 1 (`0x1CC9800`) is the matrix the
view-volume culler and the renderer use (`view_probe.md`); slot 0 is a second camera (in the attract save
state both slots hold the same camera).

Slot layout (floats unless noted), from the two captures:

| Off | Meaning | mid_fight (slot 1) |
|---|---|---|
| +0x00..+0x2F | 3×3 rotation, rows at +0x00, +0x10, +0x20 (row 2 = forward, row 1 = view-**down**: world up maps to negative view y, verified from the fight4 top plane §3) | orthonormal |
| +0x30 | translation row `(x, y, z, 1)` = `C·M` (so the camera position maps to 0) | |
| +0x40 | focal length in pixels, x: `fx = 320 / tan(fov_x/2)` | 853.92291 |
| +0x54 | focal length in pixels, y: `fy = 224 / tan(fov_y/2)` | 796.99469 |
| +0x60, +0x64 | 2048.0, 2048.0 (same in every capture): P row 2 `.xy`, the GS primitive-space centre (stage_vertex_pipeline.md §3) | 2048, 2048 |
| +0x68 | −66.73625 (same in every capture): P row 2 `.z`, the depth offset in `Z = K/w − 66.73625` | −66.73625 |
| +0x6C | 1.0 | 1.0 |
| +0xD0 | camera world position `C` | (−3959.27, 1515.85, −19000.83) |
| +0xE0 | look-at target `T` | (−5979.78, 1532.87, −15548.70) |

Verified: `C·M = 0` (translation row is `C·M`); row 2 = `normalize(T − C)`; `|T − C|` ≈ the camera distance
(≈ 4000 mid_fight).

## 2. Per-frame flow (verified from callers and stores)

1. **Director** `fn_00216928(a0 = 0x2CA540 block, a1)` runs each fight frame (called at `0x199A84`,
   `0x19A614/6C4/708`); it works on the state block at `0x2CA540` and its tail `sq`s the chosen camera
   **position to `0x1CC9660`** and **target to `0x1CC9670`** (both `(x, y, z, 1)`).
   `fn_002166E0` (getter of the same block) is called by `fn_00216928` and by the `fn_00218xxx/00219xxx/0021Axxx`
   director family - the shot-selection code. State-block fields are only partly mapped (§6).
2. **View builder** `fn_00216BB8` runs right after (called at `0x199AAC`; also `0x198DD0`, and from
   `fn_001FD1E0` in the cutscene/replay path). Working block `0x1CC9620` (its first word is set by
   `fn 0x216810`, ported: `flow_set_1cc9620`, diff test `flow_set_1cc9620`; the round flow writes 2
   or 0 there; getter `fn 0x216820`, ported: `flow_get_1cc9620`, diff test `flow_get_1cc9620`):
   copies `0x1CC9660 → +0x10` (pos) and `0x1CC9670 → +0x20` (target), copies an int/float pair
   `+0x60/+0x64 → +0x30/+0x34`, forces both `w` fields to 1.0, computes distance and angles
   (`atanf` `0x2976E0`, `cosf` `0x297C20`), writes a result float at `+0x70` (`0x1CC9690`; getter
`fn 0x216688(i)` reads `f32@(0x1CC9620 + 0x150·i + 0x70)` — ported: `camera_result_float`, diff
test `camera_result_float`), and builds the
   slot matrix (it calls `fn_00216640` for the slot pointer and `fn_00216768`).
3. The **view volume** block at `0x2C66A0` is refreshed with the view matrix and frustum planes (§3).
   Which function writes it is **unknown** (candidate: `fn_00216BB8`'s callees).
4. `fn 0x216FA0` sets `0x1CC98FC` to 1 and returns 1 (ported: `flow_set_1cc98fc_1`, diff test
   `flow_set_1cc98fc_1`; meaning unknown), `fn 0x216FB0` sets `0x1CC9900` to 5 and returns 5
   (ported: `flow_set_1cc9900_5`, diff test `flow_set_1cc9900_5`; meaning unknown), `fn 0x216FC0`
   clears the word `0x1CC98FC` in the camera
   block area (ported:
   `flow_clear_1cc98fc`, diff test `flow_clear_1cc98fc`; meaning unknown), and `fn 0x216FD0`
   clears the next word `0x1CC9900` (ported: `flow_clear_1cc9900`, diff test `flow_clear_1cc9900`)
   and `fn 0x216FE0` reads `0x1CC98FC` back (ported: `flow_get_1cc98fc`, diff test
   `flow_get_1cc98fc`), `fn 0x216FF0` reads `0x1CC9900` back (ported: `flow_get_1cc9900`, diff
   test `flow_get_1cc9900`), and `fn 0x217050` reads the f32 at `0x1CC98E0` into `f0` (ported:
   `flow_get_f_1cc98e0`, diff test `flow_get_f_1cc98e0`). `fn 0x217020(p)` copies the 16 bytes at
   `0x1CC98C0` to `p` (ported: `flow_copy_1cc98c0`, diff test `flow_copy_1cc98c0`; meaning unknown)
   and `fn 0x217038(p)` copies the 16 bytes at `0x1CC98D0` to `p` (ported: `flow_copy_1cc98d0`,
   diff test `flow_copy_1cc98d0`; meaning unknown). `fn 0x217000(p, q, f)` is the copy-in twin:
   it copies the 16 bytes at `p & ~15` to `0x1CC98C0`, the 16 bytes at `q & ~15` to `0x1CC98D0`
   and writes the f32 `f` to `0x1CC98E0` (ported: `flow_set_1cc98c0_quads_f`, diff test
   `flow_set_1cc98c0_quads_f`).

**Capture staleness (fight4, 2026-12-07):** the save state's GS framebuffer can be one *cut* behind the EE
RAM camera. In fight4 the director output `0x1CC9660/70` equals slot 0's `C`/`T` (the new round-start
camera, fx 622.25), but the framebuffer shows the last **intro-cinematic** frame (fighters on the stairs,
no HUD) and VU1 data still holds the cinematic's fx 686.2422 at 0x20 — the EE→VU1 focal copy is stale too.
All existing `.p2s` captures are cinematic (fight2/3/4), black (paused, attract, the 833FE0A4 state) or
menu states: **none shows a live fight frame**, so none can calibrate the renderer-vs-GS comparison. A new
save state taken mid-fight (HUD visible) is needed.

## 3. View volume / frustum block `0x2C66A0` (verified)

| Off | Content |
|---|---|
| +0x00..+0x3F | copy of the slot's 4×4 view matrix |
| +0x150 | left plane `(a, 0, c, 0)`, `c/a = tan(fov_x/2)` |
| +0x160 | right plane `(−a, 0, c, 0)` |
| +0x170 | bottom plane `(0, −a, c, 0)` |
| +0x180 | top plane `(0, a, c, 0)`, `c/a = tan(fov_y/2)` |
| +0x190..+0x1C0 | a second, wider plane pair set (cull margin; purpose **unknown**) |
| +0x1D0 | `fx` (used as the near cull limit by the culler, `view_probe.md`) |
| +0x1D4 | far distance (mid_fight 4110.09; attract 3064.38) |
| +0x1D8 | `1 / far` |

The culler (`view_probe.md`) tests `near > p.z + r` against +0x1D0 and the plane pairs +0x150/+0x180 in
view space (a point `p` is inside when `a·p ≥ 0` for each plane).

**Focal ↔ FOV fit (verified, both captures):** mid_fight left plane `(0.93641, 0, 0.35091)` gives
`a/c = 2.66852`, and `320 · a/c = 853.923` = slot+0x40; top plane `(0, 0.96270, 0.27057)` gives
`a/c = 3.55808`, and `224 · a/c = 796.995` = slot+0x54. The attract state gives 686.399 / 640.639 the
same way. So the focal
lengths are pixel focal lengths for a **640×448** render (half-extents 320/224), even though the GS frame
is 640×480.

## 4. Projection (verified from the frustum-plane fit, fight4 2026-12-07)

View space: `p_v = p_world · M` (row-vector, `M` = slot rows §1; `+z` forward = row 2, `+y` **down** = row 1,
`+x` right = row 0). The §3 planes pin the screen mapping exactly: the left plane says the left screen edge
is `p_v.x/p_v.z = −a/c = −320/fx`, the top plane the top edge is `p_v.y/p_v.z = −a/c = −224/fy`, so

```
sx = cx + fx · p_v.x / p_v.z          (cx = 320 verified)
sy = cy + fy · p_v.y / p_v.z          (cy = 224 verified; view +y down: verified)
```

`cx`, `cy` are **verified** (2026-12-07): VU1 emits `2048 + fx·x/z` (P row 2 `.xy` = 2048) and the GS
`XYOFFSET_1` is OFX = 1728, OFY = 1824 (`fight.gs` A+D), so the 640×448 window centre is
2048 − 1728 = 320 and 2048 − 1824 = 224. The GS Z formula is **verified** as `Z = K/w − 66.73625` with K =
13120347 (P row 3 `.z`), Z buffer PSMZ16S with ZTST GEQUAL, so larger Z is nearer. **Inferred:** this is the
n = 200 / f = 196600 depth mapping. See [stage_vertex_pipeline.md](stage_vertex_pipeline.md) §3.
The culler's near limit is `viewvol+0x1D0` = `fx` (a sphere at view depth `z` with radius `r` is culled when
`fx > z + r`).

## 5. VU1 facts (verified from the microprogram disassembly, `build/pcsx2_dump/vu1.asm`)

- Each frame the EE copies slot `+0x40..+0x7F` (P, 4 quads) into **VU1 data qwords 2..5** (bytes
  0x20..0x5F): `fx` at q2, `fy` at q3.y, `(2048, 2048, −66.73625, 1)` at q4, `(0, 0, K, 0)` at q5
  (value-matched in the save state). This is the **character** pass's constant block
  ([character_render.md](character_render.md) §2.5): skinned vertices are already in camera space, so
  VU1 applies P alone. The stage pass bakes P into `vf04..07` instead (below).
- The stage batch programs (MSCAL entries `0x65`, `0x295`, …, `stage_geometry.md` §1.4) transform each
  vertex position `vf31 = (x, y, z, 1)` by a matrix held in **registers `vf04..vf07`**:
  `vf20 = x·vf04 + y·vf05 + z·vf06 + vf07`, then `Q = 1/vf20.w`, screen `= vf20.xyz·Q`, `ftoi4` → XYZF2.
  So the `vf04..07` matrix maps model space straight to screen clip coords (viewport and projection
  baked in). **Solved 2026-12-07:** `vf04..07` = `W · View · P`, built per instance by `fn 0x00180EF0`
  (`xf+0x50` = W × the VP matrix at `0x2C66E0`), packed by `fn 0x001808E8`, and loaded by the init
  program `MSCAL 0x53` from VU1 qwords 0x10..0x13 ([stage_vertex_pipeline.md](stage_vertex_pipeline.md) §1).
- **Corrected 2026-12-07:** the constants at VU1 qwords 0x0A..0x0D ((0.996…), (0.49805…, 255),
  (0.49805…), (19.2, 19.2, 19.2, 1)) are the **character** pass's light colours and ambient, with the
  light directions at q6..8. They are not stage constants, and the directions are **columns** (light *k* =
  component *k*), not rows. The stage gets its own per-instance lights through `vf08..14`
  (stage_vertex_pipeline.md §1.2).
- The character program at `0x654` assembles vertices that are already projected. The projecting program
  is `MSCAL 0x58D` (skin + P + lighting, character_render.md §3).

## 6. Camera director state block `0x2CA540` (partly mapped - **inferred/unknown**)

mid_fight values: `+0x0C = 60` (int), `+0x10` pos `(x, y, z, 1)`, `+0x20` a second point (equals +0x10 in
the attract state), `+0x30/+0x34 = 400.0`, `+0x38 = 532.17`, `+0x3C = 30.34`, `+0x40 = 531.3`. Mode words
at `0x2CA7B0` (= 4, +4 = 1); `fn_001FD1E0` passes `0x2CA7B0` to `fn_0021B4B8` before `fn_00216BB8`. The
director family `fn_0021D548/0021D788/0021D868/0021D8D0/0021D938/0021DDA8/0021E678/0021F500` (called by
`fn_00216928`) is unmapped. Full director porting is not needed for the renderer if the camera matrices
are extracted per frame from the original (open decision, see HANDOFF). One piece is mapped:
`fn_0021D8D0` calls `fn_0021CB58(a0, &sp, &sp+0x10)` (two quads built by `fn_0021D770`) and stores the
returned `f0` at `s0+0x3C`; `fn_0021CB58` is the XZ-plane distance of the two quads (ported:
`flow_dist_xz`, diff test `flow_dist_xz`). `fn_0021D868(table, x, y)` is the same shape with the 3D
distance `fn_0021CA58` and stores at `table+0x38` instead (ported: `flow_set_38_dist_3d`, diff test
`flow_set_38_dist_3d`; meaning of the stored distance unknown). `fn_0021D8D0(table, x, y)` is its XZ
sibling: the same two rows, the XZ distance, and the store at `table+0x3C` (ported:
`flow_set_3c_dist_xz`, diff test `flow_set_3c_dist_xz`). `fn_0021D938(table, x, y)` is the third of
the three, with `fn_0021CB00` and the store at `table+0x40` (ported: `flow_set_40_abs_dy`, diff
test `flow_set_40_abs_dy`). It was earlier marked **hard** on the belief that `0x21CB00` never
writes `f0` — wrong: its third step is the hardware `sqrt.s` (`460C0004`, which rabbitizer prints
as `c1 0xC0004`; same shape as `flow_dist_xz`). `fn_0021CB00(_, pa, pb)` (ported: `flow_dist_dy`,
diff test `flow_dist_dy`) subtracts and squares the two quads with the vec macros, but only the
**y** lane's square (`lwc1 0x4($sp)`) reaches the `sqrt.s`, so `f0 = |pa.y − pb.y|` up to the two
roundings, with the same NaN path through the SDK wrapper `0x298110`. So `table+0x40` is the two
rows' height difference (**inferred**: the camera block's height above the tracked point, next to
the §6 `+0x38`/`+0x3C` distances).
- `fn @ 0x21D788(cam, f)`: the camera block's per-side floor height (ported:
  `flow_cam_floor_by_side`, diff test `cam_floor_by_side`; facts from the disassembly). With
  `side = s16@(f+0x3C)`: when `u16@(f+0x168) == 0x73` the fighter's bone-0 world position is
  copied to the stack (`fn 0x21D528`) and the stage floor height under it (`fn 0x189D18`) is the
  value; else when the round object's current state record `lw 0x2DFBBC` is `0x2DFC44` or
  `0x2DFC84` (the same gate as `fn 0x2693F0`) the value is the `f32` at `f+0x4`; else the value is
  the `f32` at `R+0x4C` of the per-side object block `R = 0x1CE6DA0 + 0x54·(side & 1)`
  (`fn 0x186C68`; juggle_walls.md §4 — the block's floor height, **inferred**). A value equal to
  the `f32` at `0x356C58` (the −max "no floor" sentinel, **inferred**) becomes 0.0; the value is
  stored at `cam + 0x30 + 4·side` (the §6 `+0x30/+0x34` pair) and the return is the store address
  without the `+0x30` (residue).

**Shot tables (2026-12-08, from `fn_001C1240`):** the fight sub-mode handler reads a per-stage camera
shot table at `*(block+0x1e1) + 0x18c` — `0x90`-byte entries, camera position floats at `+0x70/+0x74/
+0x78` (a shot index `param[1] < 0x70` selects the entry; `0x70/0x71` select two special block-held
cameras). The live camera position is not stored verbatim in the stage record (the beach capture's `C`
is absent from record 1014), so the table is stage-RAM data whose origin in the record is **unknown**.
Until it is mapped, non-beach stages keep the bounds overview (a fixed side camera was tried and lands
inside the geometry). The `ko_match1` capture holds the runtime-built shot list near `0x940A10`:
`0x90`-byte entries, camera look-at `(x, y, z, 1)` at `+0x00` (the beach default repeats
(−2048.22, 1421.00, −15019.41)), a link pointer at `+0x10`, orthonormal rows at `+0x20`/`+0x60`/`+0x70`
and a `(dist, 0, 0, 1)` at `+0x50` (130.0/230.0). It is built at runtime by the director family, so the
stage-record origin still needs the loader traced. (verified: `ko_match1_ee.bin` float scan)

## 7. To-do

- [x] Confirm `cx`, `cy` against GS captures: 320/224 from XYOFFSET (§4, 2026-12-07).
- [x] Purpose of slot `+0x60/+0x64` (2048) and `+0x68` (−66.73625): P's row 2, the GS primitive centre and
      the depth offset (§1, §4).
- [x] Who loads `vf04..07` (`MSCAL 0x53`) and where it is built (`fn 0x00180EF0`) (§5).
- [ ] Who writes the view-volume block `0x2C66A0` (+0x190.. margin planes). Partly known: the bone palette uses a View equal to
      the 4×4 there (value match; the palette builder obtains it via `fn 0x00216640(0)`), and the stage
      renderer reads VP at `0x2C66E0`; the writer is still open.
- [ ] Map the director state block and the shot-selection family (only needed to *drive* the camera; the
      renderer can consume extracted matrices first).
- [x] GS Z-buffer depth formula (§4).

## 8. Reproducing the probes

```sh
# slot + frustum dumps (see build/cam1.py, cam2.py, cam3.py for the exact fields)
docker/dev.sh python3 build/cam1.py build/mid_fight_mem.bin
# focal ↔ frustum fit and viewvol+0x1D0.. check (cam-inline, see §3)
# GS GIFtag walker (multi-tag xfer payloads; NREG = REGS nibbles with trailing zeros trimmed):
python3 build/cam6.py build/pcsx2_dump/attract.gs
```
