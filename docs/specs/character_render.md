# Character rendering: bone palette, skinning, strips (J5, stub)

Status: **stub, partly verified** on the attract save state `build/pcsx2_dump/` (`eeMemory.bin`, `vu1Memory.bin`,
`vu1MicroMem.bin`, `PCSX2 Internal Structures.dat`). Each statement is marked **verified** (with how),
**inferred** or **unknown**. Facts only: no microcode or EE disassembly.

Related:
- [../formats/chrtk4.md](../formats/chrtk4.md) §Skinning: the batch data these programs consume.
- [stage_vertex_pipeline.md](stage_vertex_pipeline.md): the same VU1 conventions (qword addresses, guard band,
  ADC, GS state).
- [camera.md](camera.md): View and P.

## 1. Answer in one paragraph

Per frame, the EE turns each fighter's bone world matrices into a **palette** of bone→camera matrices. The root
bone's parent is a 4×4 in the fighter at `+0xE10`, whose translation row (`+0xE40`) equals the position
`fighter+0xE00`. Each CHRTK4 batch uploads the palette entries it uses into VU1 slots
`0x0E + 4k`, then runs two programs:

1. **`MSCAL 0x58D`** skins every vertex of the batch in place, blending up to 4 bones. It projects with P, and
   it lights, fogs and normalises each vertex.
2. **`MSCAL 0x654`** runs once per segment. It builds the GS strips from the skinned records: ST·Q,
   ambient + diffuse × material colour, ftoi4 XYZ, backface and guard-band ADC, plus optional
   specular/env-map passes. Then it kicks them with XGKICK.

So 0x654 receives vertices that are already projected, and 0x58D is the program that projects them.

## 2. EE side

### 2.1 Rig struct (verified, EE RAM in the attract capture)

`fighter + 0xF08` → the fighter's **rig** (P0 → 0x949630, P1 → 0xB16FF0 in this capture). Fighter bases are
`u32@0x2A9420` and `u32@0x2A9424`.

| Rig field | Content |
| --- | --- |
| `+0x178` | `n` = bone count (154 and 142 here) |
| `+0x18C` | bone records, stride **0x90**. The bone's **world matrix** (row-vector 4×4) is at record `+0x40`; its translation row (`+0x70`, the bone's world position) is copied out by `fn 0x21D528(_, dst, f, bone)` (ported: `bone_world_pos_copy`, diff test `bone_world_pos_copy`). |
| `+0x190` | the **palette**: `n` × 4×4, stride 0x40 (VU-ready, bone→camera space) |
| `+0x194` | `B`: the **bind matrices**, `n` × 4×4, stride 0x40; `B₀` is the identity |
| `+0x160` | bone 13's world position × View (verified exact on P1's rig): a camera-space reference point, use **unknown** |

These are the arrays that chrtk4.md §Open questions called "TEX buffer" (allocated by `fn 0x001FFBC8`,
filled by `fn 0x001FFD78`). They are per **bone**, not per texture.

### 2.2 Root transform: where `fighter+0xE00` enters (verified, both fighters, corrected 2026-12-07)

- Each bone record holds its **local** 4×4 at `+0x00`, its world 4×4 at `+0x40` and a **parent pointer**
  (to the parent's record) at `+0x80`. World = local · parent world (row-vector). This was checked on bones
  1–29 of both rigs in the attract capture and in `mid_fight_mem.bin`, to about 1e-4 (`build/ha_fk.py`).
- **Bone 0's parent pointer leaves the rig.** It points at `fighter+0xDD0`, so bone 0's parent world is the
  4×4 at **`fighter+0xE10`**.
  - In both captures that matrix has an identity rotation, and its translation row (`fighter+0xE40`) equals
    the position `fighter+0xE00`.
  - Bone 0's local is the identity.
  - So the fighter's world transform enters as the root's parent matrix `+0xE10`. The `+0xE00` position
    reaches the rig through `+0xE40`.
  - P0's position is (−3415.597, 1163.0, −1877.948); P1's is (−3276.597, 1159.081, −3427.948).
  - **Unknown:** what writes `+0xE10..+0xE4F`, and whether its rotation is ever non-identity (in these
    captures the facing is in bone 1).
- **Who composes (verified by reading):** `fn 0x00182A28(f, rig)`, called inside the head-aim routine
  `0x18B5E8`, runs this composition for bones 0–21 in record order. Its `f` argument is unused.
  - This narrows skeleton.md's observation that the hierarchy is composed after `0x183170`.
  - **Unknown:** who composes bones 22 and up.

### 2.3 Palette builder `fn 0x00182BB8` (caller `fn 0x001FFA70`)

**Verified on P1's rig, 142/142 entries within 6e-4** (not bit-exact: the evaluation order is not ported):

```
palette_i = inv(inv(B₀) · B_i) · W_i · View          View = the 4×4 equal to 0x2C66A0 (value match), obtained via fn 0x00216640(0)
```

Since `B₀` is the identity, this is `B_i⁻¹ · W_i · View`, the usual skinning matrix (bind-space vertex →
camera space).

The same call also writes `rig+0x160` = bone 13 position × View.

P0's palette in the same capture does **not** fit any single view matrix (the fitted View spreads by 1700
units). **Unknown:** whether its world matrices were updated after its palette was built.

