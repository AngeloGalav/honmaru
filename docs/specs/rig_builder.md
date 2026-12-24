# The rig builder (J8.1)

`0x18FD30(block, a1, a2)` re-projects a fighter's bone lists into the floor frame that
`rig_frame.md` built. `rig_frame` calls it through the dispatch table as
`out(kBuilder, {s2, a1, kPointB})`: `a0 = s2 = u32 rig+0x1BC`'s `u32 +0x1C` — the **block** —
`a1 = F + 0x660` (the camera), `a2` is dead (never read). The routine is VU0 macro code with FPU
scalar glue; it calls nothing, so the port needs no hook. Facts come from the program's listing
(SLUS_203.28, `build/fn_18fd30.txt`, 3765 instructions) and are **verified** by the diff test
`rig_builder` (§8) unless marked **inferred**.

Notation: `b` is the block (§2); `quad X` is a 16-byte aligned quad read/written with
`lqc2`/`sqc2` or `lq`/`sq` (address masked `& ~15`); `f32 X` is an `lwc1`/`swc1` word. The
routine's frame is 0x50 bytes; its five scratch quads `sp+0x00..0x4F` are private and modelled as
locals (`Ctx::scr[0..4]`).

## 1. Registers and entry constants

`sp = sp - 0x50`; `s4 = sp`; `s3 = a1` (the camera); `s2 = a0` (the block); `gp` is the global
pointer, so gp-relative loads read RAM at `gp + off` (the capture provides them). The frame
matrix pointer is `u32 s2+0x34` (§3): the matrix rows at `+0x00..0x30`, its rigid inverse at
`+0x40..0x70` — the same object `rig_frame` wrote (§5 there).

## 2. The block layout (`a0`, 0x40 bytes)

| off | field |
| --- | --- |
| +0x00 | `u8` skip flag (§3, cleared when used) |
| +0x04 | `u32` float block `fb` (the `+0x08/+0x18/+0x1C` floats below) |
| +0x08 | `u32` matrix `M` (four quads, row-major) |
| +0x0C | `s32` count1 |
| +0x10 | `u32` src1 (quads, stride 0x10) |
| +0x14 | `u32` src1b (quads, stride 0x10) |
| +0x18 | `u32` dst1 (bones, stride 0x60) |
| +0x1C | `s32` count2 |
| +0x20 | `u32` src2 (quads, stride 0x10) |
| +0x24 | `u32` dst2 (bones, stride 0x60) |
| +0x28 | `s32` pair count |
| +0x2C | `u32` pair list (§6) |
| +0x30 | `u32` big list (§4) |
| +0x34 | `u32` frame (matrix + rigid inverse) |
| +0x38 | `u32` director list (§7) |
| +0x3C | not read by this routine |

