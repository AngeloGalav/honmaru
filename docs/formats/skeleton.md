# Character skeleton and skinning (J3)

Status: the skeleton and skinning are **verified** (2026-12-03, recs 321, 393, 417, 513, 537; invariants on
all 110 CHRTK4 records). The motion framing (banks, moveset references) is **verified**; the motion
payload codec is **open** (§5). Each fact is marked **verified** (with the scratch command), **inferred** or **unknown**. The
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
- Every parent index is lower than its child's on these 5 records. **Not universal:** in recs 543/544,
  753/754 and 759/760 a few extra bones (111+) point to a *later* extra bone (e.g. rec 543: 111 → 138).
  The tree is still acyclic there, so resolve parents recursively or in topological order, not in one
  forward pass.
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

**All 110 CHRTK4 records (verified, scratch `build/sg/sk9.py` over the record list in
`build/bone_inventory.csv`):**

- Every container has +0x64 = 111 standard bones.
- The standard parents are always lower than their children, and every hierarchy is acyclic.
- Every weighted vertex influence maps through the f2 = 1 list, with 0 failures.
- Skeleton sizes range from 111 to 156 bones, by costume:

  | Bones | Containers |
  |---|---|
  | 111 | 11 |
  | 112 | 18 |
  | 116 | 15 |
  | 121 | 21 |
  | 122 | 13 |
  | other counts | the rest |

- The CSV's `max_bone` = 20 is the **local** batch index *s* (≤ 20 per node group), not the skeleton
  size.
- In a 2-costume record (e.g. rec 322), each CHRTK4 carries its own copy of the skeleton table. The two
  copies have the same size.

## 4. VU1 memory layout during a batch (verified addresses)

| VU1 qword | Content |
|---|---|
| 0x00–0x04 | GS state header (ALPHA, CLAMP, TEX0, TEST) |
| 0x05… | strip GIFtags and `{s, t, vtx}` records |
| 0x0a + 4s | skinning matrix of local bone *s* (s = 1..20, i.e. 0x0e–0x5d) |
| 0x5e + 4i | vertex *i*: position, normal, weights, bone slots |
| 0x29e | per-batch V4-8 colours (**unknown**) |

## 5. Motion data: banks, moveset references and the decoded channels (codec run in the harness)

### 5.1 Where the motions are

| Record | Role |
|---|---|
| **Per-character bank** | Block 0 of the character's 5-block record. For rec 321 that is rec 320, which is byte-identical to recs 280 and 326. The fight4 character uses rec 416. |
| **Shared bank** | **Rec 18**, which starts directly with a bank: 1,665 entries. |
| **Moveset** | The character's d5 record (rec 319 for rec 321; decompressed, a {count, offset} section table at +0xd8 …). It refers to motions in both banks. |

Records 279–318 are 20 {d5 moveset, 5-block record} pairs. From 319 on, each character set is {d5,
5-block, model, 2-costume model, two more records (**unknown**)}.

### 5.2 Bank layout (verified on rec 320 block 0, rec 416 block 0 and rec 18)

| Off | Type | Field |
|---|---|---|
| +0x00 | u16 | 1 |
| +0x02 | u16 | **n** = number of motion entries: 275 (rec 320), 1,152 (rec 416), 1,665 (rec 18) |
| +0x04 | u16 ×2 | 23, 23: the number of channels, twice |
| +0x08 | u32 × n | motion offsets from the bank start. Entries may repeat (aliases): rec 320 has 192 distinct motions, rec 18 has 683. |
| then | u16 × 23 | per-channel **type code**: 12, 12, 8, 8, 8, 8, 12, then 8 × 16 (§5.5: 12 = translation, 8 = quaternion). Not a byte size. |
| then | u16 × 23 | channel → bone map: 0, 1, 2 … 22 (identity onto standard bones 0–22) |
| first offset | | motion data |

- **Channels:** the 23 channels are **not** skeleton bones 0–22 one to one: 3 are translations and 20 are
  rotations (§5.5). Fingers, face, helpers and extra bones are not driven by this bank.
- **Motion header:** each motion starts with a **u16 frame count** (rec 320: 15–255 frames; rec 18:
  3–255). The s16 after it is the first value of the first-frame block (§5.7), not a header field.
  Reading the first word as a u32 gives nonsense for 55 of rec 320's 192 motions.
- **Payload:** first- and last-frame blocks, a segment table, then delta-coded bit streams, 30–72
  bytes per frame (median about 62). Decoded in §5.7.

### 5.3 Moveset → motion references (verified, `char2.p2s`, scratch `build/sg/mot3.py`; addressing re-verified from code 2026-12-03)

On the disc, a motion reference in the moveset is the u32 **`bank << 14 | index`**:

- bank 1 = the character's own bank;
- bank 2 = the shared bank, rec 18.

The loader replaces it with the motion's EE address. Check on the resident copies in `char2.p2s` (rec 319
at EE 0x13a7440, rec 320 at 0x1739f80, rec 18's bank at 0x3c61a8 − its motion 0x22 offset 0x2ada8):

- **1,049 of 1,049** motion-start pointers in the rec 319 copy come from a disc word equal to
  `bank<<14 | index`: 272 own-bank and 777 shared-bank references.
- The pointers sit in records of stride 0x34. **Base correction (2026-12-03):** the record base is
  0x10 higher than the scan assumed — the motion pointer is at **record +0x00** and the frame count
  (byte) at **record +0x1c**, per the code below; the old "+0x10/+0x1c/+0x2c" described the same
  records from a base 0x10 too low.

**Record addressing (verified from code, mid-fight save states).** `fn @ 0x001A0250(fighter, id)`
maps a move id to its stride-0x34 record:

- header = fighter+0xb8 (current context) or fighter+0x54 (own character);
  **record = header+0x11c + id × 0x34**, valid for `id < header+0x120` (record count);
- ids with bit 0x8000 are indirect: `fn @ 0x001A0360` reads `header+0x14 + (id & ~0x8000) × 4`
  (a u32 indirection table) and looks that id up instead;
- out-of-range ids fall back to the other fighter's tables (fighter+0x60 → opponent).

**Record fields (verified):** +0x00 motion EE pointer (474 of 1415 patched in the mid-fight shared
array; the rest hold raw references — **unknown**); **+0x1c frame count byte — equals the motion's
u16 frame count in 474/474 patched records**; +0x0c, +0x18, +0x24 hold sub-table pointers, +0x04,
+0x08, +0x10, +0x14, +0x28 flag/parameter words (roles open — the frame-data hunt continues with
the hit/damage sub-tables). The fighter's **current record** sits at fighter+0xbc/+0xc0 (set by
`fn @ 0x001A16F8` init and `fn @ 0x001A25A8` move setup) and the per-frame animation update
`fn @ 0x001833D0` samples its motion at the fighter's time float (+0xa8) through the §5.7 decoder.

**Port.** `core/fight/moveset.cpp` (`t4r::fight::moveset_record` / `moveset_indirect` /
`move_attr_entry` / `move_hit_condition`) reproduces `fn @ 0x001A0250`/`0x1A0360`/`0x1A13A8`/
`0x1A4298` operation for operation; the diff tests build synthetic fighter/header/record layouts
in emulated RAM (no game data) and map random in-range, out-of-range and indirect ids, random
hit-condition lists (requirement flags 0x18/0xe9, unsigned ids above 0x107, short-circuit
failures) through both sides, comparing the whole RAM image afterwards. The hit-condition walk
takes the requirement evaluator as a callback (`fn @ 0x001B5088` is not ported yet); the test
installs one synthetic predicate as an HLE stub on both sides.

**First field semantics (2026-12-03, from the move-setup consumer).** At move start `fn @ 0x001A25A8`
copies **record+0x04** and **record+0x08**
(move-flag bitfields: bits 0xb–0xf → fighter+0x171, bit 0x100 tested, low short → fighter+0x154) into the
fighter. **Correction (2026-12-03, later the same day):** record+0x18 is **not** a per-bone table — it is
the **hit-condition list** `{requirement-list ptr, damage, reaction ptr}` (stride 12; the 0x107 that
`fn @ 0x001A13A8` scans for is the requirement-list terminator), and record+0x2c/+0x30/+0x31 hold the hitbox
bones and the first/last active frames. Full field table, verified on three attacks in whole-frame replays:
**[docs/specs/frame_data.md](../specs/frame_data.md)**. (The earlier note that repeating
`--call 1DF968` replays the fight was wrong: that is the sub-12 round routine; the replay recipe is in
`docs/specs/main_loop.md`.)

### 5.4 Open (next)

1. **Bit-exact quaternions** (§5.7): the scratch decoder is within 1.7e-5 of the original, but only the
   translations are bit-identical. The order of float operations inside the rotation helpers (0x1D68C0,
   0x1D5C60, 0x252B88) decides the last bits; the C++ port's differential test against 0x1856B8 settles it.
2. **The skinning buffer** (§5.8): closed for J3. It is a render-time VU1 matrix palette indexed by
   draw-batch slot, not an animation reference. Its writer and its slot→bone table belong to the
   renderer (J5) and are **unknown**.
3. **Channel 6's geometry:** what the solve of nodes 1 and 2 computes from ch6.x and the constants at
   EE 0x32A520 (§5.8). Port 0x182D28 with a differential test rather than re-deriving it.
