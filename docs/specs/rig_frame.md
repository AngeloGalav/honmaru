# The rig floor frame (J8.1)

`0x193800` runs for each active fighter at the end of the motion step (`root_motion.md` §6,
`juggle_walls.md` §1): `0x193800(u32 f+0xF08, f+0x660)`. It builds an orthonormal frame that stands
on the stage floor from three global points, hands it to the rig builder `0x18FD30` through its
stack frame, and then runs a bone copy table. Facts are read from the program's listing
(SLUS_203.28) and **verified** by the diff tests `rig_frame` / `rig_frame_tail` (§6) unless marked
**inferred**.

Notation: `F` is the fighter, `rig = u32 F+0xF08`. The routine's arguments are `a0 = rig`,
`a1 = F + 0x660`. Its frame is 0xD0 bytes; `sp` is its stack pointer.

## 1. Registers and gates

1. `s1 = u32 rig+0x1BC`, `s0 = u32 rig+0x174` (the side index, 0 or 1 — **verified**: the captures
   hold 0 and 1 there, and `0x186C68` masks it with 1). `s1 == 0` → return.
2. `s2 = u32 s1+0x1C` — the rig builder's control block (§3).
3. `0x215E60(0x00200000, s0)` — `(u32@0x3579E0 & (0x00200000 << s0)) != 0` (the `lui $a0, 0x20`).
   When it is 0 and `u8 s2+1 == 0`, return. So `u8 s2+1` is a "frame needed" request flag, and the
   demo gate (bit 21+s0 of `u32@0x3579E0`) forces the routine to run even without it (**inferred**
   from the names
   of the gate bits; the behaviour is verified).
