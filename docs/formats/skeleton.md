# Character skeleton and skinning (J3)

Status: the skeleton and skinning are **verified** (2026-12-03, recs 321, 393, 417, 513, 537). Motion is
**open** (§5). Each fact is marked **verified** (with the scratch command), **inferred** or **unknown**. The
scratch scripts are in `build/sg/` (not committed). Offsets are from the CHRTK4 container start
([chrtk4.md](chrtk4.md)).

## 1. Where the skeleton lives

The skeleton is a table inside the **CHRTK4 container** (blk3), at **+0xe0**: one 32-byte entry per bone.
Neither blk0 nor blk6 holds it.

- **blk0 is not a skeleton container.** Its `01 00 00 00 | 0x40000000 | 0xeeee` header is a GIFtag
  (NLOOP=1, NREG=4, A+D). The "tags 0x50–0x53" are the GS register numbers BITBLTBUF, TRXPOS, TRXREG
  and TRXDIR, so blk0 is a run of **texture packets**: the character's atlases and CLUTs
  ([texture_packets.md](texture_packets.md) §1, chrtk4.md §Texture binding). This was verified on rec 321:
  the packets at blk0+0x0 and +0x9260 decode to the atlases the mesh samples.
- **blk6** has a different role (§5).

| Header field | Meaning |
|---|---|
| +0x64 | **111**, the number of standard bones. This is the same in all characters checked. |
| +0x68 | the number of character-specific extra bones: 17 (rec 321), 9 (393), 9 (417), 43 (513), 11 (537) |
| +0x70 | offset of the end of the bone table (+0xe0 + 32 × bone count, e.g. 0x10e0 on rec 321) |

Bone entry (32 bytes, bone *i* at +0xe0 + 32·*i*):

| Off | Type | Field |
|---|---|---|
| +0x00 | i32 | **parent** bone index; −1 = root, or a bone this character does not have |
| +0x04 | f32 ×3 | **translation** in the parent's frame |
| +0x10 | f32 ×3 | **rotation**: Euler angles in radians (x, y, z) |
| +0x1c | u32 | 0xffffffff on all standard bones. Extra bones carry a small id (0, 1, 2, 0x14, … / 0x3e8…; meaning **unknown**). |

**Checks (verified, scratch `build/sg/sk5.py`):**

- On all 5 characters, bone count = +0x64 + +0x68.
- Every parent index is lower than its child's (one forward pass resolves the hierarchy).
- The single root is bone 0.
- The parent array of the 111 standard bones is **identical** on recs 321, 417, 513 and 537. Rec 393
  marks bones 85–110 with parent −1 (it has no face bones).

## 2. Bind pose

The world transform of each bone, in row-vector form (`p' = p · R + t`), is:

```
R_local = Rx(rx) · Ry(ry) · Rz(rz)
    Rx = [[1,0,0],[0,c,s],[0,−s,c]]     (c, s = cos, sin of rx)
    Ry = [[c,0,−s],[0,1,0],[s,0,c]]
    Rz = [[c,s,0],[−s,c,0],[0,0,1]]
R_world(i) = R_local(i) · R_world(parent)
t_world(i) = t(i) · R_world(parent) + t_world(parent)
```

**Choosing the convention (verified, scratch `build/sg/sk3.py`):** I scored 12 conventions (6 axis orders,
with and without transposing). The score is the mean distance of every single-bone vertex from its bone's
segment.

| Convention | Mean distance |
|---|---|
| order x·y·z | **72.5** (best) |
| order y·x·z | 72.9 (most angles are 0 or ±π/2) |
| order x·z·y | 237.9 |
| transposed forms | ≥ 737 |

The rest pose (rec 321, verified `build/sg/sk4.py`) is a T-pose with +Y up, in model units:

| Joint | Position |
|---|---|
| bone 0 (root) and bone 1 (pelvis) | the origin |
| spine (bones 2, 3, 4) | y = 156, 432, 528 |
| head end (bone 22) | y = 791 |
| shoulders (bones 5 / 9) | x = ∓120, y = 420 |
| arm chains | upper arm (6/10) at ∓246, elbow (7/11) at ∓583.5, wrist (8/12) at ∓842.3 |
| hips (bones 14 / 18) | x = ∓100, y = −160 |
| knees (15/19) | y = −600 |
| ankles (16/20) | y = −1040 |
| toes (17/21) | y = −1120, z = 166 |
| foot ends (23–26) | y = −1197 |