### 2.4 Bone-slot upload

**Load-time patcher `fn 0x002006D8`** (caller `fn 0x001FFEC8`; verified by reading it and by the patched
tags in RAM):
- For every bone tag of a batch, it rewrites the tag as `CNT` with qwc 4. Its ADDR is
  `palette + 64·index`, where the file holds the palette index in the ADDR word. Its VIF code is
  `UNPACK V4-32 ×4` to VU1 qword **`0x0E + 4k`** (k = slot order).
- It rewrites the vertex bone indices `s → 4s + 0x0A` for `s ≠ 0`, so file index 1 = slot 0 = qword 0x0E;
  `s = 0` stays 0 and means "no more bones".
- It rewrites the strip records' `idx → 4·idx + 0x5E` and colour `c → c + 0x29E`.
- It patches `MSCAL 0x58D` after the vertex arrays and `MSCAL 0x654` at the end of each segment.

Patched model tags in RAM point at the live palettes: 0x9B26D0 and 0xA16510 → P1's palette 0xB14C40;
0x80DFC0 → P0's palette 0x946F80.

**Per-frame packet** (inferred: one frame of lag):
- The packet the DMA was drawing (0x122580… in this capture, slot matrices inline after each tag) holds the
  same matrices as the VU1 snapshot's slots 0x0E..0x5A.
- Those matrices match P1's current palette entries 120–134 in rotation to 0.06, but differ by about 30
  units in translation.
- The current palette appears nowhere else in RAM.
- **Inferred:** the packet copies the palette inline when it is built, so the GS draws the previous update's
  pose. The copier is **unknown**.

### 2.5 Character constant block (verified: value match, VU1 snapshot vs EE 0x100120)

A per-frame packet near EE 0x100110 fills VU1 data qwords 0..13 before the character batches:

| VU1 q | Content (attract values) |
| --- | --- |
| 0 | `.xy` = env-map texgen offset (0.23, −0.13) |
| 1 | specular reference vector (0, 0, −1, 0) |
| 2..5 | **P** = camera slot `+0x40..+0x7F` (fx 686.4, fy 640.6, (2048, 2048, −66.73625, 1), (0, 0, K, 0)): the same projection as the stage, camera.md §4 |
| 6..8 | the three light directions in **camera** space, light *k* = column *k* |
| 10..12 | light colours: q10 = light 0 (`.w` = fog slope, 0 here), q11 = light 1 (`.w` = fog base, 255), q12 = light 2 |
| 13 | ambient (19.2, 19.2, 19.2) |

Unlike the stage, the model→camera part lives in the palette, so VU1 only applies P.

### 2.6 Mid-fight check: skinned fighters vs the screenshot (2026-12-08, `saves/ko_match1`)

Tool: `t4r_chars` (module `tools/t4r_fightshot/chars.*`). It reads the mesh from the disc record and the pose from
`eeMemory.bin`, skins each vertex as `Σ w·v·B⁻¹·W`, and projects it with camera slot 0. The output is a 640×448
frame.

- **Rig fields (verified, both fighters):**
  - `rig+0x178` holds the bone count: P0 (Kazuya, char id 14) has 121, P1 (King, id 3) has 145.
  - `rig+0x18C` holds the bone records, stride 0x90, with the world 4×4 at `+0x40`.
  - `rig+0x194` holds the bind 4×4s, stride 0x40.
  - Two CHRTK4 copies in RAM: `rig+0x200` and `rig+0x2B0`. For King they have the same counts. For Kazuya the
    `+0x2B0` copy differs (2498/5178 against 2224/4644 at `+0x74/+0x78`) and matches no disc record.
  - The RAM bind matrices differ from `skeleton_bind_world` of the disc container by at most 0.24 units.
