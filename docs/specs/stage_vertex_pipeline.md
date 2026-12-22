# Stage vertex pipeline: EE packet → VU1 → GS (J5)

Status: **verified** against two PCSX2 save states, `build/pcsx2_dump/` (attract, with `attract.gs`/`fight.gs`)
and `build/mid_fight_mem.bin`. Verification has two parts:

1. The VU1 microprograms, run in the interpreter `tools/vu/vu1.py` from the captured micro memory and the EE
   DMA chain, reproduce the GS vertex stream of the GS dump.
2. A model written from this spec (`build/vp_model.py`, scratch) reproduces the interpreter's output
   bit-exactly.

Each statement is marked **verified** (with how), **inferred** or **unknown**. This document holds facts only:
no microcode or EE disassembly.

Related: [camera.md](camera.md) (slots, view matrix, the projection P),
[../formats/stage_geometry.md](../formats/stage_geometry.md) (the batch format the programs consume).

## 1. EE side: who builds the matrices (verified, EE reading + value match in the save state)

The stage renderer walks the visible model nodes. For each visible node it calls:

1. `fn 0x00180EF0(node, ·, xf)`: builds the per-instance **transform block** `xf` (0x150 bytes);
2. `fn 0x001808E8(ctx, xf)`: builds the per-instance **VIF packet**;
3. `fn 0x001803B0(pkt, 0x18)`: submits that packet.

The caller is `fn 0x00181E08`.

### 1.1 Transform block `xf` (verified by recomputing it from the RAM matrices)

All matrices are row-vector 4×4 (`p' = p · M`, translation in row 3).

| xf offset | Content |
| --- | --- |
| +0x00 | `W` = the node's world matrix. If the instance flags (`lw(ctx+0x84)+0x50`) have bit `0x2000`, `W` is first rebuilt as a **Y-axis billboard** facing the camera position `0x2C6720`. |
| +0x50 | `W · VP`, where `VP` is the 4×4 at `0x2C66E0` = `View(0x2C66A0) · P` (P = camera slot `+0x40..+0x7F`, camera.md §4) |
| +0x90 | the three world light directions at `0x2C67B0`, rotated by `W⁻¹` (translation zeroed), stored **transposed**: light *k* is column *k* of the 3 rows |
| +0xD0..+0x10F | four colour rows: light colour 0 (`.w` = fog slope), light colour 1 (`.w` = fog base 255), light colour 2, ambient (`.w` = alpha scale, from `ctx+0x74`). Their filler is **unknown** (neither `0x180EF0` nor `0x1808E8` writes them). |
| +0x110 | `W · View`, with row 3 xyz replaced by the **camera world position** `0x2C6720`. If `node+0xA5 == 1`, `fn 0x00256FC8`/`fn 0x002570B0` replace it with a projective-texture matrix. |

### 1.2 Per-instance packet (verified by walking the DMA chain in the save state)

1. A DMA `CNT` tag (qwc 0x17) whose VIF codes are `FLUSH` and `MSCAL 0x2B`. Program 0x2B..0x51 writes the
   per-mode **jump tables** into VU1 data q0..q9 `.y/.z/.w` (§2.1).
2. `STCYCL 4/4` and `UNPACK V4-32 ×21` to VU1 data **qword** 0x0B, carrying 21 qwords:

   | VU1 qword | Source |
   | --- | --- |
   | 0x0B..0x0E | `xf+0x00` (W) |
   | 0x0F | `.xy` = UV scroll (`ctx+0x78`, `ctx+0x7C`); `.w` = instance flags & `0x1000` (winding flip) |
   | 0x10..0x13 | `xf+0x50` (W·VP) |
   | 0x14..0x16 | `xf+0x90` (model-space light directions) |
   | 0x17 | unused by the init program |
   | 0x18..0x1B | `xf+0xD0` (colours) |
   | 0x1C..0x1F | `xf+0x110` (W·View, eye position in row 3) |

3. `MSCAL 0x53`: the init program loads the registers:
   - `vf04..07` = q0x10..0x13 (W·VP);
   - `vf08..10` = q0x14..0x16;
   - `vf11..14` = q0x18..0x1B;
   - `vf16..19` = q0x1C..0x1F.
4. `REF` tags to the model's batches (each batch ends in its own `MSCAL`, stage_geometry.md).

So the model→clip matrix in `vf04..07` is **W · View · P**, loaded once per instance by `MSCAL 0x53`. The batch
programs never write it. **Verified:** with these registers, the interpreter reproduces the GS stream (§6).

Note on addressing: VU1 data addresses in this document are **qword** indices. camera.md's earlier
"bytes 0x20..0x4F" are qwords 2..4.

