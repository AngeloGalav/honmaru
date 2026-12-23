# The CPU fighter AI decision tick `fn @ 0x00253FF0` and its cluster

Verified 2026-12-17 from the raw disassembly (`build/re/disasm.s`, `0x253FF0`–`0x254EAC`,
946 instructions) with Ghidra as a reading aid only; callees `0x254EB0/0x254F30/0x254F48/0x254FA8`
(state writers), `0x255000/0x255318/0x255570` (target solvers) read the same way. Ported as
`fight::cpu_ai_tick` (table entry `P(0x253FF0, 0x500, integer, …)` — the original's `0x120` frame
plus scratch for the three solvers' stack slots) with the private callees as file-local helpers. `0x1952B0` (the wall-list builder called by solver 3) is **not** ported: the
port calls it through `dispatch()`, so it runs as original code in the interpreter.

## The entry — verified by the call site and the tail

`0x253FF0(ai a0, u32* m_out a1, u32* e_out a2)` — the only caller is `0x19F904` inside
`input_live_tick` (`0x19F200`, docs/specs/input.md §live tick): for a fighter in mode 2 (CPU)
it runs `0x253FF0(0x253FD0(u16 f+0x3E), &M, &E)`. `0x253FD0(id)` (ported,
`scene_transform_addr`) is `rd32(rd32(0x2A9420 + 4·id) + 0xF10) + 0x1010`, so **the AI object
lives at `fighter+0xF10 block + 0x1010`**; `0x2A9420` is the fighter array indexed by character
id (P0, P1, then the roster — `fighters.cpp`). In the mid_fight capture the two live AI objects
are `0x1283A20`/`0x1283B50` (state 1, tick counter 1244).

The function produces the CPU's virtual button words: `*m_out` (held mask) and `*e_out`
(pressed-this-frame edge). Tail (verified): `E = (M ^ rd32(fighter+0x6D4)) & M` then
`rd32(fighter+0x6D4) = M` — the same edge rule the human path uses. Return `v0` = `rd32(ai+0x00)`
after the state machine (the caller ignores it; the table entry declares `integer`).

Frame `0x120`. At entry `s1 = ai`, `s7 = m_out`, `sp+0x40 = e_out` (read at the state dispatch and
at the tail), `sp+0x44 = ai+0x90` (set at `0x2542DC`, read after solver 2).

## The AI object (`ai` = `a0`, `s1`) — byte offsets

| off | what |
| --- | --- |
| +0x00 | s32 state ∈ {0,1,2,3}; any other value runs no state handler |
| +0x10 | 2 s32: the clamped `flow_project_2215c0` output (screen-space), clamped at §flow 4 |
| +0x30 | vec4: this frame's AI position (row 3 of the camera-cut matrix product, or the fighter position on the first two ticks); `+0x3C = 1.0` |
| +0x40 | vec4: solver 1 (`0x255000`) output — opponent-avoidance offset (x,z used) |
| +0x50 | vec4: solver 2 (`0x255318`) output — other-objects offset |
| +0x60 | vec4: solver 3 (`0x255570`) output — wall-avoidance offset |
| +0x70,+0x78 | f32 ×2: `x·cos(π/4) − z·sin(π/4)`, `x·sin(π/4) + z·cos(π/4)` of the solver-3 (x,z) |
| +0x80,+0x88 | f32 ×2: `x·cos(−π/4) − z·sin(−π/4)`, `x·sin(−π/4) + z·cos(−π/4)` |
| +0x90 | vec4: accumulated movement offset (solvers added in, see flow) |
| +0xA0 | vec4: snapshot of +0x30 (written while the tick counter < 3, and after solver 3) |
| +0xB0 | f32: `stage_floor_height(ai+0x30)` (`0x189D18`, float result) — first two ticks only |
| +0xB4 | u32 tick counter (+1 at entry) |
| +0xB8 | u32 second counter (+1 at entry; cleared at the tail when the state changed during this call) |
| +0xC0 | u32: the fighter pointer (backlink) |
| +0xD0 | vec4: previous position (copied from +0x30 at the tail, always) |
| +0xE0 | vec4: +0x30 − +0xD0 (this frame's movement, xyz; w from +0x30) |
| +0xF0 | vec4: read by the +0x10C computation; not written in this cluster (inferred: scene code) |
| +0x100 | f32: `f[+0x40]² + f[+0x48]²` (squared solver-1 push) |
| +0x104 | f32: solver 1 return (nearest opponent distance) |
| +0x108 | f32: `hw√(E0.x² + E0.z²)` — this frame's movement length |
| +0x10C | f32: `hw√((D0+F0−30).x² + (…z²)` |
| +0x110 | s16: the facing angle in 16-bit units (copied from fighter+0xE, or the turn result) |
| +0x112 | s16: "no camera-cutscene" flag from the move record (§flow 2) |
| +0x114 | u16: solver 1 distance < 2000.0 |
| +0x118 | s32 state timer (state 1: −1; states 2/3: +6; cleared when counter < 2; at the tail → 0 when < 0) |
| +0x11C | u32: last wall object node (solver 3) |

Fighter fields read: `+0x00..0x08` position, `+0x0E` s16 facing angle, `+0x3E` char id,
`+0x14C` s16, `+0x261` u8 (cutscene flag, gates the solver constants), `+0x6D4` previous M,
`+0xDD0` 4×4 matrix, `+0xE40..0xE4C` position vec4 (solver 1), `+0x640/+0x648` radius floats
(solver 1), `+0xF0C` move record, `+0xF10` AI block. Record fields: `+0x00`, `+0x0C`, `+0x10`
(the +0x112 flag), `+0x20` 4×4 matrix.

`rd32(0x2A9420)`/`rd32(0x2A9424)` — the P0/P1 slots of the fighter array (chars 0/1). The
two-fighter loops in solver 1 and the midpoint of the turn decision walk exactly these two.

## Constants (all read out of the capture, `build/ref/mid_fight/ee.bin`)

`gp = 0x35CB70`. The angle scale `π/32768 = 0x38C90FDB` — every `gp−0x6EA4…−0x6E3C` slot that is
not in the table below holds this one value (the compiler materialised the s16→radians scale per
call site); its inverse `32768/π = 0x4622F983` at `0x355D40`.

| addr | value | use |
| --- | --- | --- |
| 0x355CCC | 2500.0 | camera-mode base distance, mode 0 |
| 0x355CD0 | 3500.0 | p3 base on gate path B (§flow 6) |
| 0x355CD4 | 5000.0 | p4 base on gate path B (§flow 6) |
| 0x355CD8 | 2500.0 | p4 base on gate path A (§flow 6) |
| 0x355CDC | π/4 | rotation u for +0x70/+0x78 |
| 0x355CE0 | −π/4 | rotation u for +0x80/+0x88 |
| 0x355CF4 | 0.96 | the dot-product threshold (§flow 9) |
| 0x355D18 | 0.7 | weight on the solver-2 push² (§flow 12) |
| 0x355D1C | 0.3 | weight on the solver-3 push² |
| 0x357428 | FLT_MAX | solver 1 initial best distance (runtime global) |
| 0x35742C | FLT_MAX | solver 2 initial best distance |
| 0x357430 | FLT_MAX | solver 3 best angle·radius |
| 0x32A280 | {600, 4.2, 0, 0} | solver 2 p3 |
| 0x32A290 | {700, 2.4, 0, 0} | solver 2 p4 |
| 0x32A2A0 | {8000, 0, 0, 0} | solver 2 p5 |
| 0x32A2B0 | {700, 10, 0, 0} | solver 3 p3 |
| 0x32A2C0 | {1300, 2, 0, 0} | solver 3 p4 |
| 0x32A2A0 | {8000, 0, 0, 0} | solver 3 p5 (the same block, copied again) |

The solver parameter blocks are built on the caller's stack as `{dist, radius, 0, 0}` triples:
near/mid/far distance thresholds with the radius to keep at each. The interpolation used
everywhere is: at or below the near threshold → near radius; at or above the far → far radius;
else linear between.

## The R5900 `sqrt.s` takes its source from `ft`, not `fs` — verified

`funct 0x04` in COP1 S-format is `SQRT.S fd, ft` on the EE: the game's own codegen proves it
(`0x254208: 46010044` = `sqrt.s $f1, $f1` with the value in f1=ft, fs=0; rabbitizer prints the
word as `c1 0x10044`). The interpreter models it that way (`ee_fpu.cpp` case 0x04 reads `b` =
fpr[ft]) and the captures pin it. The port uses `ee::sqrt` (the EE divider: chopped root or one
above).

The cluster's sqrt sites come in two shapes:
- plain: `mula.s/madd.s` then `sqrt.s` then store (the +0x108 and +0x10C sites — no error path);
- guarded (11 sites): `sqrt.s`; `c.eq.s f0, f0` (NaN test); `bc1t` skip; `jal 0x298110` (the
  libm `sqrtf` wrapper).

## `0x298110` — the `sqrtf` error wrapper: **not ported, the guard is dead**

`0x298110` is the libm `sqrtf` error path: `r = __ieee754_sqrtf(x)` (`0x299310`, ported), and on
`x < 0` it writes errno 33 (EDOM) and runs `matherr`; the float result is `r` in every path.

It is **unreachable from this cluster**: every guarded site feeds it a sum of two squares
(`mula.s`/`madd.s` of finite floats), which is never negative, and the interpreter's `ee::sqrt`
returns a finite value for every input (e = 255 → finite), so `c.eq.s f0, f0` is always **true**,
the `bc1t` always fires and the `jal` is always skipped. The census agrees: `build/outside/aggregate.txt` has no `298110` hit.
The port therefore writes the guarded sites as a bare `ee::sqrt` and documents the wrapper
branch as dead code.

## The flow of `0x253FF0` — verified line by line

1. `ai+0xB4 += 1`; `ai+0xB8 += 1`; `*m_out = 0`; `*e_out = 0`. `f = rd32(ai+0xC0)`,
   `rec = rd32(f+0xF0C)`.
2. Flag `a0` (re-verified from the raw beqz/beql chain at `0x25406C`–`0x254098`): `a0 = 0`
   **only when `rec+0x10 ≠ 0 && rec+0xC ≠ 0 && rec+0x0 == 0`** (the `beql` at `0x254088` jumps to
   `0x254094`, past the `addiu a0, 1` at `0x254090`); every other path lands on or falls through
   an `addiu a0, 1` (the `rec+0xC == 0` path gets it from the `beql` delay slot). `s16 ai+0x112 =
   a0` **always** (the store rides the plain `beqz` delay slot at `0x2540A0`, taken or not). The
   capture has `rec+0x10 == 0` → `a0 = 1` → `ai+0x112 == 1`.
3. Position seed, two paths on `ai+0xB4 < 2` (the first two ticks of the object):
   - **< 2:** `ai+0x30..0x38 = f+0..8`, `ai+0x3C = 1.0`, the same four floats to `+0xD0`;
     `f[ai+0xB0] = stage_floor_height(ai+0x30)` (`0x189D18`, float result, `jal` delay slot
     `swc1 f2 → +0x3C`); `ai+0x118 = 0` (delay slot of the `b`).
   - **≥ 2:** `M1 = [f+0xDD0]`, `M2 = [rd32(rec+0x20)]` (two 4×4 row-major matrices); VU0
     product `out[i] = Σ_j M2[i][j]·M1[j]` (`vmulax/vmadday/vmaddaz/vmaddw`, chop rounding);
     row 3 of the product → `ai+0x30..0x38`, `ai+0x3C = 1.0`.
   Both paths merge at `0x254188`: `+0xE0 = +0x30 − +0xD0` (VU0 `vsub.xyz`, w from +0x30);
   `+0x108 = hw√(E0.x² + E0.z²)` (mula/madd/sqrt.s); `+0x10C = hw√((D0+F0−30).x² + (…z²)`.
4. `s16 ai+0x110 = s16 f+0xE` (facing). The fighter position vec `{f+0,4,8,1.0}` goes to the
   stack and `flow_project_2215c0` (`0x2215C0`, ported) writes two ints at `ai+0x10/+0x14`;
   clamp: each < 0 → 0 (`bltzl`); `ai+0x10 ≥ 0x278 → 0x26E` (rides `bnel`); `ai+0x14 ≥ 0x1AF →
   0x19C` (plain `bnez`). `ai+0x90 = {0, 0, 0, 1.0}`.
5. `f20 = 0.0` (the delay slot of the first `demo_bit(0x40, 0)` call loads `[ai+0x94]` = 0).
   The mode chain runs **only when `demo_bit(0x40, 0)` and `demo_bit(0x40, 1)` are both true**
   (`0x215E60`, ported; either `beqz` skips to the `f20 = 0` store at `0x254390`/`0x254394`).
   When it runs: `mode = flow_get_357d5c()` (`0x197A98`) and the base distance is
   **mode 0 → 2500.0; mode 2 → 900.0; mode 4 → 900.0; mode 5 → 2500.0; else (1, 3, ≥ 6) → 0.0**
   (the beq/beql/beqz/b chain at `0x254320`–`0x254370`; the capture's mode is 5 → 2500.0). Then
   `f20 = max(f20 − (float)ai+0x118, 0.0)` (the `c.lt.s`/`bc1fl` shape at `0x254374`–`0x254394`:
   when the difference is < 0 the fall-through stores 0).
6. Solver parameter triple on the stack (`sp+0x0` = p3, `sp+0x10` = p4, `sp+0x20` =
   p5), two shapes gated on **both** P0 and P1 having `u8 +0x261 == 0 && s16 +0x14C == 0`
   (the chain at `0x25439C`–`0x2543D0`; P0 = `rd32(0x2A9420)`, P1 = `rd32(0x2A9424)` — the `bnel`
   at `0x2543B0` nullifies its `a0 = sp` delay slot when P0's `+0x14C` is 0, so `a0` stays
   `0x2A9420` and `lw v1, 4(a0)` at `0x2543B8` reads `[0x2A9424]` = P1, **not** a stack word):
   - both clear (path A, `0x254420`): `memset(sp+0x0, 0, 0x10)`; `sp+0x0 = {f20+2000, 6.0, 0, 0}`;
     `memset(sp+0x10, 0, 0x10)`; then the merge writes `sp+0x10 = {f20+2500, 1.0, 0, 0}`;
   - else (path B, `0x2543D4`): `memset(sp+0x0, 0, 0x10)`; `sp+0x0 = {f20+3500, 6.0, 0, 0}`;
     `memset(sp+0x10, 0, 0x10)`; then the merge writes `sp+0x10 = {f20+5000, 1.0, 0, 0}` (the
     `0x355CD4` = 5000.0 load is **not** dead);
   - merge (`0x254460`): `memset(sp+0x20, 0, 0x10)`; `sp+0x20 = {f20+8000, 0, 0, 0}` (the `[0]`
     store rides the `jal 0x255000` delay slot).
   `mem_set` is `0x2A23C4` (ported).
7. `ai+0x104 = f0` of `solver1(0x255000)(ai, &ai+0x40, p3, p4, p5)` (5th arg in
   `t0`); `ai+0x90 += ai+0x40` (VU0 `vadd.xyzw`); `f[ai+0x100] = f[+0x40]² + f[+0x48]²`
   (mula/madd; the store rides the `bc1t` delay slot — always); `u16 ai+0x114 = (ai+0x104 <
   2000.0) ? 1 : 0`.
8. `solver2(0x255318)(ai, &ai+0x50, {600,4.2,0,0}, {700,2.4,0,0}, {8000,0,0,0})` (the three
   blocks are 16-byte `ld`/`sd` copies of `0x32A280/90/A0` onto the stack); `ai+0x90 += ai+0x50`
   through `rd32(sp+0x44)`.
9. `ai+0xB4 < 3`: `ai+0xA0 = ai+0x30` (lq/sq) and jump to the state select (skipping the dot
   test). Else: `d = ai+0xA0 − ai+0x30`; when `100.0 < d.x² + d.z²` (the fighter left its
   target): `solver3(0x255570)(ai, &ai+0x60, {700,10,0,0}, {1300,2,0,0}, {8000,0,0,0})`;
    `ai+0xA0 = ai+0x30` (the `sq` rides the first `jal` delay slot — the `cosf` at `0x254634`);
    then the rotation block (`0x254624`–`0x2546D4`): eight interleaved pure `sinf`/`cosf` calls
    of ±π/4 where each multiplication rides the *next* `jal`'s delay slot and reads the previous
    call's `f0`. With `x = f[+0x60]`, `z = f[+0x68]`, `cP = cosf(π/4)`, `sP = sinf(π/4)`,
    `cN = cosf(−π/4)`, `sN = sinf(−π/4)`: `+0x70 = x·cP − z·sP`, `+0x78 = x·sP + z·cP`,
    `+0x80 = x·cN − z·sN`, `+0x88 = x·sN + z·cN`. All four are floats; +0x74/7C/84/8C keep
    stale bytes.
    The dot test then runs on **both** branches (`0x2546D8`): `a = s16 f+0xE` converted to float
    (the `> 0x7FFF → v − 65536` pattern), `sA = sinf(a·π/32768)`, `cA = cosf(a·π/32768)`;
    `k = ee::rsqrt(1.0, n·n)` with `n = ai+0x60.xyz` — `n·n` **includes y** (`mula x`/`madda y`/
    `madd z`); VU0 `vsub.w vf0,vf0` → w = 0, `qmtc2` the raw `k` bits into `vf1.x`, `vmulx.xyz`
    → `{nx·k, ny·k, nz·k, 0}` stored at `sp+0x20`; `dot = sA·nx·k + cA·nz·k` (`sA` from
    `sp+0x10`, `cA` from `sp+0x18`). When `dot < 0.96`: `ai+0xBC = (sA·f[+0x70] + cA·f[+0x78]
    < sA·f[+0x80] + cA·f[+0x88]) ? 1 : 0` (stale otherwise); then always `ai+0x90.xyz +=
    (ai+0xBC == 0 ? vec@+0x80 : vec@+0x70)` (`vadd.xyz`; the `beqz` at `0x25482C` targets
    `0x254848`, the +0x80 path).
10. State select (`0x25485C`): `v1 = ai+0xB4`; when `s16 ai+0x112 ≠ 0`: `state = ai+0x114 ? 2 : 0`;
    then when `ai+0xB4 < 3`: `state = 0` (rides `bnel`). `s6 = state` (snapshot).
11. State dispatch (`state` from `ai+0x00`): 0 → `0x254F30`, 1 → `0x254EB0`, 2 → `0x254F48`,
    3 → `0x254FA8`, else nothing; each with `a0 = ai`, `a1 = m_out`, `a2 = e_out` (unused).
    Afterwards `f0 = [ai+0x108]`.
12. Turn decision, two big branches on `f0 == 0.0`:
    - **== 0** (no movement this frame): `[sp+0]` briefly holds the mean of
      `[P0] + [P1]` (VU0 `vadd.xyzw` then `vmulx` by 0.5, chop) but `0x254994` overwrites
      it with `[P0] − [fp]` (`fp = ai + 0x30`) — the midpoint is dead code. `d = [P0] −
      `ai+0x30`; `f21 = d.x`, `f22 = d.z`,
     `f23 = d.x²`, `f24 = d.z²`; `s4 = s16 f+0xE` (delay slot of the first sqrt site — always).
     `dist = ee::sqrt(f24 + f23)`. When `dist ≠ 0`: `g1 = d.z·sinf(a) − d.x·cosf(a)` with
     `a = s16(s4)·π/32768`; `v0 = (0 < g1) ? s4 − 0x200 : s4 + 0x200`. Second sqrt site (same
     input, same result): `s2 = trunc16(v0)` (delay slot of the NaN `bc1t` — always). When
     `dist ≠ 0` again: `g2 = d.z·sinf(a2) − d.x·cosf(a2)` with `a2 = s16(s2)·π/32768`,
     `v0 = trunc16((0 < g2) ? s2 − 0x200 : s2 + 0x200)` — **same polarity** as the first site.
     When `v0 ≠ s4`: `s16 ai+0x110 = s2`; else `s16 ai+0x110 = cvt.w.s(atan2f(d.x, d.z) · 32768/π)`.
   - **≠ 0**: `q = (f[+0x90]² + f[+0x98]²)·0.7 + (f[+0x60]² + f[+0x68]²)·0.3`;
     `f22 = f[ai+0x10C] + 100.0` (delay slot of the sqrt — always);
     `step = s2 = trunc16(cvt.w.s(f22 · ee::sqrt(q)))` (the raw `cvt.w.s` reads the `fs` field,
     the product in `f2`), clamped to `0x800` by `movz` when `!(step < 0x801)`; `s5 = s16 f+0xE`;
     `f20 = −f[+0x90]`, `f21 = −f[+0x98]`; `r = ee::sqrt(f20² + f21²)`; when `r ≠ 0`:
     `g = f21·sinf(a) − f20·cosf(a)` with `a = s16(s5)·π/32768`, `v0 = (0 < g) ? s5 − step :
     s5 + step`, `s3 = trunc16(v0)` (delay slot of the NaN `bc1t` — always); second site
     `r2 = ee::sqrt(f20² + f21²)` (same input); when ≠ 0 the same test with `s3`'s angle,
     **same polarity** (the `bc1t` at `0x254DD4` jumps over the `+`): `v0 = trunc16((0 < g2) ?
     s3 − step : s3 + step)`. When `v0 ≠ s5`: `s16 ai+0x110 = s3`; else
     `s16 ai+0x110 = cvt.w.s(atan2f(f20, f21) · 32768/π)`.
    Both branches end at `0x254E1C`: `v0 = rd32(ai+0x00)`.
13. Tail: when `s6 ≠ rd32(ai+0x00)`: `ai+0xB8 = 0` (`bnel`). `M = rd32(*m_out)`;
    `E = (M ^ rd32(f+0x6D4)) & M` stored at `rd32(sp+0x40)`; `rd32(f+0x6D4) = M`;
    `ai+0xD0 = ai+0x30` (the `sq` rides the `bgez` delay slot — always runs);
    when `ai+0x118 < 0`: `ai+0x118 = 0`. Return `v0` = the value of `ai+0x118` loaded at
    `0x254E54` (before the zeroing — the `rd32(ai+0x00)` from `0x254E1C` is clobbered on the
    way; the caller ignores the return anyway).

## The state writers — verified

All take `(ai a0, u32* M a1, u32* E a2)`; `E` is unused. `f1 = [ai+0x100]`. The flag ORs always
run (they ride branch delay slots).

- `0x254F30` (state 0): `*M |= 0xF0`; `state = 1` (jr delay slot).
- `0x254EB0` (state 1): `ai+0x118 −= 1`; `*M |= 0xF0` (always — the store rides the `bc1f`
  delay slot); when `16.0 < f1`: `state = 3`; else when `4.0 < f1`: `state = 2`; else when
  `16.0 < f[+0x50]² + f[+0x58]²`: `state = 2`; else `state` **unchanged** (the `bc1f` at
  `0x254F14` jumps straight to the `jr`; the dirty `v0` is the OR'd `*M` word). Ported already
  as `ai_speed_state` (`core/fight/ai.cpp`) — the cluster reuses it.
- `0x254F48` (state 2): `ai+0x118 += 6`; `*M |= 0x4040` (always, delay slot); `f1 > 16` →
  `state = 3`; `9 < f1 ≤ 16` → stay; `f1 ≤ 9` → `state = 1`.
- `0x254FA8` (state 3): `ai+0x118 += 6` (delay slot of the first `bc1f`, always); `f1 > 9`:
  `*M |= 0x8020`, stay; else the `bc1f` at `0x254FC0` lands on `addiu v0, 1`: `state = 1`,
  `*M` untouched.

The mask bits: 0xF0 = the four "walk/turn" buttons region, 0x4040/0x8020 attack-ish bits
(inferred — the command matcher `0x19DA48` decodes them).

## The solvers — verified (raw disassembly; Ghidra as a reading aid)

All three interpolate a keep-radius from the `{near, mid, far}` parameter triple. The standard
interpolation `k` at `r` over `(p3, p4, p5)` (distances `d3 < d4 < d5`, radii `r3, r4, r5`) is:
`r ≤ d3` → `k = r3`; `d3 < r < d4` → `k = r3 + (r4 − r3)·(r − d3)/(d4 − d3)`; `d4 ≤ r < d5` →
`k = r4 + (r5 − r4)·(r − d4)/(d5 − d4)`; `r ≥ d5` → `k = r5`. Solver 1 first clamps `r =
max(r, d3)` (so its `k = r3` case is `r == d3`). All three solvers gate and interpolate this
same standard way (the solver-3 `f2 ≥ 0` block looked quirky in an early draft; the raw words
at `0x255908`–`0x255980` show the shared `sub.s f1, f1, f4` is only the `b` delay slot of the
`p3 < v < p4` path — the `v ≥ p4` path takes `f1 = p5[0] − p4[0]` at `0x255964`).

- `0x255000(ai, out, p3, p4, p5) → float` (real result in f0). `out` starts `{0,0,0,1}`.
  First loop over the two fighters `P0/P1` (`0x2A9420/24`): `d = [P_i+0xE40] − [ai+0x30]`
  (position copy at `sp + i·0x10` with w = 1.0, `d` at `sp+0x20`), `dist = ee::sqrt(d.x² + d.z²)`;
  keep the nearest (`best`, initial `f[0x357428]` = FLT_MAX) and its index `s4`. **Loop shape
  (re-verified from the raw words):** the `bc1fl` at `0x2550F0` skips to `0x255104` with delay slot
  `s0 += 1` (runs only when taken); the not-taken path stores `best`/`s4` and adds its own
  `s0 += 1` at `0x255100`. **Both paths increment `s0` exactly once**, so the loop always runs
  `i = 0` and `i = 1` and both position slots `sp+0x00`/`sp+0x10` are written; `s4` ends as the
  index of the strictly-nearest fighter (NaN `dist` never wins, `s4` stays −1 if both are NaN).
  Then `if !(best < p3[0]) s4 = −1` (likely `bc1fl`, delay `addiu s4,−1` only when taken) and
  `s0 = 0` (`0x255124`), then `movz $s0, $s4, $fp` at `0x25512C` — the interpreter moves when the
  condition is **zero** (`ee.cpp:521`), so `s0 = (s4 < 0) ? 0 : s4`.
  Second loop (`s0 < 2`): `d = [sp + s0·0x10] − ai+0x30` (both slots were written by the first
  loop), `dist = ee::sqrt(d.x² + d.z²)`, `rad = ee::sqrt(f[P_s0+0x640]² + f[P_s0+0x648]²)`,
  `r = dist − rad` (the `sub.s f5, f20, f0` rides the `bc1tl` delay slot **and** repeats after
  the jump — same value either way). When `r < p5[0]`: interpolate `k` over (p3,p4,p5) at `r`
  (`r = max(r, p3[0])`; `k = p3[1]` for `r ≤ p3[0]`, lerp p3→p4 for `p3[0] < r < p4[0]`, lerp
  p4→p5 for `p4[0] ≤ r < p5[0]`), then `out.x −= k·d.x/r`, `out.z −= k·d.z/r` (FPU `div.s`).
  Then `s0 += 1` (plain `bltz` delay slot — always): when `s4 ≥ 0` (so `s0` was `s4`, 0 or 1)
  `out.x += out.x; out.z += out.z` (double) and **return** (one iteration, the push doubled);
  when `s4 < 0` the loop-back `movz` at `0x2552D4` is a **no-op** (its condition `fp` is 1) and
  `s0` keeps its incremented value: the body runs for `s0 = 0` then `s0 = 1`, then `s0 = 2` exits.
  Returns `best` in `f0`.
- `0x255318(ai, out, p3, p4, p5)`: `out` starts `{0,0,0,1}`. Walks the roster: `n =
  rd32(0x357418)` (20 in the capture; return if 0), `s0` starts at **0** and advances
  `(s0+1) & 0xFF` while `s0 < n`; the entry is `other = rd32(0x2A9420 + (s0+2)·4)`, skipped
  when `u16 other+0x3E == u16 self+0x3E` (same char); position `rd32(other+0xF10) + 0x1040`,
  `d = pos − ai+0x30`, `dist = ee::sqrt(d.x² + d.z²)`. Nearest kept strictly (`best` initial
  `f[0x35742C]` = FLT_MAX, `s7 = −1`; return when none found).
  When found and `best < p5[0]`: interpolate and `out.x += k·dx/best`, `out.z += k·dz/best`
  with `d = ai+0x30 − pos` (reversed, so the push is away from the object).
- `0x255570(ai, out, p3, p4, p5)`: the wall solver. `out` starts `{0,0,0,1}` (`out+0xC = 1.0`
  rides a `jal` delay slot). Builds a 4×4 at `sp+0x40`: `identity_to(sp)` (`0x1D59D8` = zero four
  rows then 1.0 at +0x00/+0x14/+0x28), then `sp+0x30 = ai+0x30` (`sq`) and `sp+0x34 = 0` (row 3 =
  `{ai30.x, 0, ai30.z, 1.0}`), then `copy_m(sp+0x40, sp)` (`0x1D5990`, a 64-byte copy); also
  `sp+0x80 = p5[0]` (8000.0), `sp+0xB0 = 2`, `sp+0x104 = 0`, `sp+0x108 = 0x2C5600`. Then calls
  `0x1952B0(1, sp+0x40)` (**unported** — runs through the dispatcher; it fills the object list at
  `0x2C5600`). Then walks that list: `p = 0x2C5600`, end `rd32(0x2C5DF8)` (skip if equal);
  `node = rd32(p)`, `type = rd32(node+0x40)`: 3 → `base = rd32(node+0x44) + 0x10`, 9 →
  `base = rd32(node+0x44)`, else skip; `count = rd32(base)` (skip if ≤ 0); entries at
  `base+0x10`, stride `0x50`; `p += 8`. Per entry `e`: `sel = (|e.y − e+0x34| < |e.y − e+0x14|) ?
  0x30 : 0x10`; skip when `|e.y − e+0x24| < 100.0`; `sum = e[0] + e[sel]` (xyzw);
  `p_ = {sum.xyz − 2·ai30.xyz, sum.w}` (VU0 `vadd.xyz` of ai30+ai30 then `vsub.xyz`); `d0 = e[0] −
  ai30`, `d1 = e[sel] − ai30` (xyzw); `f2 = e+0x40·p_.x + e+0x48·p_.z`.
  **f2 < 0** (`0x2557B4`): `cos = (d0.x·d1.x + d0.z·d1.z) / ee::sqrt((d0.x²+d0.z²)(d1.x²+d1.z²))`
  (mula/madd products, `div.s`; the sqrt NaN guard is dead); `acos = sdk::acosf(cos)`; `v =
  −(e+0x40·d0.x + e+0x48·d0.z)`; interpolate `k` over (p3,p4,p5) at `v` standard (`v ≤ 700 →
  10`; `700 < v < 1300 → 10 + (2−10)(v−700)/600`; `1300 ≤ v < 8000 → 2 + (0−2)(v−1300)/6700`;
  `v ≥ 8000 → 0`). **f2 ≥ 0** (`0x25589C`): the same block runs **only when `ai+0x11C == node`**
  (else the `bne` at `0x2558A0` skips the entry), with `v = +(e+0x40·d0.x + e+0x48·d0.z)` (no
  negation) and the **same standard** interpolation (`0x255908`–`0x255980`: the `sub.s f1, f1, f4`
  at `0x255958` is the delay slot of the `b` at `0x255954`, so it runs only on the `p3 < v < p4`
  path; the `v ≥ p4` path computes `f1 = p5[0] − p4[0]` at `0x255964`). Both blocks:
  `f3 = acos·k`; `if (f3 < FLT_MAX)` stores
  `best = node` at `sp+0x104` (`bc1tl` delay slot) — **`f21` is loaded once (`0x357430`) and never
  updated**, so the test is always true for finite `f3` and `best` ends as the last node pushed —
  and the push `out.x += e+0x40·f3`, `out.z += e+0x48·f3` runs **unconditionally** (the `bc1tl`
  target is the push itself). End (`0x2559F8`): `ai+0x11C = best` (the `sw` rides the `jal
  flow_get_357d5c` delay slot — delay slots run **before** the callee, so it stores `best`, not
  the mode); `mode = flow_get_357d5c()`: 2 → table `0x2DA6C0`, 4 → `0x2DA750`, else return
  (`beqz` delay loads `ra`). Table rows stride `0x30` `{dist@0, pos@0x10, offset@0x20}`: return
  when `row0.dist == 0`; loop `i = 0`: when `(row.pos − ai30).x² + z² < dist²` → `out.xyz +=
  row+0x20` (VU0 `vadd.xyz`); `i += 1`; continue while `row[i].dist != 0` **and** `i < 100` (the
  `slti` rides the first `bc1t` delay slot — runs even when the dist test ends the loop). In the
  capture `0x2DA6C0` has two rows {3500, (∓4400, 0, 10800), (∓5, 0, 0)} and `0x2DA750` is empty
  (row 0 dist 0).

## Quirks the port must keep

- Plain branches run their delay slot taken or not; `beql`/`bnel`/`bc1?l` slots run only when
  taken (four past port bugs — see secondary_anim.md §3). The tail `sq +0x30→+0xD0` rides a
  `bgez` delay slot (always stores); the `sw +0x118→0` runs only when `+0x118 < 0`.
- The `c.eq.s f0, f0` NaN test and the guarded-sqrt pattern (§sqrt): the port uses a bare
  `ee::sqrt` because the wrapper branch is provably dead.
- Solver 1's double-incremented first loop and the `out += out` doubling (§solver 1).
- VU0 arithmetic is chop-rounded with `ee::madd` products; FPU add/sub are also chop on the EE
  (ee_float.h) — the port uses `ee::` defaults for both.
- `cvt.s.w` is chop (`ee::from_int` default); `cvt.w.s` truncates (`ee::to_int`).
- The angle wrap pattern `s16 → float`: `u16 v`; when `0x7FFF < v` the value used is `v − 65536`
  (the `lui 0xFFFF; addu` shape), else `v`.