4. The moveset record fields: active frames, hitbox bones, hit conditions and reactions are now in
   `docs/specs/frame_data.md`; +0x0c (cancels, inferred), +0x10/+0x14/+0x20/+0x24/+0x28 remain open, as do
   the two records after the 2-costume model (**unknown**).
5. blk6, 82,400 bytes in rec 321. Its header is {0, 0, f32 100.0, 0, 0x2b0, 1, 0x13f3, 8}, followed by
   (x, y, z, 1.0) vec4 data and VIF UNPACK codes (`…6c` at +0x141a0): a second VIF mesh (a shadow or LOD
   model, **inferred**). **Unknown**, and not part of the skeleton or motion.
6. The extra bones' tag field, and how bones 23–110 and the extra bones are driven (the hands and face
   use other banks: 15 and 38 channels, §5.5).
7. Playback rate — **closed (2026-12-03, verified):** the motion clock steps by player+0xCC (0x1000 = one
   frame) once per player update (§5.8), and the player update (`fn @ 0x001A25A8` via the fight update
   `0x19AA48`) runs once per main-loop iteration — in whole-frame replays the clock (player+0xAC) of both
   fighters advanced by exactly 0x1000 per iteration over 40–80 iterations, never twice. Each iteration
   starts on the VBLANK-start interrupt (`AddIntcHandler(2, 0x22A178)` clears the flag the loop waits on),
   so motions play at one frame per field (59.94 Hz NTSC) unless a frame overruns, which slows the game
   rather than skipping updates (`docs/specs/main_loop.md`, "Frame pacing and vsync").

### 5.5 Decoded channels (verified by running the original decoder in the diffharness)

The decoder is the routine at **0x1856B8**, called with (destination, bank address, motion index, f32
time). It writes one 16-byte record per channel (23 records for a body bank). It was located statically
(it is the routine that reads bank+2 and skips `8 + 4n` bytes to the type table) and run with
`t4r_diffharness --call 1856B8 i:<dest> i:<bank> i:<index> f:<time> --load <bank>@<bank> --dump …`.
Scratch: `build/sg/mc12.py`, `decall.sh`, `mc13.py`–`mc19.py`.

| Channel | Type code | Record | Rec 320 motion 1, frame 0 |
|---|---|---|---|
| 0 | 12 | translation (x, y, z, ·): root travel. z moves forward over a walking motion (0, 21, 77, 165, 273 …). | (0, 0, 0) |
| 1 | 12 | translation: pelvis height on y (motion 5: 830, a crouch) | (0, 1115, 0) |
| 6 | 12 | translation: (−400, 0, 0) in 851 of 875 motions. Role **unknown**. | (−400, 0, 0) |
| 2–5, 7–22 | 8 | unit quaternion (x, y, z, w) | e.g. ch 15 (0, 0, 0.83, 0.56) |