The mesh's lowest vertex is at −1199, and its bind-pose vertices sit on these bones.

**Standard bone layout:** the parent array is verified. The roles below are **inferred** from the
positions.

| Bones | Role |
|---|---|
| 0 | root |
| 1 | pelvis |
| 2–4 | spine, chest, neck |
| 22 | head end |
| 5–8 / 9–12 | shoulder, upper arm, forearm, hand chains |
| 13–21 | hip, thigh, shin, foot, toe chains |
| 23–26 | foot ends |
| 27–35 | torso helpers on bone 2 |
| 36–46 | arm twist and helpers |
| 47–54 | leg helpers |
| 55–69 / 70–84 | five 3-bone finger chains on each hand (8 / 12) |
| 85–110 | face (jaw on bone 85 and helpers, parented to 4) |

The extra bones (111+) hang off bones 2, 4, 12, 13, 15 or 19, and form chains of up to 3. **Inferred:**
these are per-costume secondary bones such as coat tails, hair and straps.

## 3. Skinning (verified)

- **Per vertex:** the CHRTK4 batch gives 4 weights and 4 local bone indices *s* (chrtk4.md §Batch VIF
  stream). The weights sum to 1, and *s* = 0 never has a non-zero weight.
- **Local to global bones:** each node group's **f2 = 1 nodes** list skeleton bones in order. Local bone
  *s* is skeleton bone `list[s − 1]`.
  - The loader points each node at `matrix_buffer + 0x40 · bone` and sets its VIF code to
    `UNPACK V4-32 ×4 → VU1 0xe + 4k` (k = the node's position in the group). The vertex's patched slot
    is `4s + 10`, the same address.
  - Verified on the loader diff (chrtk4.md §Node lists).
  - Every weighted influence on all 5 characters maps through a list entry (0 unmapped).
  - The number of skeleton bones actually used by vertices is 114 / 86 / 77 / 133 / 106.
- **The matrix buffer** holds one 4×4 f32 row-vector matrix (0x40 bytes) per skeleton bone, and is the
  **final skinning matrix**: `p_out = Σ w · (p_bind · M[bone])`.
  - The bind-pose inverse is already folded in. The DMA list sends the matrices to VU1 unchanged, so the
    game builds `inverse(bind) · pose · view` on the EE (**inferred**: the camera part, from the
    translations).
  - Verified on `char2.p2s`: rec 321's buffer is at EE **0xb14fc0**, found through the relocated `f1`
    of the copy at 0x9a4f10.
  - Applying the live matrices directly gives a median spread of **21.7 units** between bones on a
    multi-bone vertex (90th percentile 95.5). Applying `inverse(bind)` first gives 257.9, so the inverse
    is not applied twice (scratch `build/sg/sk7.py`).
- **Renders (verified):**
  - `build/sg/crender_pose.py 321 live` skins every strip with the live matrices. It gives a coherent,
    textured fighting stance seen from behind: the guard up, the knees bent, the feet planted.
  - With the bind pose and a test rotation, `bend7:1.2` bends one forearm and `bend14:0.8` lifts one leg.
    In both, only that limb moves.
  - Output files: `build/sg/chr321_live.png`, `chr321_bend7_1.2.png`, `chr321_bend14_0.8.png`.

## 4. VU1 memory layout during a batch (verified addresses)

| VU1 qword | Content |
|---|---|
| 0x00–0x04 | GS state header (ALPHA, CLAMP, TEX0, TEST) |
| 0x05… | strip GIFtags and `{s, t, vtx}` records |
| 0x0a + 4s | skinning matrix of local bone *s* (s = 1..20, i.e. 0x0e–0x5d) |
| 0x5e + 4i | vertex *i*: position, normal, weights, bone slots |
| 0x29e | per-batch V4-8 colours (**unknown**) |

## 5. Motion (open)

To be filled: blk6, the motion records and the keyframe framing.