### 1.3 Boot constants (verified: register dump at `PCSX2 Internal Structures.dat`+0x3CA0)

These are set by a boot-time program and never reloaded by the stage path:

| Register | Value | Use |
| --- | --- | --- |
| `vf01` | (1, 1, 1, 0) | |
| `vf02` | (1/2047, 1/2047, 1/32768, 3) | the guard-band scale; `.w` = 3 is the texgen-1 y scale |
| `vf03` | (0.25, 1/π, 255, 0.5) | |
| `I` | 128 | |
| `vi12` | 0x7FFF | |
| `vi13` | 0x8000 | the ADC bit |

## 2. VU1 programs (verified: interpreter vs GS, then spec model vs interpreter)

The VIF uses double buffering: `BASE` 0x10, `OFFSET` 0x1F8; programs read their input at `TOP`.

- **Input** batch header: q0..q5; then per vertex, 4 qwords:
  1. colour (4 × u32 RGBA);
  2. `(s, t, zbias)`;
  3. normal;
  4. position.
- **Output** goes to `TOP+0x100`: the header GIF tags (q0..q3 → out q0..q3, q4 → out4, q5 → out5), then 3
  qwords per vertex (ST, RGBAQ, XYZF2), kicked with XGKICK.
- Loop count `n = q5.x & 0x7FFF`. The batch body repeats until a header with EOP set.

### 2.1 Jump tables (written by 0x2B, verified from VU1 memory)

| Table | Entries |
| --- | --- |
| `.y` (pass-2 entry), q0..2 | 0x202, 0x1F5, 0x1F5 |
| `.z` (colour modes), q0..5 | 0x260, 0x253, 0x246, 0x24C, 0x208, 0x226 |
| `.w` (texgen modes), q0..9 | 0xED, 0xF0, 0x119, 0x119, 0x123, 0x140, 0x140, 0x140, 0x138, 0x12D |

Which program a batch calls correlates with the instance flags (see stage_geometry.md §1.4):

| Entry | Use | Count / status |
| --- | --- | --- |
| 0x295 | the common prelit path | |
| 0x65 | lit / texgen | |
| 0x456 | scrolling UV | 36 instances, inferred |
| 0x3ED | reflective | |
| 0x37D | projective texture | |

### 2.2 First pass, shared by 0x295, 0x65 and 0x456 (verified)

All arithmetic is PS2 single precision, rounding toward zero (`ee_float.h`). For each vertex:

```
c      = ((M0·x + M1·y) + M2·z) + M3          M = vf04..07, accumulated in this order
Q      = 1 / c.w
fog    = clamp(vf12.w + vf11.w · c.w, 0, 255)
colour = itof(rgba); colour.a *= vf14.w
         if header q3.w == 0:  colour = (I, I, I, vf14.w · I)      (unlit: 128 grey)
ST     = (s·Q, t·Q, Q)
XYZF2  = (ftoi4(c.x·Q), ftoi4(c.y·Q), ftoi4(c.z·Q + zbias), ftoi0(fog) << 4)
```

- **Depth bias** (verified): the stored Z is `c.z·Q + zbias`, where `zbias` is the third component of the input `(s, t, zbias)` qword, unscaled.
  It is added after the divide and after the guard-band test (corrected 2026-12-22, [vu1_programs.md](vu1_programs.md)).
- **F field** = `ftoi0(fog)` in bits 4..11 of word 3. **Z** = `ftoi4` of the depth, in bits 4..27 of word 2.
- **Guard band** (verified): each screen vertex `v = (sx, sy, Z)` is tested with `v·vf02 − 1` against ±1.
  It is inside when `0 ≤ sx, sy ≤ 4094` and `0 ≤ Z ≤ 65536`. The clip history keeps the last three
  judgements (mask 0x3FFFF).
- **Backface cull** (verified):
  - `z = (P1−P)x·(P2−P)y − (P2−P)x·(P1−P)y` over the screen positions of the last three vertices.
  - Its sign (MAC bit 0x20) is compared with `vi14`. `vi14` starts as header `q1.w`, XORed with 0x20 when
    q0x0F.w ≠ 0 (instance winding flip), and toggles 0x20 before every vertex (strip parity).
  - Header bit 0 makes the comparison never match: double-sided.
- **ADC** (bit 15 of word 3) = culled **or** clipped.
- **Behind the camera** (`c.w < 0`): only XYZF2 word 3 is written, as 0x8000 (ADC). The clip judgement is
  "outside"; the previous-xy history still advances.