`fb` (the float block at `u32 block+0x04`) supplies `f32 fb+0x08` (pair strength), `f32 fb+0x0C`,
`f32 fb+0x14`, `f32 fb+0x18`, `f32 fb+0x1C` (the clone handlers' blend constants) and
`f32 fb+0x38` (the camera scale).

## 3. Stage 1 — the two list transforms (0x18FD38)

1. Load `vf4..vf7 = quad M+0x00..0x30`. For `i` in `0..count1-1`:
   `quad dst1+0x60·i = M × quad(src1+0x10·i)` (row-major `vmulax/vmadday/vmaddaz/vmaddw`), then
   `q = quad dst1+0x60·i`; `quad dst1+0x60·i+0x20 = 0`; `quad +0x40 = q`; `quad +0x30 = q`.
2. `u8 block+0x00 != 0` → run the same transform for `count2` entries `src2 → dst2`, store
   `u8 block+0x00 = 0` (in the branch's delay slot), run the tail (§7) and return.
3. Otherwise, for `i` in `0..count2-1`: `quad dst2+0x60·i+0x30 = quad dst2+0x60·i` and
   `u32 dst2+0x60·i+0x5C = 0`.

## 4. Stage 3 — the big-list dispatch (0x18FE3C)

`v0 = u32 block+0x30`; `count = s32 quad v0+0x00`'s first word (`u32 v0+0x00`); entry pointer
`t0 = v0+0x04`. Entry constants for the whole loop: `f11 = 100.0`, `f13 = 1.0`, `f12 = f14 = 0`.
Per entry `a3 = u32 t0` (advance `t0 = t3` after the handler, count `a2 = t5`):

1. `a0 = u32 a3+0x00` — the **object**; `a0 == 0` → just advance.
2. Load the object's matrices and points into VU0:
   `vf4..7 = quad a0+0x20..0x50`, `vf8..11 = quad a0+0x60..0x90`, `vf12..15 = quad a0+0xA0..0xD0`,
   `vf20 = quad a0+0x10`, `vf21 = quad a0+0x00`.
3. `kind = u32 a0+0x124`: 0 → kind 0 (0x18FEFC), 1 → kind 1 (0x190380), 2 → kind 2 (0x1909EC),
   3 → kind 3 (0x1910F8); anything else → advance.

Entry layout: `+0x00` object, `+0x04` `s32` sublist count, `+0x08` sublist pointer array
(stride 4). Sublist layout: `+0x00` `s32` bone count, `+0x04` bone array (stride 0x60).

## 5. The kind handlers (0x18FEFC–0x1915DB)

All four share the skeleton: for each sublist, for each bone,

1. `p = M2 × quad bone+0x00` (`vf8..11`, the object's second matrix) and
   `o = M3 × quad bone+0x30` (`vf12..15`, the third); each is followed by
   `vclipw.xyz` against `vf0w` (w = 0 vs |1.0|), pushing 6 bits each into the 24-bit clip history.
2. `d = p − o`; if the clip history test `(clip >> 6) & clip & 0x3F` is nonzero the bone is
   skipped (flag not set).
3. The scalar part pulls the bone onto the segment `d + t·o` (closest point to the origin), with
   a short case (`|o|² < 1.0`) and a long case, a `100·|d|²/|p|²` blend factor, `sqrt`/`rsqrt`
   normalisation and a signed-zero start for the blend (`neg.s` of the zero register gives −0).
   The blend runs through VU0: `qmtc2` broadcasts the scalar into `vf1` and `vmulx`/`vaddax`/
   `vmaddx` mix the two candidate positions. Every `vaddax`/`vmaddx` blend pair is preceded by its
   own `mfc1`+`qmtc2` of the scalar it scales — e.g. the short case recomputes the complement
   `f0 = f13 − sqrt(t)` (`sub.s` 0x1900F4, `qmtc2` 0x1900FC) right before mixing in the closest
   point, and the long case re-broadcasts `f8` at 0x19030C after the conditional blend. `vf1`
   carries no value across a blend pair on its own.
4. The result is transformed back (`vf4..7`), written to the bone, and `u32 bone+0x5C |= ok`
   records whether the bone moved.

The per-kind differences (all **verified** against the listing; the shared skeleton is identical
instruction for instruction):

- **kind 0 (0x18FEFC)**: the plain pull described above; `f9 = 0.0` is its zero constant,
  `f10 = 1.0` its unit.
- **kind 1 (0x190380)**: adds a per-sublist scratch `a3 = sp+0x10` (the transformed offset,
  computed once per sublist at head 0x1903B0, not per bone) and a three-plane fallback: when the
  pull degenerates it projects onto the `xy`/`xz`/`yz` planes (`f32 scr+0x34/0x38` and the
  `0x10/0x14/0x18` scratch), picking the plane with the largest projection. The `bc1f` at 0x190688
  has `swc1 $f9, 0x34($sp)` in its delay slot — it runs either way.
  Its paths: with the offset outside a y face (clip bits 0xC), `f5 = (y ∓ 1) / Δy` with y read either
  way, the point on that face, then the end cap when `x²+z² <= 1` there, else the side; with the
  offset between the faces, `r² = x²+z²`: `r² >= 1` is the side (a root of the circle, solved with
  `|Δ.xz|² = Δx²+Δz²`), `r² < y²` the nearer end cap, else out through the side. Every path that writes
  the position goes back through `vf4..7` first.
- **kind 2 (0x1909EC)**: like kind 1 but the scratch pointer is `t0` and the plane fallback uses
  `f14 = 0.0` for the neg/mul sites; the bone loop head is 0x190A18 and recomputes
  `v0 = bone+0x30`, `v1 = a3` per bone.
- **kind 3 (0x1910F8)**: the bone loop head is 0x191128 (`v0 = a2+0x30` per bone, `f9 = 0`);
  its zero constant is `f9`, its unit `f10`; the long case sets `f10 = 1.0` at 0x1913EC and uses
  it for the blend complements (`sub.s $f8, $f6, $f10` at 0x1913FC etc.).

The bone record (stride 0x60): `+0x00` position quad (kind handlers read and write it),
`+0x30` offset quad, `+0x40`/`+0x50` second pair of quads (stage 4's pair list works on `+0x20`
and `+0x40`), `+0x5C` `u32` moved flag.

## 6. Stage 4 (0x1915EC) — the camera stage

Runs after the big list (or directly after stage 1's skip path). Sub-steps, in order:

1. **0x1915EC** — for each list-2 bone (`count2` at `+0x1C`, bones at `+0x24`, stride 0x60):
   `quad bone+0x30 = quad bone+0x00`; `d = quad u32(bone+0x50) − quad bone+0x00`;
   `len = sqrt(|d|²)`; if `f32 bone+0x54 < len`:
   `quad bone+0x00 += (len − f32 bone+0x54)/len · f32 fb+0x14 · d`.
2. **0x19168C** — `scr0 = quad a1(camera) · f32 fb+0x38` (the camera position scaled); then zero
   `quad bone+0x40` for every list-2 bone.
3. **0x1916CC** — the pair list on the `+0x40` quads: for each entry (A = `u32 e+0x00`,
   B = `u32 e+0x04`): `d = quad B − quad A`; if `|d|² > 0`:
   `s = (dot(quad A+0x10, d) + dot(quad B+0x10, d)) · f32 fb+0x0C / |d|²`,
   `quad A+0x40 += s·quad A+0x10`, `quad B+0x40 −= s·quad B+0x10`; then
   `r = rsqrt(f32 e+0x08, |d|²)`; if `!(1.0 < r)` then `r = 1.0 − r`;
   `r = f32@RAM 0x3557F4 − r` (the gp-relative global, supplied by the capture); if `r < 0` the
   push `p = |r| · f32 fb+0x08 · 0.5` is distributed along `d` by the `+0x5C` flags:
   `flag B == 0 && flag A != 0` → whole `2p` on B (`B+0x40 −= 2p·d̂`… literally `B+0x40 −= 2p·d`
   with `d` un-normalised and `p` already halved); `flag A == 0 && flag B != 0` → whole on A
   (`A+0x40 += 2p·d`); both or neither → `A+0x40 += p·d`, `B+0x40 −= p·d`.
4. **0x1919F4** — `vf4..7 = quad frame+0x00..0x30` (the frame matrix at `u32 block+0x34`),
   `vf12..15 = quad frame+0x40..0x70` (its rigid inverse). For each list-2 bone:
   `f6 = f32 fb+0x1C`, `f0 = f32 fb+0x18`; `vf17 = rigid⁻¹ × quad bone+0x30`,
   `vf18 = rigid⁻¹ × quad bone+0x40`; MAC bit 6 of the last
   transform is the sign of `vf18.y` (`cfc2 vi17` at 0x191A80, `(x >> 6) ^ 1`): a point that is not below the floor (y not
   negative) is left alone. One below it is pushed out: the y-branch (0x191AE0–0x191B90; the second read, `x & 0x40` at 0x191B5C,
   asks whether the new y is still negative, and then it becomes 0) folds
   `scr[3]` in, and `quad bone+0x40 = frame × result`.
5. **0x191BD0** — zero every `u32 bone+0x5C` flag for list 2.
6. **0x191BFC** — the big list runs again with the **clone** handlers
   (0x191CB8/0x192144/0x1927B0/0x192EBC for kinds 0–3, same dispatch chain at 0x191C78). The
   entry loop hands the entry in `a2`, the count in `a1`, the entry pointer in `a3`; the object
   loads are the same except `vf12..15 = quad a0+0x60` — the same matrix as `vf8..11`. Entry
   constants: `f10 = f32 fb+0x1C`, `f11 = f32 fb+0x18` (delay slot), per entry `f12 = 0`,
   `f13 = 1.0`.
7. **0x1933B0** — zero `quad bone+0x20` for all list-2 bones; then the pair list on the `+0x20`
   quads: for each entry (A = `u32 e+0x00`, B = `u32 e+0x04`, `f32 e+0x08`):
   `d = quad B+0x40 − quad A+0x40`; if `|d|² > 0`:
   `k = (1.0 − f32 e+0x08 / sqrt(|d|²)) · f32 fb+0x08`, `p = ½k·d`, distributed by the `+0x5C`
   flags: `flag B == 0 && flag A != 0` → whole on B (`B+0x20 −= k·d`);
   `flag A == 0 && flag B != 0` → whole on A (`A+0x20 += k·d`); both or neither →
   `A+0x20 += p`, `B+0x20 −= p`.

## 6b. The clone mapping (all **verified** by instruction-level difflib against the listing)

Each clone is an instruction-for-instruction copy of its kind handler with exactly these
differences:

- entry registers: entry = `a2`, count = `a1`, entry pointer = `a3` (kind: entry `a3`, count
  `a2`, pointer `t0`); the epilogue sets `a1 = t5` (kind: `a2 = t5`);
- the bone position is at `bone+0x40` (kind: `+0x00`) and the write-back goes there too; the
  flag stays `bone+0x5C`; the offset vector stays `bone+0x30`;
- where the kind used `f9 = 0.0` in `neg.s`/`mul.s`/`qmtc2`, the clone uses `f10 = f32 fb+0x1C`;
  where a true zero is essential it uses an `mtc1 $zero` register (`f12`/`f1`/`f3`); kind 0 and
  kind 3's local `f10 = 1.0` becomes `f9 = 1.0`;
- clone 2: the bone loop head is 0x1927E0, so `v0 = a2+0x30` and `v1 = a3` run for every bone, as in
  kind 2 (an earlier reading took 0x1927E8 and read the offset once per sublist: that tore the
  skirts); the scratch that kind 2 kept in `t0` after the first write-back lives in `a1`; two
  `mov.s` shuffles load `f8` directly from `f32 scr+0x10/0x14/0x18`;
- clone 1: the 0x192448 region is semantically identical to kind 1's 0x190688 (`bc1f`→`bc1fl`
  shuffle, `sw $zero` + reload replaces `f9 = 0`);
- clone 3: the zero tests load `f1 = 0` per bone (0x192F58), the blend's signed zero and factor
  use `f10` (0x1930BC/0x1930D0/0x193290/0x1932A4), the long case's 1.0 lives in `f9` (0x1931B0,
  used at 0x1931C0/0x193210/0x193314).

## 7. The tail (0x1935A4)

1. Zero `+0x10` quads (four quads each) of both dst lists (`dst1` for `count1`, `dst2` for
   `count2`) — the `por $zero,$zero,$zero` writes the zero quad.
2. The **director chain** at `u32 block+0x38`: a contiguous run of nodes, each
   `+0x00 s16` count (`lh`, signed; the entry loop runs `count − 2` times), `+0x02`/`+0x03`
   bytes (`lb`, sign extended), `+0x04`/`+0x08` pointers, entries at `+0xC` stride 4 (each entry
   a `u32` destination pointer; the source quads are `quad entry` and `quad entry+0x10`). The
   first node's byte `+0x02` picks which way round the two base pointers feed `vf20`/`vf21`; the
   entry loop alternates the roles per entry and computes `vf16 = cross(vf20, vf21)`
   (`vopmula`/`vopmsub`), accumulating `vf17 = vf1 + vf16`, `vf1 = vf2 + vf16`, `vf2 = vf3 + vf16`
   and storing `quad dest+0x10` per entry (`a0 += 4` at 0x1936C8 is the `bgtz` delay slot — it
   runs either way). After the entries the last two accumulators are stored
   (`quad u32(a0−8)+0x10 = vf1`, `quad u32(a0−4)+0x10 = vf2`), and while byte `+0x03 == 0` the
   chain continues with the node that follows the entries in memory (back to 0x193600). The
   purpose (**inferred**): the directors fill the head/limb aim vectors that stage 1 zeroed.
3. Normalise every `+0x10` xyz of both lists with `w = 0` (`ar(kSub, 0x1, vf0, vf0)` zeroes w).
4. `quad dst1+0x10 = M × src1b+0x10·i` for `count1` entries (the second source list, `+0x14`).

## 8. VU0 semantics the port mirrors

- `vf0` is all zeros and never written; broadcast forms (`vmulx`, `vaddax`, …) replicate lane 0.
- MAC flags: set per arithmetic, **replace** `vi17` (not OR); bit layout per lane `i`: zero
  `1<<(3-i)`, sign `1<<(4+3-i)`, underflow `1<<(8+3-i)`, overflow `1<<(12+3-i)`.
- The two MAC reads (`cfc2 $v0, $vi17`) are at 0x191A80 (`(x >> 6) ^ 1` → bit 6 = y's sign)
  and 0x191B5C (`x & 0x40`); the clip read is `cfc2 $v0, $vi18` then `(clip >> 6) & clip & 0x3F`.
- `vclipw.xyz $fs, $vf0w`: per lane, bit A if `fs_i > |w|`, bit B if `fs_i < −|w|`, pushed into
  the 24-bit history `((clip << 6) | bits) & 0xFFFFFF`.
- `qmtc2` fills all four lanes with the sign-extended 32-bit value; the port's `bc(t, 0)` after
  `qmtc2` models reading `vf1` back as a broadcast.
- Rabbitizer mislabels 36 instructions as `c1 0x…` — all are `sqrt.s fd, ft`; the 22 `.word`
  entries are `vclipw.xyz`.

## 9. Verification

- `tools/diffharness/diff_rig_builder.cpp`: runs `0x18FD30` on the saved states (practice_mode,
  mid_fight2, survival — the captures with `u32 rig+0x1BC != 0`; the others skip), comparing RAM
  below 0x1F00000 and `v0`/`f0` after the call. The setup synthesizes the frame matrix and its
  rigid inverse into low RAM at `[t4+0x34]` and passes `{block, f+0x660, 0x2D1A80}`.
- The captures up to J8.7 held only some of the four kinds, so mistakes in kinds 1 and 2 and their
  copies passed. The setup now gives the shapes any kind, place and size in most samples, and the
  test also ran on Xiaoyu's three costumes with a skirt.
- Mutation checks: ≥10 single-instruction mutants of the port, each must fail the diff test.
- Full suite: `build/spine_all.sh 600` and `build/suite_par.sh 10`.