4. `block = 0x1CE6DA0 + 0x54·(s0 & 1)` (`0x186C68(s0)`), `floor = f32 block+0x4C` (the side's floor
   height, as in `frame.cpp`'s use of the same getter).

## 2. The three points and the frame

Three global 16-byte quads: `B = quad@0x2D1A80`, `C = quad@0x2D1A90`, `A = quad@0x2D1AA0`. The
routine first writes `floor` into the +4 word of each — `0x2D1A84`, then `0x2D1AA4`, then
`0x2D1A94` — so all three points sit on the floor. The other words are persistent state written
elsewhere (**unknown** which; the captures hold `(x, floor, z, 1.0)` with the practice stage's
points 1000 units apart).

All quad reads/writes below are VU0 `lqc2`/`sqc2` and R5900 `lq`/`sq`, which mask the address with
`& ~15`; the `swc1` word stores do not.

1. `u = A − B`, `v = C − B` (all four lanes).
2. `len2(u) = madd(madd(mul(1, u.x²), 1, u.y²), 1, u.z²)` — the VU0 squares `vmul.xyz` then
   `vmulax.w`/`vmadday.w`/`vmaddz.w` with `$vf0` (w = 1) as the first operand, the sum landing in
   `vf31.w`. `Q = rsqrt(1.0, len2(u))` (`vrsqrt $Q, $vf0w, $vf31w`). Then `u.w = 0`.
3. `c = v × u` — the VU0 outer product (`vopmula.xyz $ACC, v, u` then
   `vopmsub.xyz v, u, v`), i.e. the same three `msub(mul(·,·), ·, ·)` pairs as `vec::cross_vu(v, u)`;
   `v.w` is kept (the outer product writes xyz only).
4. **The MAC underflow guard.** `cfc2 $v0, $vi17` reads the VU0 MAC flags; `andi 0x40` tests bit 6 =
   *the y lane of the last arithmetic underflowed* (a result flushed to zero, `ee_float.h`'s
   underflow flag). The last arithmetic is the `vopmsub`, so the tested flag is the underflow of
   `msub(mul(v.z, u.x), u.z, v.x)` — the y lane of `v × u`. When it is set, `v = −v` (xyz only, w
   kept). This flips the frame when the two ground directions are nearly parallel (**inferred**
   purpose; the mechanism is verified).
5. `e0 = u · Q` (xyz; w stays 0) — the unit x axis.
6. `len2(v)` and `Q2 = rsqrt(1.0, len2(v))` the same way; then `v.w = 0`; `e1 = v · Q2` (xyz).
7. `e2 = e1 × (−e0)` (xyz; w = e1.w = 0) — the third axis, so the frame is right-handed.

The frame matrix `M` (rows at `sp+0x00, 0x10, 0x20, 0x30`, each a quad, masked):

| row | value | w |
| --- | --- | --- |
| 0 | `e0` | 0 |
| 1 | `e1` | 0 |
| 2 | `e2` | 0 |
| 3 | `(B.x, B.y, B.z, 1.0)` | 1.0 |

Store order as the original: row 3 (`sq` of the `lq` of `B`), row 0, then `swc1 1.0 → sp+0x3C`,
row 1, row 2.

Then the original reads the four rows back (`lq`, masked; the fourth transpose input is `$vf0` =
(0,0,0,1)) and builds the rigid inverse at `sp+0x40..0x70`: rows 0–2 are `M`'s columns with w = 0,
row 3 = `msub` chain from 0: `−(col0·B.x + col1·B.y + col2·B.z)` with w kept (1.0) — exactly
`vec::rigid_inverse(M)` (`vec4.h`, the 0x1D58F0 macro).

## 3. Handing the frame over, and the call of 0x18FD30

`g = u32@0x357D8C` (`0x197A48`, the P2-pad getter, `round_flow.md` §2). Then:

- `g != 0`: `u32 s2+0x34 = sp`; call `0x18FD30(s2, a1, 0x2D1A80)`; `u8 s2+1 = 0`.
- `g == 0` and `u8 s2+1 != 0`: `u32 s2+0x34 = sp`; call `0x18FD30(s2, a1, 0x2D1A80)`;
  `u8 s2+1 = 0`.
- `g == 0` and `u8 s2+1 == 0`: no call, no store.

Both call paths pass `a2 = 0x2D1A80` (the `a2 = u32 s1+0x14` load that feeds the copy table runs
after the call). `0x18FD30` reads its arguments from the block alone: `a1`/`a2` are overwritten
before use, so the third argument's value does not matter (**verified** by reading its listing). It
reads `u32 s2+0x34`
(the frame) at `0x1919F8`, and is self-contained for VU0 state: it loads every `vf` it uses from
RAM, never uses `Q`, and reads the MAC/clip flags only right after its own arithmetic. Its facts
belong to its own spec (todo; 15052 bytes, a leaf).

The block `s2` (from the captures): `+0x00` byte flag (cleared by 0x18FD30), `+0x08` matrix,
`+0x0C` count, `+0x10` source, `+0x18` destination, `+0x20/+0x24` second source/destination,
`+0x30` list, `+0x34` the frame pointer written here, `+0x38` another pointer.

## 4. The bone copy table

After the call section (on all three paths, with `a2 = u32 s1+0x14`): for each 8-byte record at
`a2`, `a2+8`, …, stop when `s16 a2 < 0` or `s16 a2+2 < 0` or `s32 a2+4 < 0`:

1. `p = u32 (s1 + 0x1C + 4·s16 a2)`; `src = (u32 p+0x18) + 0x60·s16(a2+2)`; `dst = s1 + s32(a2+4)`.
2. Copy six floats: `dst[0..2] = f32 src+0x10..0x18`, `dst[3..5] = f32 src+0x00..0x08`.

The records map destination offsets in the `s1` block to 0x60-stride entries of the destination
block `u32 s2+0x18` (the same block 0x18FD30 writes): each entry's two vec3 halves are copied in
swapped order (**inferred** purpose; the copy itself is verified). The captures hold 40+ records
with `s16 a2 = 0` and `s16(a2+2)` up to the entry count.

The routine returns nothing useful: every caller overwrites `v0` in the next instruction
(**verified**: the four call sites at 0x182778, 0x198098, 0x1980D8, 0x198850).

## 5. VU0 facts used

- `cfc2 $rt, $vi17` reads the MAC flags (the interpreter maps control register 17 to `vmac`;
  rabbitizer prints the same field `$vi17`). Bit layout (`ee_vu0.cpp`): nibble 0 overflow, 1
  underflow, 2 sign, 3 zero; within a nibble lane x is the top bit. Bit 6 = y-lane underflow.
- Only add/sub/mul/madd/msub/opmula/opmsub update MAC; the `vnop`s and `vwaitq` between the
  `vopmsub` and the `cfc2` do not.
- `vrsqrt $Q, $vf0w, $vf31w` is `Q = 1.0 / sqrt(|len2|)` = `ee::rsqrt(0x3F800000, len2)`.
- `vmulq.xyz fd, fs, $Q` multiplies by `Q` (xyz only).

## 6. Verification

- `t4r_diffharness <disc> rig_frame` and `rig_frame_tail` (tools/diffharness/diff_rig_frame.cpp) on
  the user's save states: the original vs the port through `fight::dispatch`, all RAM below the
  stack compared, the unported `0x18FD30` run as the original on both sides.
- The frame spine (`fight_frame_spine`) runs the entry on the captures; in the captured states the
  gates close early (`u8 s2+1 == 0`, demo bit clear), so the diff tests are what exercise the frame
  path (they set the request flag and the gate bits).

## 7. Unknowns

- Who writes the three quads at 0x2D1A80/90/A0 and the `s1`/`s2` blocks (**unknown**; they are
  rig-side state — `0x18FD30` and its callers own them).
- The meaning of the demo gate bit 21+s0 and of `u8 s2+1` beyond "request" (**inferred**).
- `0x18FD30`'s own behaviour (its own spec, todo).