- **Type codes, verified by the code path** (the face-bank consumer's jump table, entry = code − 1):
  1, 2, 3 = one rotation about x, y or z; 4 = three rotations (x, y, z); 5–8 = quaternion to matrix;
  9–12 and 17–20 = translation (matrix row 3); 13–16 = ignored. The body bank uses 8 and 12 only.
- **Quaternion → matrix** (the routine at 0x252C28, run in the harness on a unit quaternion), row-vector,
  rows: `[1−2(y²+z²), 2(xy−wz), 2(xz+wy)]`, `[2(xy+wz), 1−2(x²+z²), 2(yz−wx)]`,
  `[2(xz−wy), 2(yz+wx), 1−2(x²+y²)]`. The harness output matched this formula to 4 decimals. The routine
  writes three rows and leaves row 3 alone; the caller writes the translation row and its w = 1.
- **Time is in frames.** Fractional times interpolate between neighbouring frames: **slerp** along the
  shortest arc for quaternions, linear for translations (§5.7).
  t ≥ frame count − 1 returns the last frame. The 30 vs 60 fps playback rate is **unknown**.
- **Exact payload consumption (verified, `build/sg/mc12.py`):** XOR-ing bytes and re-decoding every
  frame shows the last byte the output depends on, and that bytes past the motion change nothing.

  | Motion | Offset, size | Frames | Last byte used | Unused tail |
  |---|---|---|---|---|
  | rec 320 #1 | 0x3728, 0xcf0 | 85 | 0x4417 | 0 |
  | rec 320 #5 | 0x6b08, 0x458 | 20 | 0x6f5d | 2 bytes (00 00) |
  | rec 18 #0x22 | 0x2ada8, 0x3784 | 250 | 0x2e52a | 1 byte (01) |

  Motions start 4-byte aligned, so the tails are **inferred** alignment padding.
- **Plausibility, start → end:** rec 320 #1 (85 frames) ends where it starts: the pelvis
  is at 1115 on frames 0 and 84 (1119 in between), and the elbows and knees are within 0.6°, so it looks like a loop. Rec 320 #5 holds a crouch: the pelvis at 830 → 829, knees about −94° and −88°.
  Rec 18 #0x22 travels (root z 1 → −922), the pelvis drops 1070 → 1042, and the elbows go from 99°/87° to
  64°/57°.
- The hand banks (15 channels, the routine at 0x184028) and the face banks (38 channels, the routine at
  0x183B88, channel → bone table at EE 0x2DA4E0: bones 85–110) use the same decoder.

### 5.6 Channel → bone mapping (verified: engine table; first inferred from char2)

**Verified (code and table):** the pose builder writes each quaternion channel c = 3…22 as a rotation
matrix into node `table[c]`, where `table` is the s16 array at EE 0x2DBA00 (§5.8):

| Channel | 3 | 4 | 5 | 7 | 8 | 9–12 | 13–16 | 17–19 | 20–22 |
|---|---|---|---|---|---|---|---|---|---|
| Bone | 0 (root) | 1 | 13 | 3 | 4 | 5–8 | 9–12 | 14–16 | 18–20 |

Channels 0, 1, 2 and 6 are handled separately. Bones 2 and 22 and the toes (17, 21) are not driven by the
bank. The inferred mapping below agrees for every limb channel, and for 4 → 1 and 5 → 13.

The original inference follows.

Live local rotations come from char2's skinning buffer (§3): `R_local = R_world(b) · R_world(parent)ᵀ`,
with `R_world = bind world · skin matrix`. In that pose, the elbows (bones 7, 11) and knees (15, 19)
rotate purely about z, and the toes (17, 21) and head (22) sit exactly at bind. In every decoded motion,
channels 11, 15, 18 and 21 are pure-z quaternions. That fixes the limbs:

| Channels | Bones |
|---|---|
| 9, 10, 11, 12 | right arm 5, 6, 7 (elbow), 8 |
| 13, 14, 15, 16 | left arm 9, 10, 11 (elbow), 12 |
| 17, 18, 19 | right leg 14, 15 (knee), 16 |
| 20, 21, 22 | left leg 18, 19 (knee), 20 |
| 4 | pelvis 1 (inferred, strong: 15.8° mean over the 20 best frames, the next bone over 38°) |
| 5 | hips 13 (inferred, strong: 10.9°, the next over 100°) |
| 7 | a spine bone, 2 or 3 (15.5° / 19.4°; **open**) |
| 8 | neck 4 (weak: 38.5°, against 43.8° for the pelvis) |
| 2, 3 | **root-level, inferred** (below): not matched to a bone. Verified since: 3 → bone 0 (root); 2 is not in the table |

The local rotation is the quaternion's matrix as-is (`abs`). Composing it with the bind rotation on
either side is worse. Toes 17 and 21 are never driven.

Channels 4, 5 and 8 never come near identity (20–180°), like the 120° bind rotations of bones 1, 13
and 4. Over all 51,982 frames:

- channel 2 is identity in 93% of frames, and otherwise rotates only about the vertical axis (±y, up
  to 180°): a whole-body yaw;
- channel 3 is identity in 54%, and otherwise rotates about x or y through large angles: a whole-body
  tumble (falls, throws, **inferred**);
- channel 7 stays under 84°.

The mapping in the table above comes from scoring all 720 assignments of channels {2, 3, 4, 5, 7, 8}
to bones {1, 2, 3, 4, 13, 22} over the 20 best limb-matched frames (`build/sg/mc25.py`). Channels 2 and 3
tie there, because both are identity in those frames.

**Evidence.** All 51,982 frames of rec 320 (192 motions) and rec 18 (683) were decoded in the harness and
scored by the mean angle between the decoded and live locals of the 14 limb bones:

- with the mapping: best **8.7°** (rec 18 motion 1023, frame 30), 1st percentile 12.5°, median 33.1°;
- with left and right swapped: best 46.7°, median 67.9°;
- earlier tries, on fewer frames: an identity channel = bone map (rec 320 motion 1, all frames, plus
  frame 0 of every rec 320 motion) never went below 83°; reading the raw header blocks as Euler triples
  never went below 75°.

**Not exact:** no single frame reproduces the live pose. A 40/60 normalised blend of two candidate frames
reaches 4.8°, consistent with a pose caught mid-transition, but that fit has free parameters and proves
nothing. **Open:** the char2 player's current motion state; bar (b) of the codec brief is not met.

### 5.7 The payload codec (verified: a scratch decoder reproduces the original's output)

Scratch decoder: `build/sg/mcodec.py`, written from the facts below. Checks: `mc20.py`, `mc24.py` and
`mc27.py`. The original routines were read for structure only.

**Motion layout.** All offsets are from the motion start, with n = channels (23) and N = frame count.
"Word" means u16.

| Off | Size | Content |
|---|---|---|
| +0 | u16 | N |
| +2 | 3n × s16 | **frame 0** values: x, y, z per channel, channel-major |
| +2 + 6n | 3n × s16 | **frame N−1** values |
| +2 + 12n | ⌈(N−2)/16⌉ × u16 | **segment table**: the start of each 16-frame segment, in words from the motion start |
| then | | the segments, back to back; the first starts right after the table |

**Choosing the data for frame f:**

| Frame | Source |
|---|---|
| f + 1 ≥ N | the frame N−1 block |
| f = 0 | the frame 0 block |
| otherwise | k = f − 1, segment s = k >> 4. Start from the **frame 0 values**, then apply (k & 15) + 1 steps of segment s to each value. |

A segment therefore rebuilds frame 16s + j from frame 0. Over every sub-stream of both banks, the first
step is code 0 ("unchanged", 35%), code 7 ("absolute", 34%) or a delta (31%).

**A segment holds one sub-stream per value** (3n of them, in value order). Each sub-stream is
word-aligned, and bits are read **LSB first** across consecutive little-endian words:

- Bits 0–8: the sub-stream's length in words, header word included. The next sub-stream starts that
  many words after this one's header word.
- Then one step per frame:
  - Read a 4-bit **code** c.
  - If c ≥ 8, read 4 more bits r. The step uses code c − 8, and the **next r + 1 steps reuse it**
    without reading a code; each still reads its own operand bits. The repeat count is reset at the
    start of every sub-stream.
  - Codes, with operand bits read as an unsigned field u:

    | Code | Effect on the value v |
    |---|---|
    | 0 | none |
    | 1 | v += (u6 − 84) << S |
    | 2 | v += (u4 − 20) << S |
    | 3 | v += (u2 − 4) << S |
    | 4 | v += (u2 + 1) << S |
    | 5 | v += (u4 + 5) << S |
    | 6 | v += (u6 + 21) << S |
    | 7 | v = (12-bit signed) << S (absolute) |

    S = 4 for quaternion channels (types 5–8) and 2 for the others. Results wrap to s16.

**Values → records** (one 16-byte record per channel):

- **Translation (type 12):** (float(x), float(y), float(z), 1.0). Bit-identical to the original.
- **Quaternion (type 8):** angles a = (s16 × π) × 2⁻¹⁵ (two chopped muls; ±32768 = ±π). x and y set the
  rotation **axis** and z the **angle**:
  - axis = (sin a_y · cos aₓ, −sin aₓ, cos a_y · cos aₓ). This is row 2 of Rx(aₓ)·Ry(a_y) in the
    skeleton's row-vector convention, i.e. the z axis tipped by x then y. Built on VU0 by fn_1D68C0
    (aₓ) then fn_1D5C60 (a_y); the axis is the third quad (buf+0x20).
  - q = (axis · sin(a_z/2), cos(a_z/2)), by fn_252B88 — which calls the **SDK** sinf (0x297B30) and
    cosf (0x297988) for the half angle, not the game polynomial.
  - **Operand order matters:** the EE multiplier is not commutative under its quirk, so the axis muls
    take the sin/cos-a_y pair on the left (the original's `vmulaz` has vf28 = the a_y sincos there).
    Negations the original does as `0 − x` (vsubq) keep +0 where a bit-flip would give −0.
- **The game's sin/cos for the axis angles** (fn_1D4C60, VU0): y = π/2 − |a|; cos a = y + C3y³ + C5y⁵ +
  C7y⁷ + C9y⁹ with C3 = −0.16666657, C5 = 0.0083330255, C7 = −1.9807414e-4 and C9 = 2.6018870e-6
  (the four coefficients are one quad at 0x2B6330). The terms are added from C3 upward, each product
  formed as ((C·y)·y²)·y²…; then sin a = ±√(1 − cos²a) via `vsqrt`, with the sign of a. Near 0 this
  loses precision: sin(±3 units) is exactly 0.
- **The SDK libm** (all reproduced bit-exact in `core/disc/motiondec.cpp`, swept by diff test):
  sinf 0x297B30, cosf 0x297988, acosf 0x298228, sqrt 0x299310 (bit-by-bit, rounds up when inexact),
  the sin polynomial 0x299EF0 (flag 1 = sin(hi+lo) with the lo·cos correction), the cos kernel
  0x299448 (Kahan hi+lo), and the π/2 argument reduction 0x298F30.

**Fractional time t:** f = ⌊t⌋ and fraction φ = t − f (fn_00297A90's bit-mask trunc). If φ < 1e-5,
frame f alone is used. Otherwise frames f and f + 1 are both decoded and blended:

- translations: a(1 − φ) + bφ (EE float);
- quaternions: **slerp along the shortest arc** (0x252D38): dot in EE float left to right, clamped to
  [−1, 1]; θ = acosf(|dot|) via the acosf wrapper 0x297CA8; b's coefficient negated when dot ≤ 0;
  |θ| < 1e-5 copies a; else out = (a·sin(θ(1−φ)) + b·sin(θφ)) · (1/sin θ).

**Verification (bit-exact):** `core/disc/motiondec.cpp` reproduces the original 0x1856B8 **byte for
byte**. The diff test `motion_codec` (rec 320 body bank, integer and fractional times) reports
max_abs 0 over 27600 samples; a full-bank sweep (all 192 motions, 1 377 884 floats) is 100%
bit-identical; `motion_libm` and `motion_axis` sweep the SDK and VU0 trig bit-exact.


### 5.8 The body pose pipeline and the live match (verified in the harness on full char2 RAM)

**Pipeline** (per player, all in the harness on `build/sg/ee_char2.bin`):

1. **Player update** (the routine at 0x1833D0, argument = player struct; char2's two players are
   0x2a95b0 (122 bones) and 0x2aa4d0 (rec 321, 111 bones), listed at EE 0x356a50).
   - It decodes or blends the body channels into a **single static 23-record buffer at EE 0x2DBA50**,
     shared by both players. The routines it calls for this are 0x1847D0 and 0x182CC8 (twice), plus
     0x1852E0.
   - It then calls the per-character pose update.
2. **Per-character pose update** (0x183170, same argument).
   - 0x182D28 writes the body: for c = 22 down to 3, node[table[c]] ← quaternion→matrix
     (0x252C28) of record c. The nodes are those of the animation struct (player+0xF08 → +0x18C),
     stride 0x90: local 4×4 at +0x00 (translation row +0x30), world 4×4 at +0x40, parent pointer at
     +0x80.
   - The face (0x183B88, 38 channels → bones 85–110), hands (0x1842F8, 15 channels each side) and a
     10-channel layer (0x2586A8) follow.
   - Then one of two body variants (0x187808 / 0x18B5E8) composes the world matrices.
   - Run alone on the capture, it executes 1.8 M instructions with no trap.

**Live match:** in char2.p2s the 0x2DBA50 buffer is **rec 320 motion 27 at frame 54**. My decoder (§5.7)
reproduces it to 1.5e-7 on every quaternion and the pelvis height (1026). The best single integer frame
is 0.026° off, and t = 54.01 fits best; it is unclear whether that small offset is a real fraction or
float noise.
- Postprocessing in the buffer: root z is **negated** (stored −279 against the decoded 278.96), and
  translation records have w = 0.
- The state behind it, in player 0x2aa4d0:
  - u16 move ids 0x176 / 0x177 at +0x80;
  - u16 frame counters at +0x92… reading 54 and 55;
  - f32 55.0 at +0xa4 and +0xa8;
  - copies of pelvis y and root z at +0x70.
- The moveset record for move 0x176 (EE 0x13d7ea4, stride 0x34) holds motion 27's EE address at +0x10
  and its frame count (60) at +0x2c.

**Motion clock (verified, code; values from char2):** player+0xAC is the clock in 20.12 fixed-point
frames (0x37000 = 55.0).
- The clock routine 0x1A25A8 adds the step at player+0xCC once per call. In char2 the step is 0x1000,
  one motion frame. In one branch, taken when player+0x14A > 0, the step is forced to ±1 (1/4096
  frame).
- It then sets f32 player+0xA4 = clock × 2⁻¹² (constant 0x39800000) and u16 player+0x94 =
  ⌈clock / 4096⌉ (at least 1).
- player+0xA4 is clamped to the byte at +0x1C of the record in player+0xC0.
- The player update decodes the body at **t = player+0xA4 − 1** (0x1833D0: `sub.s` of 1.0 before
  0x1847D0 / 0x1852E0). In char2 that is 55 − 1 = 54, the frame the buffer matched.
- So motion data advances one frame per player update at step 0x1000. Other step values give slow or
  fast motion. Updates per vsync: **unknown** (§5.4 item 7).

**Channels 0 and 1, root motion (verified, code):** the player update decodes channels 0 and 1 at
t − 1 into a separate 2-record buffer at EE 0x2DBA30.
- It copies them to player+0x24…0x2C and +0x30…0x38, and their sum to player+0x6C…0x74. In char2,
  +0x70 = 1026 and +0x74 = −279.
- A second decode (when player+0x198 is set) at time player+0xA8 − (player+0xCC)·2⁻¹² − 1, into the
  stack, gives the root displacement over the step.
- Patching channels 0 or 1 in 0x2DBA50 changes no node in 0x183170 (harness, `build/sg/mc33.py`).
  They drive the character's position, not the skeleton.

**Channel 2, body yaw (verified, harness):**
- 0x1844D8 (argument: pointer to record 2) returns −yaw of the quaternion. Patched to y-rotations of
  30°, −45° and 90°, it returned −0.5235987, +0.7853981 and −1.5707963. Pure x or z rotations return
  0 (`build/sg/mc34.py`).
- The player update stores **player+0x20 = wrap(s16 player+0x7E · 2π/65536 + that value)**. The
  constant at EE 0x355DB8 is 9.5873802e-5 = 2π/65536. 0x251940 wraps to (−π, π]: 4.0 → −2.2831855.
- In char2, +0x7E = 8175 and ch2 = identity, so +0x20 = 0.7837683 after the update. The capture holds
  −0.2178253 from before it.
- So channel 2 turns the whole body relative to the player's facing. It does not touch the skeleton
  (patching it changes no node in 0x183170).

**Channel 6, spine solve (verified behaviour, geometry not derived):** in 0x182D28, after the node
loop, only **ch6.x** is read. Patching y, z or w changes nothing.
- Changing x re-solves the rotations of **nodes 1 and 2**: bone 2 is the spine bone that the
  channel→bone table skips. Node 3 and the rest of the locals are unchanged (`build/sg/mc35.py`).
  - Example: x = −400 → −200 → 0 turns node 2's first row from (0.978, −0.058, 0.200) to
    (0.979, −0.107, 0.175) to (0.970, −0.205, 0.128).
- The solve uses four constant vectors at EE 0x32A520: (−130, 400, 0), (130, −400, 0), (400, 0, 0) and
  (130, 0, 0), with cross products and normalisation (0x1D4D38, 0x1D4E90, 0x1D4F78).
- Over every decoded frame, ch6.x is −400 in 94% of rec 320 frames and 96% of rec 18 frames. The rest
  are 0, around −270, or −396 to −403.
- **Inferred:** a scalar that bends the lower spine between bones 1 and 2.

**The skinning buffer at 0xb14fc0 is not an animation reference (verified structure, inferred
contents).**
- It is read through a DMA chain at EE 0x9fc070, which the pointer at 0x9a6004 → 0x9fc050 leads to.
- The chain is qwc-4 tags, one 4×4 matrix each, each followed by a VIF UNPACK to VU1 addresses 14, 18,
  22… The body batch uploads entries 1–6, 9, 10, 29–37 and 41–43.
- The entries are orthonormal with camera-space translations (z ≈ 3780). **Inferred:** bone world ×
  view, indexed by **draw-batch matrix slot, not by bone**. Their joint distances from entry 1 do not
  follow bone indices: entry 2 is 47 from entry 1, while bone 2 is 136.5 from bone 1.
- No single view matrix fits them against worlds composed from the rebuilt locals
  (`build/sg/mc36.py`–`mc39.py`). The capture's own node data is half-written (row 0 zero).
- So it is the renderer's palette, possibly from the previous frame. Its writer and slot table belong
  to J5. §5.6's "live locals" and 8.7° residual came from it and are superseded by the 0x2DBA50 match.

**The body writer, 0x182D28(id, f, recs, nodes) (verified: ported as `fight::body_write`, diff test
`fight_body_write`, 2000 randomized iterations bit-exact on two captures; 2026-12-09).** The first
argument is unused. In order:

1. The fighter matrix f+0xE10 ← its pending copy f+0xDD0 (64 bytes).
2. For c = 22 down to 3: node[table[c]] ← quaternion→matrix (0x252C28) of record c. The table is the
   s16[23] at 0x2DBA00: {0, 0, 0, 0, 1, 13, 0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 18, 19, 20}.
   Channel 6 maps to node 0 and writes it, and channel 3 overwrites it afterwards (the loop runs down).
3. N1 = a copy of node 1 (channel 4's rotation). Node 2 ← the rest rotation (0x18D9E0) of
   rest-table entry 2. The rest table is at rig+0x1A0, 12 bytes per node, and equals the skeleton's
   euler angles (verified: every bone, stance_a, both fighters).
4. Four points: A = (−130, 400, 0, 1) and B = (ch6.x, 0, 0, 1) through node 13's local; C = (130, −400,
   0, 1) and D = (400, 0, 0, 1) through N1. The constants are f32[4] at 0x32A520/30/40.
5. Node 1's rotation rows:
   - r0 = normalize(C + A); r1 = D made orthogonal to r0 and normalised; r2 = r0 × r1.
   - Then r0 = normalize(B + D); r2 made orthogonal to r0 and normalised; r1 = r2 × r0.
   - The translation row is kept.
6. E = (130, 0, 0, 1) through the new node 1.
   - Frame: r0 = normalize(C − E), r1 from D − E (Gram–Schmidt), r2 = r0 × r1.
   - Then r0 = normalize(D − E), r2 re-orthogonalised, r1 = r2 × r0.
   - Node 2 = that frame (row 3 = node 2's translation), orthonormalised by 0x2519A0, then times the
     rigid inverse of node 1 (0x18DD88, translation kept).
7. Nodes 17 and 21 (the toes) ← rest rotations from entries 17 and 21 (0x18D9E0).

Helpers:
- 0x18D9E0(dst, e) writes rows 0–2 of Rx(e0)·Ry(e1)·Rz(e2) (row vectors, the same order as the
  engine's `local_rot`) and dst+0x3C = 1.0. Row 3's x, y and z are untouched. The sines come from the
  VU0 polynomial 0x18D968.
- Its y step multiplies the VU0 register vf9 left by the caller by +0, so only the sign of a zero lane
  can depend on earlier code. Diff test `fight_euler_matrix`: 20000 samples, bit-exact.

**Which pass moves which bone (verified, harness on `stance_a` P0: 0x1833D0 run with `--stop` /
`--stub`, nodes diffed against the engine's decode with `t4r_posecmp`):**
- After 0x182D28, every channel-driven node equals the engine's quaternion, except node 1 (and node 2,
  not in the table): the spine solve above.
- 0x18B5E8 (head aim, `fight::head_aim`, ported in J5) changes nodes 0, 3 and 4.
- 0x187808 (body collision, `fight::body_collision`, J4) changes the legs (14–16, 18–20).
- 0x1B8798 changes nothing in a standing pose.
- The capture's own node locals composed with the engine's hierarchy give its world matrices exactly
  (0.0 over every bone). The world error left is therefore all in local passes:
  - the two above;
  - the hands (bones 55–84, 15-channel banks at f+0xEBC/+0xEC0, entries f+0xECC, times f+0xEC4, written
    by 0x184028/0x1842F8, the left hand mirrored into 70–84);
  - the face (85–110, which also moves their translations);
  - the extra bones (111+).

**The world matrices (verified):** 0x183170 writes locals only. After it runs, 87 of 110 nodes fail
W = L·W_parent, so the hierarchy is composed later, outside this call.

Scratch: `build/sg/mc28.py`–`mc39.py` and `memdiff.py`; harness dumps `build/sg/after_183170.bin` and
`after_1833D0.bin`.

**Correction to the sin/cos paragraph (same day, engine port verification).** The engine port
(`core/disc/motiondec.cpp`) reproduced the harness output for **all 192 motions of rec 320** (1,377,884
floats, worst difference 2.4e-7 ≈ 4 ulp, translations bit-identical) and all of rec 18 once the stale
dumps are excluded — and that needed **two sin paths, not one**:

- `cos(a) = P(pi/2 - |a|)` — as above, one path.
- **Axis angles (x, y): `sin(a) = sign(a) * sqrt(1 - cos^2)`** — the paragraph above is right *for
  these*: sin(±3 units) is exactly 0, and sin(±pi) is exactly 0 (P would give 3.3e-3 there).
- **Half angle (z/2): `sin(a) = P(a)`** — the true sine: for pure-z triples the harness qz equals
  `sin(z * pi/65536)` to 9 digits for every z in both banks (12,393 distinct values, worst 1 ulp),
  including z = ±1 where the sqrt path flushes to 0. Recovered axis angles in (pi/2, pi) (from
  (0, y, z) triples: `qx = sin(ay) * sin(az/2)`) match the sqrt path bit-for-bit (e.g. y = -30224:
  recovered -0.24149223 = sqrt model exactly; range-reduced P is off by 10 ulp).

So the original evaluates the axis sincos and the half-angle sincos through different code paths.
`ee_sincos_axis` / `ee_sin_poly` / `ee_cos` in `core/disc/motiondec.h` implement the three functions.

Also verified while porting: the all18 harness dumps contain stale frames for entries 0, 1 and 741
(failed decall.sh runs left the dest buffer's previous content); live harness runs match the port.
The frame-N−1 clamp (`t >= N-1` returns the frame N−1 block) is confirmed live on entry 741 (N=74,
t=73 -> block B (0, 1042, 0)).