- **Background batches** (header `q0.w ≠ 0`, the sky dome; all verified):
  - Z is written as 0.
  - The clip mask is 0x1F7DF, so Z < 0 does not reject.
  - A culled vertex keeps its stale Z.
  - A clipped but not culled vertex gets word 3 = 0x8020 (ADC with F = 2: a quirk that must be kept).
- **ST.w** words in the output are internal marks: "vertex *i* is in a drawn triangle", stored at slot
  *i*+2. Only pass 2 uses them; the GS ignores ST.w.
- **Unobservable:** the ADC bit of vertices 0 and 1 of a strip depends on stale registers from the
  previous strip. Those vertices never close a triangle, so the GS output does not depend on it.

### 2.3 Second pass of 0x65 (verified on 81 runs, texgens 1 and 7 and colour modes 1 and 2 exercised)

Pass 2 runs only for vertices that are in a drawn triangle.

- `P = W·pos`, using q0x0B..0x0E.
- The texgen mode comes from header `q2.z` → table `.w`. Lighting is on when header `q2.w` ≠ 0. The colour
  mode comes from header `q5.w` → table `.z`.

**Texgens:**

| Mode | Status | Formula |
| --- | --- | --- |
| 0 | | none |
| 1, reflection | verified | `v = eye − P` (eye = `vf19` = camera world position), with `v.y *= 3` (`vf02.w`); `V = v·rsqrt(v·v)`; `N = W₃ₓ₃·n`; `d = V·N`; `R1 = (1 − V) + 2N·d`; `s = (R1.x)·0.5·Q`, `t = (R1.z)·0.5·Q` |
| 7, sphere | verified | `R = −V + 2N·d`, no y scale; `u = atan2(R.z, R.x)/π` (EATAN with quadrant folding); `s = u/2 + 0.5`, corrected by ±1 against the previous vertex's `s` to avoid the seam (first previous = 0.5); `t = −(R.y/2 + 0.5)`; both × Q |
| 2/3 | inferred, not exercised | `(1 + Nview.xy)·0.5·Q` |
| 4 | inferred | `st + 0.25·Nview.xy` |
| 8 | inferred | `st + q0x0F.xy` |
| 9 | inferred | `(1 + Nview.xy + q0x0F.xy)·0.5·Q` |
| 5/6 | read, unknown | |

**Lighting:** `d_k = max(Σ_j vf(8+j)[k] · N_j, 0)` for k = 0..2 (light *k* = column *k*). Then
`diff = vf11·d.x + vf12·d.y + vf13·d.z`, in that order.

**Colour modes:**

| Mode | Status | Result |
| --- | --- | --- |
| 0 | | no store |
| 1 | verified | `colour += ambient (vf14)` |
| 2 | verified | `colour.xyz = ambient + diff·colour`; alpha × 1 |
| 3 | inferred | `ambient + 128·diff + colour` |
| 4/5 | unknown | specular with a power loop |

Every stored colour goes through `min(·, 255)` and then `ftoi0`.

### 2.4 Other stage programs

**0x456** (verified, 174 runs bit-exact): the 0x295 path with `ST += q0x0F.xy` (the UV scroll).

**0x3ED** (verified, 149 runs bit-exact):
- a single pass with the texgen-1 reflection inline;
- **no backface cull**; ADC = any clip judgement in the last three;
- unlit alpha = `I · vf14.w²`.

**0x37D** (verified, 7 of 8 runs bit-exact; the 8th differs only in the unobservable vertex-0/1 ADC):
- projective texture: `uv = (vf16..19)·pos × Q`;
- colour = 128 for all four components;
- Z without bias;
- word 3 = ADC only (fog 0; FGE is off in its PRIM);
- kicks from `TOP+0x106`.

**Beach floor layers (2026-12-08):** on the beach stage, 0x456 draws stacked floor layers whose `q0x0F.xy`
scroll is advanced per tick by `fn 0x00181108` from the instance record's +0x94/+0x98; flag-0x2 floor
polygons are clipped on the EE before upload. See [water.md](water.md).

**Decoded since, in [vu1_programs.md](vu1_programs.md):** 0x312 (inferred to be character skinning, see
[character_render.md](character_render.md)), 0x3B9 and 0x780. All three run every frame: per the VIF MSCAL count, 0x318 is called 116 times in attract, 0x3B9 26 times in attract and 80 times in mid_fight, 0x780 6 and 4 times (`build/vp_mscals.py`). An earlier draft named "0x37B"; that was a misreading.

## 3. GS side: screen and depth (verified from the GS dump A+D registers and the vertex values)