- **Disc record (verified by `t4r_chars --find`):**
  - The match requires equal header counts at `+0x64/+0x68/+0x74/+0x78/+0x7C`.
  - Kazuya `+0x200` matches records 657, 658, 801, 802, 825, 826, 849 and 850. All eight have 78.9 % of their
    32-bit words equal to the RAM copy; the rest are words the loader patches (§2.4).
    - Records 657, 801 and 825 render the costume seen in the screenshot.
    - Records 658 and 802 render a different texture set.
  - King matches 399 and 400 (78.8 %). 399 is the blue-jacket costume in the screenshot.
  - No document yet maps char id → record (**unknown**).
- **Mesh:** the bone ids in the mesh index the rig bones directly. All 4644 + 4294 triangles skin with no bone
  out of range (verified).
- **Screenshot row mapping (verified by an edge fit, `build/ch_edgefit.py`):**
  - The `.p2s` `Screenshot.png` is 640×480, and the GS frame is 640×448.
  - The screenshot is the frame stretched vertically: `y_shot = y_gs · 480/448`.
  - Kazuya's silhouette edges fit best at a residual offset of (−3, +1) px. With a 1:1 mapping they need a
    +22 px shift and score lower (38.6 against 48.7).
- **Correction to §2.4 "one frame of lag" (2026-12-08; still inferred, now measured):**
  - The DMA packet the GS was drawing (EE 0x100000..0x12FFFF) holds inline copies of palette entries: a
    `CNT` qwc-4 tag whose ADDR is `palette + 64·bone`, followed by the 4×4.
  - Projected joint by joint, those copies differ from the current RAM pose:
    - **Kazuya**, who is almost still: about (−1.8, +0.7) px;
    - **King**, who is falling: 5–10 px, up to 30 px.
  - The silhouette fit against the screenshot, per quarter of each fighter's height (`build/ch_bandfit.py`):

    | Pose | Kazuya | King |
    | --- | --- | --- |
    | RAM pose (`rig+0x18C`) | ≤ 4 px | 10–24 px off |
    | Drawn packet's matrices, mapped back through the current inverse view (`--drawn`) | ≤ 2 px | ≤ 12 px |

  - So the screenshot shows the pose of the packet, one update older than the bone records. The packet copies
    exist for 105 of 121 bones (Kazuya) and 109 of 145 (King). The other bones fall back to the RAM pose.
  - The copier is still **unknown**.

## 3. VU1 `0x58D`: skin, project, light (verified by replay vs hardware)

Entry 0x58D:
- `vi02 = 0x5E` (the first vertex record);
- `vf28..30` = q10..12.

A second entry at 0x588 starts at record 0x2B2 instead (**unknown** use: a second buffer).

Per vertex record (4 qwords, chrtk4.md §Batch VIF stream), until the record whose weight-0 word has bit 0
set:

| Input q | Content |
| --- | --- |
| q0 | position `p` |
| q1 | normal `n` (`.w` = depth bias `b`, 0 in the data seen) |
| q2 | weights `w0..w3` (LSB of `w0` = last vertex) |
| q3 | bone slot addresses `a0..a3` (0 = stop) |

```
pos = Σ_k ( (w_k·p) · M_k(3×3) + w_k·M_k.row3 )   k = 0.. while a_k ≠ 0, M_k = slot at a_k (row-vector)
nrm = Σ_k  (w_k·n) · M_k(3×3)
c   = (pos, 1) · P                              (P = q2..5)
fog = clamp(q11.w + q10.w · c.w, 0, 255)
Q   = 1 / c.w           (out2.w is 1 / (c.w − b): vu1_programs.md §2)
out1 = (c.x·Q, c.y·Q, c.z / (c.w − b), fog)    screen xyz, depth with the bias in w units
n̂   = nrm · rsqrt(nrm·nrm)    (ERLENG)
out2 = (n̂, Q)
d   = max(L · n̂, 0)          (L = q6..8, per light)
out3 = (q10·d.x + q11·d.y + q12·d.z, 1)        diffuse colour, alpha factor 1
R   = (0, 0, 1) − 2·n̂.z·n̂                      view vector (camera looks along +z) reflected about n̂
out0 = (R, 0x80 if light 0's dot is negative else 0)   (.w flag: inferred from the MAC-flag bit)
```

The outputs overwrite the record in place: q0..q3 = out0..out3.

