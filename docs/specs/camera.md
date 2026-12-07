# Camera: slots, view matrix, projection (J5)

Status: **verified on two captures** - `build/mid_fight_mem.bin` (fight, camera far from origin) and
`build/pcsx2_dump/eeMemory.bin` (the `fight4.p2s` save state). Each fact is marked **verified** (with how),
**inferred** or **unknown**. Scratch probes: `build/cam1.py`…`cam6.py` (gitignored).

## 1. Camera slots (verified)

`fn_00216640(slot)` returns `0x1CC96B0 + slot * 0x150` (27 callers). Slot 1 (`0x1CC9800`) is the matrix the
view-volume culler and the renderer use (`view_probe.md`); slot 0 is a second camera (in the attract save
state both slots hold the same camera).

Slot layout (floats unless noted), from the two captures:

| Off | Meaning | mid_fight (slot 1) |
|---|---|---|
| +0x00..+0x2F | 3×3 rotation, rows at +0x00, +0x10, +0x20 (row 2 = forward, row 1 = view-**down**: world up maps to negative view y, verified from the fight4 top plane §3) | orthonormal |
| +0x30 | translation row `(x, y, z, 1)` = `C·M` (so the camera position maps to 0) | |
| +0x40 | focal length in pixels, x: `fx = 320 / tan(fov_x/2)` | 853.92291 |
| +0x54 | focal length in pixels, y: `fy = 224 / tan(fov_y/2)` | 796.99469 |
| +0x60, +0x64 | 2048.0, 2048.0 (same in every capture; purpose **unknown**) | 2048, 2048 |
| +0x68 | −66.73625 (same in every capture; purpose **unknown**) | −66.73625 |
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
   `fn_001FD1E0` in the cutscene/replay path). Working block `0x1CC9620`:
   copies `0x1CC9660 → +0x10` (pos) and `0x1CC9670 → +0x20` (target), copies an int/float pair
   `+0x60/+0x64 → +0x30/+0x34`, forces both `w` fields to 1.0, computes distance and angles
   (`atanf` `0x2976E0`, `cosf` `0x297C20`), writes a result float at `+0x70` (`0x1CC9690`), and builds the
   slot matrix (it calls `fn_00216640` for the slot pointer and `fn_00216768`).
3. The **view volume** block at `0x2C66A0` is refreshed with the view matrix and frustum planes (§3).
   Which function writes it is **unknown** (candidate: `fn_00216BB8`'s callees).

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
sx = cx + fx · p_v.x / p_v.z          (cx = 320 inferred)
sy = cy + fy · p_v.y / p_v.z          (cy = 224 inferred; view +y down: verified)
```

`cx`, `cy` are **inferred** (the planes pass through the centre; confirm against GS captures when the
renderer compares frames). Depth maps with far = viewvol+0x1D4; the exact GS Z formula is **unknown**.
The culler's near limit is `viewvol+0x1D0` = `fx` (a sphere at view depth `z` with radius `r` is culled when
`fx > z + r`).

## 5. VU1 facts (verified from the microprogram disassembly, `build/pcsx2_dump/vu1.asm`)

- Each frame the EE copies slot `+0x40..+0x6F` (3 quads) into **VU1 data memory bytes 0x20..0x4F**:
  `fx` at 0x20, `fy` at 0x34, `(2048, 2048, −66.73625, 1)` at 0x40 (value-matched in the save state).
- The stage batch programs (MSCAL entries `0x65`, `0x295`, …, `stage_geometry.md` §1.4) transform each
  vertex position `vf31 = (x, y, z, 1)` by a matrix held in **registers `vf04..vf07`**:
  `vf20 = x·vf04 + y·vf05 + z·vf06 + vf07`, then `Q = 1/vf20.w`, screen `= vf20.xyz·Q`, `ftoi4` → XYZF2.
  So the `vf04..07` matrix maps model space straight to screen clip coords (viewport and projection
  baked in). Where `vf04..07` is loaded per frame is **open**: the stage programs never write it; the
  init program at micro-address `0x53` loads `vf04..07` from VU1 data qwords 0x10..0x13, and the stage
  batch loop (`b L_0295`) keeps the registers across a whole model.
- Stage lighting constants live in VU1 data 0xB0..0x100: ambient `(0.49805, 0.49805, 0.49805, 255)`
  (0.49805 = 127.5/256), a second ambient triple, an intensity `(19.2, 19.2, 19.2, 1)`, and three unit
  light-direction rows. The batch programs do diffuse lighting with them (`madd` chains at 0x65+0x6e…).
- The character display-list program at `0x654` patches vertices that are **already in screen coords**
  (`ftoi4` of the loaded value): the character skinning programs project earlier; `0x654` culls/patches.

## 6. Camera director state block `0x2CA540` (partly mapped - **inferred/unknown**)

mid_fight values: `+0x0C = 60` (int), `+0x10` pos `(x, y, z, 1)`, `+0x20` a second point (equals +0x10 in
the attract state), `+0x30/+0x34 = 400.0`, `+0x38 = 532.17`, `+0x3C = 30.34`, `+0x40 = 531.3`. Mode words
at `0x2CA7B0` (= 4, +4 = 1); `fn_001FD1E0` passes `0x2CA7B0` to `fn_0021B4B8` before `fn_00216BB8`. The
director family `fn_0021D548/0021D788/0021D868/0021D8D0/0021D938/0021DDA8/0021E678/0021F500` (called by
`fn_00216928`) is unmapped. Full director porting is not needed for the renderer if the camera matrices
are extracted per frame from the original (open decision, see HANDOFF).

## 7. To-do

- [ ] Confirm `cx`, `cy` against GS captures (J5 step 2 renderer comparison) — needs a mid-fight save state
      (see §2 capture staleness); the y sign is now verified (§4).
- [ ] Purpose of slot `+0x60/+0x64` (2048) and `+0x68` (−66.73625); how VU1 uses the 0x40 quad.
- [ ] Who loads `vf04..07` per frame (the model→clip matrix) and where that matrix is built on the EE.
- [ ] Who writes the view-volume block `0x2C66A0` (+0x190.. margin planes).
- [ ] Map the director state block and the shot-selection family (only needed to *drive* the camera; the
      renderer can consume extracted matrices first).
- [ ] GS Z-buffer depth formula.

## 8. Reproducing the probes

```sh
# slot + frustum dumps (see build/cam1.py, cam2.py, cam3.py for the exact fields)
docker/dev.sh python3 build/cam1.py build/mid_fight_mem.bin
# focal ↔ frustum fit and viewvol+0x1D0.. check (cam-inline, see §3)
# GS GIFtag walker (multi-tag xfer payloads; NREG = REGS nibbles with trailing zeros trimmed):
python3 build/cam6.py build/pcsx2_dump/attract.gs
```