| Item | Value |
| --- | --- |
| Primitive coordinates | `sx = 2048 + fx·v.x/v.z`, `sy = 2048 + fy·v.y/v.z` (P rows, camera.md §4) |
| `XYOFFSET_1` | 0x7200_0000_6C00: OFX = 1728, OFY = 1824 |
| Window position | `sx − 1728`, `sy − 1824` |
| Screen centre | **cx = 320, cy = 224** |
| `SCISSOR_1` | x 0..639, y 0..447 (a 640×448 frame) |
| Second XYOFFSET / SCISSOR pair | `0x7000_0000_7800` / 0..255 × 0..511; another pass, not analysed |
| `ZBUF` | PSM 0x3A = **PSMZ16S**, ZBP 0x8C |
| `FRAME` | FBW 10, PSMCT32 |
| `TEST_1` | ATE on, GEQUAL, AREF 0x80, FAIL = FB_ONLY; ZTE on, **ZTST = GEQUAL** (larger Z is nearer) |

The 0x6C00/0x7200 offset puts the 640×448 window at the centre of the 4096² primitive space. That is why the
guard band is 0..4094.

**Depth** (verified on every compared vertex, |ΔZ| ≤ 1 on 94% with the fitted camera):

```
Z = K / w − 66.73625          K = 13120347 (0x4B48335B), w = view-space depth
```

- K and the −66.73625 come from P's rows 2 and 3. They are the same in the attract, mid_fight and fight4
  captures.
- **Inferred:** this is `Z = 65535·n·(f − w) / (w·(f − n))` with n = 200 and f = 196600: Z = 65535 at the
  near plane, 0 at the far plane, and larger Z is nearer, which matches ZTST GEQUAL.
- The 16-bit Z buffer stores the `ftoi4` integer's low 16 bits of the 24-bit Z field (PSMZ16S). **Inferred**
  from the format, not tested against VRAM.

## 4. Verification record

Interpreter vs GS (`build/vp_replay.py`, then `vp_fit.py`/`vp_cmp.py`), on the attract capture:

- The RAM frame and the GS-dump frame differ by one camera update. A camera delta X was fitted on strips
  with unique ST signatures; the residual is 0.03 px.
- Vertex colours: exact on all valid vertices.
- Fog: exact on 814 of 820 strips.
- ADC: exact on 797 of 820 strips.
- Z: |ΔZ| ≤ 1 on 94%.
- XY: within ≈ 3/16 px, which is the fit noise.

Spec model vs interpreter (`build/vp_model.py`, bit-exact per run). Every non-exact run differs only in the
unobservable vertex-0/1 ADC.

| Program | Capture | Runs | Exact |
| --- | --- | --- | --- |
| 0x295 | attract | 1783 | 1704 |
| 0x295 | mid_fight | 889 | 878 |
| 0x65 | | 81 | 73 |
| 0x456 | | 174 | 174 |
| 0x3ED | | 149 | 149 |
| 0x37D | | 8 | 7 |

**Mutation check:** three planted mutants were all caught by the model comparison: a wrong header
constant, the diffuse `max` changed to `abs`, and the `t` sign flipped.

## 5. Unknown / open

- The filler of the colour rows `xf+0xD0..+0x10F` (light colours, fog slope, ambient).
- Texgens 2/3, 4, 5/6, 8 and 9 and colour modes 3–5 are not exercised in these captures.
- 0x3B9 and 0x780, and the second XYOFFSET/SCISSOR pass.
- The exact EFU (`ERSQRT`, `EATAN`) bit patterns. The interpreter's EFU is IEEE-based and matched the GS in
  every compared vertex, but it is not proven bit-exact on hardware.

## 6. Reproducing

```sh
# VU1 disassembly from the captured micro memory
docker/dev.sh python3 -I tools/vu/vu1.py disasm build/pcsx2_dump/vu1MicroMem.bin > build/vp_vu1.asm
# Replay the EE DMA chain through VIF1/VU1. The registers come from the PCSX2 internal-state dump.
# VP_CAP captures program inputs and outputs for the model.
docker/dev.sh env VU_REGS="build/pcsx2_dump/PCSX2 Internal Structures.dat:3ca0" VP_CAP=295,65,456,3ed,37d \
  python3 -I build/vp_replay.py build/pcsx2_dump/eeMemory.bin build/pcsx2_dump/vu1MicroMem.bin \
  build/pcsx2_dump/vu1Memory.bin 103ad0 100000 build/pcsx2_dump/attract.gs
# Spec model vs interpreter
docker/dev.sh python3 -I build/vp_model.py 295 build/vp_caps.pkl
```

DMA chain start: tag `0x103AD0` in the attract capture, `0x105610` in `mid_fight_mem.bin`. Scratch probes
(gitignored): `build/vp_*.py`.