**Verification:** run 41 of the replay is the batch the hardware was processing at save time (all 80
bone-slot qwords identical to the snapshot). Its 54 records against `vu1Memory.bin`:
- q1 (screen, fog): exact on all 54.
- q2 and q3: exact or ≤ 2 ulp, except 2 vertices.
- q0 (R): within about 1e-6 relative.

The residuals come from the interpreter's EFU (`ERLENG`), which is not bit-exact. The probe is
`build/vp_chr_cmp2.py`.

## 4. VU1 `0x654`: segment → GS strips (verified: output buffer identical to the snapshot)

- `xtop` gives the input. The output starts at `TOP + 0x2D`. The 5-qword segment header is copied unless
  header `q0.y & 0x4000`.
- The strip GIFtag is copied.
- Each strip record `{s, t, rec, col}` produces 3 qwords:
  - **ST** = (s, t, 1) × Q (Q from `rec.q2.w`);
  - **RGBAQ** = `ftoi0(min(ambient(q13) + out3 · itof(colour[col]), 255))`, so alpha = the material alpha;
  - **XYZF2** = `ftoi4(out1)` with the ADC bit `vi13` = 0x8000 ORed in word 3.
- The same guard band (`vf02`) and the same strip-parity backface test (`vi14` toggling 0x20) as the stage
  first pass decide ADC (stage_vertex_pipeline.md §2.2).
- Then, per drawn vertex, the header selects an extra pass. These were **read, not separately verified**: the
  compared batches do not exercise them.

  | Header | Pass |
  | --- | --- |
  | `q1.w == 4` | **specular add**: `s = q1·R`, raised to `2^e` by repeated squaring, where `e` = the low byte of header `q0.w`. Colour += light-0 colour × header `q0.w` × material × `s^(2^e)`. Skipped when `out0.w` is set. |
  | `q1.w == 5` | the same, replacing the colour |
  | `q2.z ≠ 0` | **env-map ST**: `(1 + n̂.xy + q0.xy) · Q/2` |

  The `e` byte explains the loader's `v → log2 v` rewrite of the segment parameter (chrtk4.md): the exponent is
  `v` (**inferred**).

**Verified:** replaying the two segments that were in VU memory at save time reproduces the output buffers
exactly: 100/100 and 52/52 qwords (`build/vp_chr_cmp3.py`).

## 5. Unknown / open

- The per-frame palette → packet copier, and P0's non-fitting palette (attract capture). The lag itself is
  measured in §2.6 (2026-12-08).
- Char id → CHRTK4 disc record (§2.6 finds them by matching; the table is unknown).
- Entry 0x0 (an immediate `[E]` nop: a sync), the 0x312 → MSCNT 0x318 two-bone path (it reads q0x7E..0x81
  and blends two matrices with weights in `vf15`), 0x588, and 0x780.
- The V4-8 colours at 0x29E: per-segment material colours (verified as the `col` operand; their source in the
  file is decoded in chrtk4.md).
- Specular and env-map passes against a capture that uses them.

## 6. Reproducing

```sh
docker/dev.sh env VU_REGS="build/pcsx2_dump/PCSX2 Internal Structures.dat:3ca0" VP_CAP=58d,654 \
  python3 -I build/vp_replay.py build/pcsx2_dump/eeMemory.bin build/pcsx2_dump/vu1MicroMem.bin \
  build/pcsx2_dump/vu1Memory.bin 103ad0 100000
cp build/vp_caps.pkl build/vp_caps_chr.pkl
docker/dev.sh python3 -I build/vp_chr_cmp2.py      # 0x58D records vs snapshot
docker/dev.sh python3 -I build/vp_chr_cmp3.py      # 0x654 output vs snapshot
docker/dev.sh python3 -I build/vp_pal.py build/pcsx2_dump/eeMemory.bin b16ff0   # palette formula
docker/dev.sh python3 -I build/vp_e00.py build/pcsx2_dump/eeMemory.bin          # root = fighter+0xE00
# §2.6 (saves/ko_match1: eeMemory.bin → build/ko_match1_ee.bin, Screenshot.png → build/ko_match1_shot.png)
docker/dev.sh ./build/dev/t4r_chars "/game/SLUS-20328 (1.00).iso" build/ko_match1_ee.bin --find
docker/dev.sh ./build/dev/t4r_chars "/game/SLUS-20328 (1.00).iso" build/ko_match1_ee.bin --rec 657,399 --drawn \
  -o build/ko_match1_chars.png --mask build/ko_match1_chars_mask.png
```
