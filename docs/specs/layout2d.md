# The 2D layout engine (menus)

Status: **verified** 2026-12-17 from listings (`docker/ghidra.sh decompile`, `build/re/disasm.s`) and the
main_menu, options_menu and title_press_start captures, unless a line says otherwise. Facts only; the port is
`core/fight/layout2d.{h,cpp}`, the raster `core/scene/layout_raster.{h,cpp}`.

The main menu, the options menu and the other `0x27xxxx` screens draw "layouts": lists of objects, each a 4x4
matrix and groups of textured primitives, drawn through one routine, `0x236018`, which sends GS packets
straight to the GIF through the scratchpad (DMA channel `0x1000D400`), not through the packet buffers.

## 1. Data

### 1.1 Layout list

| Offset | Type | Meaning |
| --- | --- | --- |
| +0x28 | s32 | object count |
| +0x30 | u32[] | object pointers |

Lists seen:
- the main menu's, at `*(0x1E375E0 + 0x14)` (`0x27FBB0` returns `0x1E375E0`): 77 objects in all three captures;
- the frame, `0x1CE5E90`: 2 objects;
- the side panels, `0x1CE5ED0`: 4 objects.

### 1.2 Object

| Offset | Type | Meaning |
| --- | --- | --- |
| +0x00 | s32 | primitive type: 0 sprite; 1, 2 nothing; 3..10 the other primitives (§3.3); ≥ 11 (unsigned) as 0 |
| +0x0C | s32 | group count |
| +0x10 | f32[16] | the object's matrix (rows; +0x40 is row 3, the translation) |
| +0x52 | s16 | visible: `0x236EB8` draws only when non-zero |
| +0x54 | s32 | id (`0x27FBC0`, `0x2358F8` look objects up by it) |
| +0x58 | s32 | projection: 0, 1 or 2 (§2.2) |
| +0x5C | f32 | fade (alpha factor) |
| +0x60 | group | the first group |

All 77 + 2 + 4 objects of the captures have type 0, projection 0 and visible 1.

### 1.3 Group and primitive

A group is four words: `n` primitives, the texture list, the first primitive, `t` textures. A primitive is
`0x30 + 16 * k` bytes with `k` its word +4:

| Offset | Type | Meaning |
| --- | --- | --- |
| +0x04 | s32 | `k`, the number of UV quads (one per texture of the group) |
| +0x10 | f32[4] | the vertex (x, y, z, w) |
| +0x20 | f32[4] | the colour (r, g, b, a), 0.5 = 0x80 |
| +0x30 | s32[4] × k | UV quad per texture: u, v in 1/16 texel (the GS's UV register), two words unused |

The next group follows the group's last primitive. `0x2368E8(obj, colour*)` writes the 16-byte colour to every
primitive of every group (+0x20). `0x236980(obj, colour*)` writes its first 12 bytes (r, g, b).

A texture-list entry is 16 bytes: +8 the render state, +0xC a TIM2 picture header (the image after the
header, `GsTex0` at +0x18, `GsTex1` at +0x20).

Render state (words):

| Word | Meaning |
| --- | --- |
| 0 | blend on |
| 1 | blend mode, 0..8 (§2.4) |
| 2..3 | ALPHA for mode 8 (u64) |
| 4 | bilinear: TEX1 \|= 0x60 |
| 5 | own TEST: TEST = words 6..7 (u64) |

## 2. Drawing

### 2.1 `0x236EB8(obj)`

If s16 obj+0x52 ≠ 0: `0x236018(obj, obj + 0x10; f12 = f32 obj+0x5C)`. `0x2367C8(obj, m*; f12)` and
`0x2367E8` are the same call with another matrix; `0x236808(obj)` passes `obj + 0x10` with the caller's f12.
`0x2359A0(list)` calls `0x236EB8` on every object of a list; `0x235968(f12, list)` writes f12 to every object's
+0x5C.

### 2.2 Camera and matrices

`0x235610(view*, proj*)` (from `0x248160()` = `0x1CE5060` and `0x248170()` = `0x1CE50A0`):

1. Copy view to `0x1CD7D10` and proj to `0x1CD7D60`.
2. Write the scale `0x1CD7D50` = (1, s, s, 1), where s = −1 when view row 1's y (`0x1CD7D24`) < 0
   (`c.lt.s`), else 1.
3. `0x1D6BD8(0x1CD7DA0, 0x1CD7D60)` writes four rows from proj's words (p0..p15):
   - row 0 = (1, 0, 0, 0);
   - row 1 = (0, 1, 0, 0);
   - row 2 = (0, 0, p10, p11);
   - row 3 = (p8, p9, p14, p15).
4. `0x1CD7DE0` = view × proj (`0x1D57C0(0x1CD7DE0, 0x1CD7D60, 0x1CD7D10)`); `0x1CD7E20` = view × `0x1CD7DA0`.

`0x2356F0(world*)`, at the start of every `0x236018`:

- `0x1CD7E60` = world × `0x1CD7DE0`;
- `0x1CD7EA0` = world × `0x1CD7E20`;
- `0x1CD7EE0`: rows 0..2 of world, row 3 = world's row 3 through `0x1CD7D10` (`0x1D6C10`). Rows 0..2 are then
  scaled by `0x1CD7D50`'s x, y, z (`0x1D6A08`, row 3 kept). Then `0x1CD7EE0` = `0x1CD7EE0` × `0x1CD7D60`.

The products are `0x1D57C0`'s (vec4.h `mat_mul_to`).

### 2.3 `0x236018(obj, world*; f12 = fade)`

1. `0x2356F0(world)`; f32 `0x357A70` = fade.
2. By obj+0x58: 1 loads `0x1CD7E60` into vf4..vf7 and sets u32 `0x357A74` = 1. 0 loads `0x1CD7EA0` and sets
   it to 0. 2 loads `0x1CD7EE0` and sets it to 1. Any other value loads nothing and leaves the flag as it was.
3. For each of obj+0xC groups, for each texture `t` of the group, in order:
   - Upload the picture: `0x1DCDD0(pic, 0x2142D0(10))`.
   - Set the registers (`0x236DB8`, §2.4).
   - Draw the group's primitives by type (§2.5, §3.3).
   - End the batch (`0x1D6DF8`: an empty EOP GIF tag).

### 2.4 Registers (`0x236DB8(state*, pic*)`), all context 2

| Register | Value |
| --- | --- |
| TEST_2 (A+D 0x48) | words 6..7 if word 5 ≠ 0, else 0x5180B |
| ALPHA_2 (A+D 0x43) | 0x2A if word 0 = 0; else by word 1: 0 → 0x44, 1 → 0x48, 2 → 0x42, 3 → 0x89, 4 → 0x54, 5 → 0x58, 6 → 0x52, 7 → 0x98, 8 → words 2..3, others → 0x44 |
| CLAMP_2 (PACKED 9) | 0 |
| TEX0_2 (PACKED 7) | the picture's GsTex0 |
| TEX1_2 (A+D 0x15) | the picture's GsTex1, \| 0x60 if word 4 ≠ 0 |

The order is TEST, ALPHA, CLAMP, TEX0, TEX1. The objects of the captures use state (1, 0, 0, 0, 0, 1, 0x51809):
ALPHA 0x44 (Cs − Cd) · As + Cd, and TEST 0x51809, which is:
- alpha test EQUAL with AREF 0x80, failing pixels kept in the frame buffer only (AFAIL 1);
- depth test GEQUAL.

### 2.5 The sprite path (types 0 and ≥ 11)

With `P` the group's first primitive and `Q` the primitive after it:

1. Colour: P's colour × 256 (VU mul, xyzw). Then a = a × fade (`mul.s`, fade read back from `0x357A70`). Then
   each component min 255.0, max 0.0, and `ftoi0`.
2. Corners (`0x235A50`, for P then Q): v = (vertex) × M, with M the loaded matrix (mula/madda chain, vec4.h
   `vec_mat`). Q = 1.0 / v.w (`vdiv`).
   - With flag 0, only z is multiplied by Q, then `ftoi4` of xyzw, w = 0, and x −= 8, y −= 8.
   - With flag 1, x, y and z are multiplied by Q, then `ftoi4`, and w = 0.

   The UV quad is the primitive's +0x30 + 16·t.
3. If |x_Q − x_P| < 0x400 (64 px): one sprite, `0x1D92B0` (§2.6).
4. Otherwise it is cut into strips (`0x1D9410`). A is the corner with the smaller x, B the other.
   - step = ((u_B − u_A) · 0x400) / |dx|, an integer division truncated toward zero.
   - Starting from x = x_A and u = u_A: while the remaining width is > 0x400, one strip goes from (x, A.y, A.z,
     A.w; u, A.v) to (x + 0x400, B.y, B.z, B.w; u + step, B.v). Then x += 0x400, u += step, and the width
     drops by 0x400.
   - The last strip ends at B itself (B's x and u).

   Every strip has the same colour.

The emitters send a PACKED GIF tag: PRIM 0x356 (textured sprite, ABE, FST, context 2), registers RGBAQ, UV,
XYZF2, UV, XYZF2. The colour, UVs and coordinates are the 32-bit words above, and XYZF2's F comes from w = 0.

### 2.6 Clipping

`0x1D92B0` sends nothing when a corner has x < 0, x > 0xFFFF, y < 0, y > 0xFFFF, or (unsigned) z > 0xFFFF0.
`0x1D9410` (strips) has no such test. It sends at most `((u16 0x7000002C >> 4) − 2) / 5` strips per packet.

### 2.7 Primitive types 3..10

Triangles (3, 4, 7, 8) and strips of four corners (5, 6, 9, 10); the even types have a colour for each corner, those from 7 on a picture
with float coordinates times 1/w (`0x235B20`, `0x235BE0`, `0x235D60`, `0x235E80`). Tekken Force's life bars are type 9. **Verified** by
`draw_builders` (`0x262640`).

## 3. The main menu (mode 2)

### 3.1 The draw entry `0x27FDE8`

Main-loop step 5. Indexed by the mode (`0x1978A0`, table `0x32DC40`, 14 entries):
- mode 2: `0x27D8B0`, `0x27D310`, `0x27D000`, `0x2723C8`;
- mode 3: `0x273788`'s state (table `0x32DC80`) picks one routine;
- mode 4: `0x262640`, `0x24C6F0` and the `0x2A8BF8` cases;
- modes 7, 12, 13: `0x27F9A8`, `0x26D430`, `0x213930(1)`.

### 3.2 The menu frame

`0x24CC60(f12)`:
1. `0x24CA18`: when the palette index derived from the mode differs from u32 `0x3573DC` (gp − 0x5794), the
   index is stored there and the r, g, b at `0x329C80 + 0x30·i` go to every object of the frame list
   `0x1CE5E90` (`0x236980`), and the r, g, b at `0x329C70 + 0x30·i` go to the object with id 3 of the panel
   list `0x1CE5ED0` (`0x2358F8`).
   - Mode 2: index 7 when the submode `0x197A28()` is 8, else 0.
   - Mode 3: index 8.
   - Modes 11 and 13: 7 and 0.
   - Others by the byte `0x2A8BF8`: 2 → 0, 3 → 2, 4 → 3, 6 → 4, 7 → 5, 8 → 6, 9 → 7, else 1.
2. `0x235968(f12, 0x1CE5E90)`.
3. `0x235610(0x248160(), 0x248170())`.
4. `0x2359A0(0x1CE5E90)`.

`0x24CDE8(a*, b*; f12)` (frame 0xC0) uses k = n / 6.0, where n is the s32 at u32 `0x3573D8` (gp − 0x5798),
converted with `cvt.s.w`. It sets the camera, then the palette. Then, for each object of the panel list
`0x1CE5ED0` (objects from `0x1CE5F00`):
- With id 6, it draws the object (`0x236808`, f12 passed on) only when n = 0.
- Any other object is drawn (`0x2367C8`) with a stack copy of its matrix whose +0x14 (row 1's y) is × (1 − k).

Then `b`, if non-null, is drawn the same way. Then `a`, if non-null, is drawn with its copy's +0x30 (row 3's
x) set to k·(−204) + x·(1 − k). Last, if n > 0, n − 1 is stored and it returns 0; otherwise it returns 1.

### 3.3 The main menu `0x27D310()` (frame 0x500)

It draws only when all of these hold:
- u32 `0x357724` (gp − 0x544C) is 2;
- `0x201A88(99)` ≠ 0 and `0x2154F0(99)` = 0;
- the block `0x1E375E0`'s +0xC = 0.

Otherwise it returns at once and does not touch u32 `0x357720`. "The list" below is u32 block+0x14, read again at
every use.

1. The camera (`0x235610(0x248160(), 0x248170())`). It copies 32 bytes from `0x32D8F0` to sp: the selected
   colour at sp (from `0x32D8F0`), the other at sp+0x10 (from `0x32D900`).
2. The entries: `e = 0x1E0A60(sp+0x440)`, which writes the count n (u32 `0x357894`) and returns `0x36C150`.
   The entries are 0x1C bytes each.
   - The cursor is c = `0x1E0A90()` (u32 `0x36C288`).
   - The row is r = 1 when c = n − 1, else c.
   - When c ≠ u32 `0x357720`: `0x248750(e[c]+8, 0)` (an empty routine) and `0x2481F8(1)` (the pulse restarts).
3. `0x24CC60(1.0)`, then `0x24CDE8(obj 5, obj 7; 1.0)`, the objects being `0x27FBC0(list, id)`.
4. The cursor bar `0x27FBC0(list, 0x6E)`, when non-null: +0x5C = `0x2481F8(0)` and +0x44 = −(float(r)·24) +
   124. Then `0x236EB8`.
5. For each entry i (count re-read each time), with the counters k[0..10] at `0x1E37470`, read at the top of
   the iteration:
   - **Wait values:** own = k[n − (i + 2)]; label_wait = k[1] if the entry's +0x10 is 0xD3, else k[i];
     extra_wait = k[1]; plate_wait = k[n − 2].
   - **Entry's object:** if +0xC ≥ 0 and own ≤ 0, `0x27FC10(list, +0xC)`.
   - **Plate:** if +0x14 ≥ 0 and plate_wait ≤ 0, it draws `0x27FBC0(list, +0x14)` with fade:
     - f32 `0x355F70` when the entry's s8 +5 ≠ 0 and `0x1E05E0()` < 2;
     - else 1.0 when i = r;
     - else f32 `0x355F74`.
   - **Label:** if +0x10 ≥ 0 and label_wait ≤ 0, it draws `0x27FBC0(list, +0x10)` with fade 1.0 and colour:
     - the selected colour (`0x2368E8`) when i = c;
     - else the other colour, and fade f32 `0x355F78` when s8 +5 ≠ 0 and `0x1E05E0()` < 2.
   - **Label 0xC9:** if +0x10 = 0xC9 and extra_wait ≤ 0, `0x27FC10(list, 0xD2)`, then object 0x19A in the
     selected colour when i = r, else the other.
   - **First entry:** if i = 0, `0x27FC10(list, 0x200)`.
   - **Item animation:** `0x27C550(0x1E36CE0 + 0xB0·i)`.
6. Each counter > 0 goes down by one. Then `0x27FC10(list, 0x1FE)`.
7. When all counters are ≤ 0 (`0x27CE50`), the help text of entry c:
   - `0x2346E8(sp+0x20, 0x24, 0x152, 0x238, 0x58, 0, 1, 0)` (the box);
   - `0x248758(e[c]+8, sp+0x40)` (the text so far);
   - `0x234710(sp+0x20, sp+0x40, 6, 7)` (the printer).
8. u32 `0x357720` = c.

**Inferred**: the counters run the entrance animation; s8 +5 marks the modes that need two pads.

### 3.4 An entry's preview `0x27C550(rec)` (frame 0xB0)

Each menu entry i has a 0xB0-byte record at `0x1E36CE0 + 0xB0·i`:

| Offset | Field |
| --- | --- |
| +0 | state 0..9 (other values: no state step) |
| +4 | frame counter t |
| +8 | id: the record is "shown" when it equals the +0x18 of the cursor's entry (entries `0x36C150`, 0x1C each) |
| +0x10 | the layout object (one group, two primitives) |
| +0x20 | the object's position (four f32), copied to obj+0x40 every call |
| +0x30, +0x40 | the two primitives' base corners (f32 x, y, z, w) |
| +0x50, +0x60 | their base UV words (u, v) |
| +0x70, +0x74 | the slide offsets dx, dy (1/16 units) |
| +0x80 | fade, copied to obj+0x5C every call |
| +0x90 | a scale vector (four f32) |
| +0xA0 | draw flag |
| +0xA4, +0xA8 | slide from, slide to |
| +0xAC | phase (f32) |

It calls `0x1E0A60(sp+0x20)` (n at sp+0x20) and `0x1E0A90()` (the cursor c), then steps the state:

- **0, set up:** position (168, −12, −199, 1); the UVs (0, 0x8E0) and (0, 0xD80) with +0x58, +0x5C, +0x68 and
  +0x6C zero; the corners (−108, −71, 0, 1) and (108, 71, 0, 1); both copied into the primitives (+0x30
  UV quad, +0x10 vertex). Then +0x70..+0x7C, +0xA4 and +0xA8 are zeroed. Shown: draw flag 1, state 2.
  Otherwise draw flag 0, state 1.
- **1, hidden:** when shown, a slide starts. The direction d comes from the previous cursor p (u32 `0x357720`)
  and c:
  - p < c: d = 1 if p = 0 and c = n − 2; 3 if p = 1 and c = n − 1; else 0.
  - p ≥ c: d = 0 if p = n − 2 and c = 0; 2 if p = n − 1 and c = 1; 0 if p = n − 1 and c = 2; else 1.

  "from" = {0x8E0, −0x8E0, −0xD80, 0xD80}[d] and to = 0. The state becomes 3 for d < 2, else 5.
- **2, shown:** when no longer shown: state 7, z = −200, t = 8.
- **3 / 5:** dy (3) or dx (5) = from; draw flag 1; t = 8; phase = f32 `0x355F58` (3) or `0x355F60` (5);
  the state becomes 4 or 6.
- **4 / 6, slide:** h = (cos(phase) + 1) · 0.5 (`0x297988`). Then phase += f32 `0x355F5C` (4) or `0x355F64`
  (6), and t −= 1. The offset becomes trunc(h · float(to − from)) + from.
  When the old t ≤ 0, the offset is set to "to". If to = 0, the state becomes 2. Otherwise draw flag 0,
  state 1, and dx = dy = 0.
- **7, fade out:** fade = float(t) · 0.125 · 0.5 + 0.5, t −= 1. When the old t ≤ 0: z = −199, fade 1, state 1,
  draw flag 0.
- **8 / 9:** fade = (cos(phase) + 1) · 0.5, phase += f32 `0x355F68` / `0x355F6C`, t −= 1. When the old
  t ≤ 0: z = −199. State 8 then ends with fade 1 and state 2. State 9 ends with fade 0.5, state 1 and
  draw flag 0.

Every call then copies the position to obj+0x40. For each primitive k (0, 1):

- **Vertex:** v = corner k.
  - x += float(dx >> 4) when dx > 0 for k = 0, or dx < 0 for k = 1.
  - y −= float(dy >> 4) when dy > 0 for k = 1, or dy < 0 for k = 0.
  - prim+0x10 = v ⊙ scale (`0x1D4D78`).
- **UV:** u −= dx when dx > 0 for k = 1, or dx < 0 for k = 0.
  v −= dy when dy > 0 for k = 0, or dy < 0 for k = 1.
  prim+0x30 = (u, v, w2, w3).
  w2 and w3 are stack words the routine never writes (**inferred**: garbage; the port writes 0, and the
  test zeroes the original's frame).

The fade goes to obj+0x5C, and `0x236EB8(obj)` runs when the draw flag is set.
Constants (**verified** from the capture): `0x355F58` = π, `0x355F5C` = π/8, `0x355F60` = π,
`0x355F64` = π/8.

## 5. The help text

### 5.1 `0x22B258(dst, src, n)`

It copies at most n bytes and returns dst:

- A byte for which `0x1EC678` is non-zero (a Shift-JIS lead) is copied together with the byte after it,
  without checking that byte for 0.
- It stops at a 0 byte and pads dst with zeros up to n.

### 5.2 The reveal `0x248758(i, buf)`

Help text i is the triple (str, len, pos) at `0x1CE50E0 + 12·i`. The strings are the ten mode descriptions,
for example "STORY BATTLE\nPlay through…".

Twice per call, while pos < len (signed), pos advances by 2 after a lead byte and by 1 otherwise.
Then pos is stored, `0x22B258(buf, str, pos)` runs, and buf[pos] = 0.
It returns 1 when pos ≥ len.

### 5.3 The box `0x234710(box*, text, font, colour)`

The box (written by `0x2346E8`) is seven words: x, y, w, h, horizontal mode, vertical mode, line step. The
main menu passes (36, 338, 568, 88, 0, 1, 0), font 6, colour 7.

**Byte classes** (`0x2349D8`): 0 and 5 end the text (4); 3 separates words (1); '\n' ends a line (2); 0x17
ends the box (3); other bytes are 0. The help strings use real spaces, so each of their lines is one word.

**Lines** (`0x234CA8`, records of 0x98 bytes in a scratchpad arena from `0x2320E0(0, 0x988)`): while the
class at the text is < 3, a line is filled by `0x234B20`:

1. The line is cleared, its font set, gap = `0x22C2B0(font, " ")`, ngaps = −1, acc = 0.
2. Words are taken while the class is ≤ 1:
   - a word (`0x234A90`) runs up to a byte of class ≠ 0, taking lead bytes in pairs, and skips one
     separator after it;
   - before each word but the first, a separator byte 3 is appended (`0x22B078`, an SJIS-aware strcat);
   - acc += the word's width;
   - when acc > w, the word is not taken. A line that is still empty becomes " ", and that word is consumed.
     Otherwise the word is appended and ngaps += 1.
3. Justify (`0x235488`): when ngaps > 0, gap = (w − width(line)) / ngaps, rem = the remainder.
4. After a '\n' the next line starts past it. After the loop, a 0x17 is skipped.

The line height lh is the font descriptor's byte +7 (`0x31F1D8 + 8·font`).

**Horizontal mode:**
- 1: x += w >> 1, each line at x − (width >> 1);
- 2: x += w, each line at x − width;
- 3: x += (w − widest) / 2, and every line is re-justified to the widest line;
- other values: lines start at x.

**Vertical mode** (tall = lh · lines with text, k = line count):
- 1: step = box step;
- 0: step = (h − tall) / (k − 1), or 0 when k = 1; y += ((h − tall) − step·(k − 1)) >> 1;
- 2: step = box step; y += ((h − tall) − step·(k − 1)) >> 1;
- 3: step = box step; y += (h − tall) − step·(k − 1);
- other values: step = 0.

Each line is at y. Then y += lh when the line has text, and y += step.

**Print:**
1. `0x22BAF8("%F%C", font, colour)`.
2. For each line (`0x235398`), each word is printed with `0x22BAF8("%H%V%s", x, y, word)`.
3. Then x += its width + gap, plus rem after word number ngaps.

**The port** keeps the lines in host memory. The arena and its header at `0x70000020..0x7000002E` are not
written. They are reset by every `0x2320E0` call (**inferred**: unread elsewhere).

## 7. The menus' load hooks

Ports: `core/fight/front_hooks.{h,cpp}`. **Verified** 2026-12-22: listings; diff test `front_load_hooks`.

**The help texts `0x2484D8(k, record)`** (resource kind 0x27). The record is a table of strings. String j goes to
help text first + j, with first = 0, 0x13, 0x95, 0xA1, 0xDF, 0xE3, 0xE5 for k = 0..6. The length runs to a byte 0 or 5; a lead
byte takes the byte after it along, whatever it is. pos = len, so a text starts fully shown. k = 9 loads nothing
and copies eight texts, whose indices are the s16 at `0x329670`, to the entries from `0x1CE5BCC`. Other k do nothing.

**An object's bounds `0x236AE8(obj, lo*, hi*)`**: the component-wise minimum and maximum of its vertices (every
0x40 bytes, position at +0x10) through its matrix. The minimum and maximum compare words as sign and magnitude (VU).
After the first group it goes over the first `obj+0xC − 1` groups again, so the last group of several never counts.

**The menus' common frame `0x249E78(L)`** (layout 0x4A). `0x3573A0` = L; nothing more when L is 0.
1. The object lists of §1.1 become empty: panels, frame, effects `0x1CE5E10`, and four row lists `0x1CE5F10`, `..F50`,
   `..F90`, `..FD0`. (List: count +0x28, pointers from +0x30.) The single-object list `0x1CE5E50` is not emptied.
2. Columns x0..x5 = the f32 at `0x329990`, then x1 = x0 − 78, x2 = x1 − 78, x4 = x3 − 78, x5 = x4 − 78.
3. By id, objects get a column's x, and those marked * also y −26: 300*, 304*, 400*, 303 → x0; 301*, 306*, 401*,
   305 → x1; 310*, 314*, 403*, 313 → x3; 311*, 316*, 404*, 315 → x4. Alpha = 0 for 302, 307, 308, 312, 317, 318, 402, 405.
4. The layout's list is rebuilt from what is left after each object goes to its place:

| Id | Goes to |
|---|---|
| 0, 1 | the frame (2 at most) |
| 2, 3, 4, 6 | the panels (4 at most) |
| 5 / 7 | word `0x3573A4` / `0x3573A8`; 7 also adds its lowest y to the shift d |
| 300, 303, 304, 400 | rows `..F10` (4 at most, as the other rows) |
| 301, 305, 306, 401 | rows `..F50` |
| 310, 313, 314, 403 | rows `..F90` |
| 311, 315, 316, 404 | rows `..FD0` |
| 500 / 502 | the single / effects list (1) |
| 302, 307, 308, 312, 317, 318, 402, 405 | nowhere |
| others | stay |

   Positions (from `0x1CE6010`, 0x10 bytes each): 300 → 1, 301 → 2, 302 and 310 → 3, 311 → 4, 312 → 5. 301, 310 and 311
   become id 300. Screen lines (224 − the integer part): `0x1CE60B0` from 300's highest y, `0x1CE60B4` and `0x1CE5DF0`
   from 310's, `0x1CE5DF4` from 312's lowest y, which is also subtracted from d. 300 also sets the left edge
   (its x less half its width) and the two text boxes' corners relative to itself (box +0x40..+0x4C).
5. `0x1CE5DF0/F4` −= the integer part of d; the two scroll records at `0x1CE5D20` point at rows `..F10` and `..F90`.
   Position 0 = one step beyond 1 from 2, and 5 one step beyond 4 from 3 (`0x1D4ED8` with 2.0).
   `0x1CE60B8` = 2·`0x1CE60B4` − `0x1CE60B0`. Positions 6..9 = 2..5 with x = the left edge and y + d.

## 6. Verification

`tools/diffharness/diff_layout2d.cpp`, run on the captures, compares:

- The port's register writes and sprites against the original's probes at `0x1DCDD0` (picture), `0x1D6F80`,
  `0x1D6F10`, `0x1D6EB0`, `0x1D6E50` and `0x1D6FF0` (registers), the accept point `0x1D938C` of `0x1D92B0`, and
  `0x1D9410`.
- The RAM below the stack after both runs.

Tests: `layout_draw`, `layout_frame`, `layout_panels`, `layout_main_menu`, `layout_preview`, `layout_text_box`
and `layout_small`. Each was **verified** with mutants that it catches (2026-12-17). Examples:
- the −8 offset, the strip step and the alpha table;
- the menu's row and cursor, its 124 and its counters;
- the slide directions and the wrap pairs;
- the separator class, the justify remainder, the wrap compare, the reveal's pair step and the padding.

## The fight's menus `0x24C6F0` (**verified**: `fight_windows`)

When u32 `0x3573AC`: the page is darkened (`0x24CB90(1.0)`) and its panels drawn (`0x24CDE8(1.0; [0x3573A4], [0x3573A8])`), and the
word cleared. Then, when u32 `0x3573B0`, up to three windows of rows, 0x50 bytes each from `0x1CE5D20`: +0 and +4 the first row now and
wanted, +0xC of +0x20 the scroll and +0x10 where it goes, +0x18 the row picked, +0x1C the rows, +0x24 two lists of objects a row (0x40
apart: picked and still, else), +0x2C the rows' places, +0x30 and +0x34 the scissor's y and height, +0x38 negative hides object 300,
+0x44 draw this frame (cleared). Objects from 400 on are left out of the last row. Last, the list `[0x3573A0]` and, once the panels
have slid in, the help text `[0x357AE8]` in the box at `0x1CE5C60`; text 0xE1 starts after an icon of text 0xE0 (`0x248818`).
They are opened by the pause menu's list of moves (pause_control.md) and by practice's `0x1AD968`, not ported yet.
