# The juggle-wall per-frame processor `fn @ 0x242040` (J8.1)

The per-frame tick over the two juggle-wall record blocks (block/background facts:
`docs/specs/juggle_walls.md` §3/§4). Called by the fight step drivers `0x199C38` and `0x19A890`
with no arguments; frame 0x160; no used return (v0 at return = `u32@0x35734C` after its ++).
All facts below are read from the raw disassembly (`build/re/disasm.s`, extracted to
`build/dis_242040.txt`) with every branch target and delay slot computed; verified by the diff
test `t4r_diffharness juggle_wall_tick` on randomized states.

## Registers and globals

- Counters: `u32@0x357AB4 += 1`, `s32@0x357AB8 −= 1`, `s32@0x357ABC −= 1` (prologue).
- `s32@0x35734C` — a frame counter incremented at the epilogue, zeroed by the floor-gained path.
- `f32@0x35735C` — a phase float advanced by `f32@0x3559B4` (0.000125) and wrapped below 1.0.
- Gate getters (all ported): `0x20D680` (`flow_get_3579a8_if7`), `0x197DB8` (`flow_get_357784`),
  `0x197A98` (`flow_get_357d5c` — the ground/physics state), `0x215638` (`flow_addr_356c18`),
  `0x215E60` (`demo_bit`), the near-floor/ceiling getters `0x186BE8/BC8/C28/C08/C48/C68/C88`.
- Gate word arrays (one u32 per bone slot): `0x2D35B0` (bit masks, 6 used), `0x2D35C8`,
  `0x2D35E0`, `0x2D35F8`, `0x2D3610` (bone indices). The record blocks are the stride-0x70 entry
  arrays at `0x2D3630` (630) and `0x2D3C50` (C50), two sides at +0 and +0x310.
- `s7 = u32@(u32@(fighter+0xF08) + 0x18C)` — the skeleton base; bone records are 0x90-byte
  records at `s7 + bone·0x90`, the position quad at `+0x70` and its height lane at `+0x74`.
- `fp = flow_addr_1ce6da0(i) = 0x1CE6DA0 + 0x54·i` — per-side object block; `f32@(fp+4)` floor
  height, `f32@(fp+8)` ceiling height, and 12-byte bone records at `fp + 0xC·bone`.
- Per-player timer array: `f32 @ 0x1CDF680 + s4·4 + i·0x1C` (6 slots per player; the address is
  `lui 0x1CE` + `addiu −0x980` = 0x1CDF680).
- u16 accumulator slots: `u16 @ 0x357AC0 + s4·2 + i·4`.
- Function-pointer constants stored into entries (data only, never called here):
  `0x241640`, `0x241938`, `0x240F30`, `0x241278`, `0x241448`.
- Callees behind the hook (unported): `0x23C178(kind, ptr)` (record append), `0x226D98(0xD)`,
  `0x2407E0(f, s7+0x32E0, n)`. Ported callees called directly: `0x233690`
  (`flow_request_357a68(0x2409F0, 1)`), `0x2433E8`/`0x243568` (the two reset ticks), `0x297988`
  (`sdk::cosf`), `0x297EA8` (`sdk::atan2f`), `0x1D4520` (`sdk::rand_float_0_to_1`), `0x2A2538`
  (`sdk::rand_lcg`), `0x1D4D38` (`vec::sub4_to`), `0x1D4F78` (`vec::dot3`), `0x1D4ED8`
  (`vec::lerp4_to`, inline).
- Float constants: `0x3559B4` = 0.000125, `0x3559B8` = −0.3, `0x3559BC` = 1.2, `0x3559C0` = 2π,
  `0x3559C4` = 3π/4, `0x3559C8` = π, `0x3559CC` = −π, `0x3559D0` = 2π, `0x3559D4` = −0.3,
  `0x3559D8` = 1.2, `0x3559DC` = π, `0x3559E0` = −π, `0x3559E4` = −π/2, `0x3559E8` = π,
  `0x3559EC`/`0x3559F0` = 9.58738e-05, `0x3559F4` = 0.1, `0x3559F8` = π/10, `0x3559FC` = 7000.0,
  `0x355A00` = −4.9, `0x355A04` = 3π/4, `0x355A08` = 7000.0; `mtc1 0x41F00000` = 30.0,
  `mtc1 0x45C80000` = 7200.0.
- Every FPU comparison follows `ee::compare` semantics (what the interpreter does): NaN compares
  **equal** to every value. So `c.le.s`/`c.eq.s` with a NaN operand are true and `c.lt.s` is
  false. This is live behaviour: a NaN timer passes the `0.0 <= tm` test (0x243060) and reaches
  the dot path, and `7000.0 <= NaN + dot` (0x2430D0) is then true.

## Stale-register contract

The original reads two registers that are only written on some paths; the port keeps them as
locals initialized to 0 (the interpreter state at a diff-test call) and updates them at every
write site, exactly as the machine code does:

- `f0` — read by the big-loop gate-miss store `swc1 f0, 0(s0)` at 0x2432D8. Every f0 write in
  the function is reproduced (the phase sum, the bone-loop height differences, the cvt stores,
  the interpolation temps, the trig/rand results), **including the f0 left by every callee** —
  hook callees run as machine code in both runs, so the port's call callback returns the
  callee's f0 and the port assigns it to the stale f0.
- `s0` — the same store's address; written at 0x242568 (0) and 0x2425C0 (+1) (state loop),
  0x242728 (0x23) (ceiling-gained setup), 0x242A78 (`s4<<2`, ceiling-lost gate delay slot),
  0x242C3C (0, big-loop rand gate), 0x242E30 (`t0`, state-5/21 lerp tail), 0x242F3C (`a1`,
  big-loop other-state tail), 0x243058 (the timer address).
- Guest-stack slots: the `0x23C178` structs at `sp+0x00`/`sp+0x30` contain stale bytes
  (`sp+0x0C`, `sp+0x16/17`, `sp+0x1C`, `sp+0x3C`, `sp+0x46/47`) that the callee copies onward.
  The port builds the structs on the guest stack at exactly the original's `sp+offsets` with
  exactly the original's stores and leaves those slots untouched, so both runs hand the callee
  the same bytes.

No other register is read stale: `s7` is written per player before any read; the demo path
(§2.2) jumps straight to the player tail and calls nothing.

## 1. Prologue (0x242040–0x2421DC)

1. Counters: `0x357AB4++`, `0x357AB8--`, `0x357ABC--`.
2. `if (flow_get_3579a8_if7() == 0) flow_request_357a68(0x2409F0, 1);`
3. Phase: `sum = f32@0x35735C + f32@0x3559B4`; store `sum` to `0x35735C` (the store is the
   branch delay slot — it always happens); if `1.0 <= sum` also store `sum − 1.0`. `f0 = sum`
   (or `sum − 1.0`).
4. When `flow_get_357784() != 0`: for both blocks `0x2D3630`/`0x2D3C50`, both sides (+0, +0x310)
   and all 7 entries: zero u32 `+0x60`, u32 `+0x64`, bytes `+0x20` and `+0x21`.

## 2. Per-player loop (i = 0, then 1)

`fp = flow_addr_1ce6da0(i)`; `cmask = near_ceiling_mask(i)` (local 0x5C); `fmask =
near_floor_mask(i)`; `630i = 0x2D3630 + i·0x310`; `C50i = 0x2D3C50 + i·0x310`.

### 2.1 Bone counter loop (s4 = 0..6, 0x242240)

The same block runs on the C50 entry `C50i + s4·0x70` then the 630 entry `630i + s4·0x70`, with
gate `g = u32@(0x2D35B0 + s4·4)` (reloaded per copy). With `x` the value the clamp runs on:

- With `x = u32@entry+0x60`: `cmask & g` → store `x − 1` (the `b` at 0x242278 jumps straight to
  the store with the decrement in its delay slot); else `fmask & g` → store `x + 1`; else store
  nothing. The clamp then runs on `entry+0x60` reloaded.
- Clamp (0x242298): `x ≥ 7` → store 6 at `+0x60`, `x = 6`; `x < −6` → store −6, `x = −6`.
  Then `+0x64 = 0` is always stored (delay slot at 0x2422CC), then `x ≥ 4` → `+0x64 = x − 3`;
  `x < −3` → `+0x64 = x + 3`.
- `entry+0x68 = cvt.w.s(f32@(fp+8) − f32@(fp+4))` stored as raw bits (`swc1`); the difference
  is also the current stale `f0`.

### 2.2 Demo gate (0x2423DC)

`if (!demo_bit(0x40, i))`: zero `+0x60`, `+0x64`, `+0x20`, `+0x21` of all 7 entries of both
blocks for side i, then goto the player tail (§2.7) — no calls, no reset ticks.

### 2.3 State loop (s4 = 0..1, 0x2424C8)

`state = flow_get_357d5c()`; when `state != 5` it is read a second time for the `state == 8`
check (the two reads only differ if a callee changed `0x357D5C` between them — here nothing
runs between them, so they are equal).

- `state == 5`, `e = C50i + s4·0x70`:
  - `s32@e+0x64 > 0` → **arm630** with `fn = 0x241640`, next s4.
  - `s32@e+0x64 >= 0` → next s4 (the `state == 8` check is not reached).
  - `s32@e+0x64 < 0`: with `s1 = 630i + s4·0x70`:
    - `s16@s1+0x20 != 0`: when `s32@s1+0x28 > 0` build at `sp+0x30`
      `{cvt(f32@s1+0x40), cvt(+0x44), cvt(+0x48), stale 0x3C, 0, 0, stale 0x46/47, f32@s1+0x4C}`
      (sh 0 at +0x40/+0x42/+0x44) and call `0x23C178(0x30, sp+0x30)` **exactly once** — the
      `bgtzl` after the call is always taken (`s0 == 1` in the call's delay slot), so the loop
      body at 0x242570 runs one pass and the `bnel` second pass is dead code. Either exit, and
      the `s32@s1+0x28 <= 0` path (0x2425E4), end with `s16@s1+0x20 = 0`.
    - Then when `near_floor_gained(i) & u32@(0x2D35B0+s4·4)` and `s32@0x35734C >= 21`:
      `0x35734C = 0`, call `0x226D98(0xD)`. Next s4 either way.
- `state != 5`: re-read state; `== 8` → **arm630** with `fn = 0x241938`.
- **arm630** (0x24267C): `g1 = u32@(0x2D35C8+s4·4)`, `g2 = u32@(0x2D35E0+s4·4)`, entry =
  `630i + g1·0x70`; when `s16@entry+0x20 == 0`: `+0x2C = g1` (s16), `+0x30 = fn`, `+0x24 = 0`,
  `+0x20 = 1` (s16), `+0x34 = s7 + g2·0x90 + 0x70`, `+0x22 = i` (s16), in that order.

### 2.4 Ceiling-gained loop (s4 = 4..5, 0x2426D4)

Runs when `cgained = near_ceiling_gained(i) != 0`; per s4 with `gate = cgained &
u32@(0x2D35B0+s4·4)`. Setup before the loop: `s0 = 0x23`.

- `g1 = u32@(0x2D35C8+s4·4)`, `g2 = u32@(0x2D35E0+s4·4)`, `g3 = u32@(0x2D3610+s4·4)`,
  `g4 = u32@(0x2D35F8+s4·4)`; `f4 = f32@(fp + g1·0xC + 8)`. The **lerp block** (shared with
  §2.6): with `R3 = s7 + g3·0x90`, `R2 = s7 + g2·0x90`, `den = f32@R3+0x74 − f32@R2+0x74`:
  `den == 0` → copy the **R3** quad to `sp+0x20` (return 0); else `t = (f4 − R2.74)/den`;
  `t < −0.3` → copy the g4-record quad `s7 + g4·0x90 + 0x70` (return −1); `t > 1.2` → copy the
  R3 quad (return 1); else the VU0 lerp `R2 + R3·t − R2·t` → `sp+0x20` (return 0). (Clamps:
  −0.3 `0x3559B8`, 1.2 `0x3559BC`; the NaN rule above makes `den == 0` true for a NaN lane.)
- Struct at `sp+0x00`: `+0x00 = cvt.w.s(sp+0x20 x)`, `+0x04 = cvt.w.s(f4)`,
  `+0x08 = cvt.w.s(sp+0x28 z)`, `+0x24 = f4` (rest stale).
- When `s4 == 5` and `cmask & u32@0x2D35C0`: skip the arm — and the skip advances `s4` by **2**
  (the `bnel`'s delay slot `s4++` plus the loop's own increment). Same for the next gate.
- When `s32@(0x357AB8 + i·4) >= 0`: skip the arm, `s4 += 2` (`bgezl` delay slot).
- Arm choice: arm1 when `u32@mrec+0x28 & 0x20` or `s16@P0+0x14C != 0` or `s16@P1+0x14C != 0`
  (P0 = u32@0x2A9420, P1 = u32@0x2A9424); else arm2 when `u8@fighter+0x261 != 0` or
  `u8@fighter+0x17D != 0` (the second `lbu`'s `a0` setup sits in a `bnel` delay slot that is
  nullified when the first test passes, so `a0` stays `fighter`); else no arm.
  - arm1 (0x2428E0): `0x357AB8 + i·4 = 0x23`; entry `= C50i + g1·0x70`; `+0x24 = 0`, `+0x20 = 1`,
    copy the 32 bytes at `sp+0x00` to `entry+0x00`, `+0x34 = s7 + g2·0x90 + 0x70`, `+0x2C = g1`,
    `+0x30 = 0x240F30`, `+0x22 = i`, in that order.
  - arm2 (0x242988): same stores and the same `0x23` store, but `+0x24 = 5` is stored after the
    copy.

### 2.5 Ceiling-lost loop (s4 = 0..3, 0x242A28)

Runs when `clost = near_ceiling_lost(i) != 0`; per s4 with `gate = clost & u32@(0x2D35B0+s4·4)`
(the gate delay slot sets `s0 = s4<<2`):

- `g1 = u32@(0x2D35C8 + s4·4)`; `S = flow_addr_1ce6630_step(lh(fighter+0x3C), g1)`. Copy the
  quad at `S` to `sp+0x20`.
- Struct at `sp+0x00`: `+0x00 = cvt.w.s(x of S quad)`, `+0x04 = cvt.w.s(f32@(fp + s4·0xC + 8))`,
  `+0x08 = cvt.w.s(z of S quad)`, `+0x10/12/14 = 0` (three `sh`),
  `+0x18 = wrapPi(f32@(fighter+0x20) + 3π/4)` where wrapPi subtracts 2π when `π < v` and else
  adds 2π when `v < −π` (single step; constants `0x3559C0/CC`, `0x3559C4 = 3π/4`);
  `+0x0C/16/17/1C` stale.
- Call `0x23C178(0xB, sp+0x00)`.
- Arm the C50 entry `C50i + g1·0x70` (ungated): `+0x20 = 1`, `+0x2C = g1`,
  `+0x34 = s7 + g2·0x90 + 0x70` (`g2 = u32@(0x2D35E0+s4·4)`), `+0x24 = 0`, `+0x30 = 0x241278`,
  `+0x22 = i`, in that order.

### 2.6 The big loop (s4 = 0..5, 0x242BE0)

Loop constants: `f23 = 1.0`, `f22 = 2π`, `f27 = −0.3`, `f26 = 1.2`, `f25 = π`, `f24 = −π`.
Per s4 with `gate = cmask & u32@(0x2D35B0 + s4·4)`:

- Gate miss → `swc1 f0 → [s0]` (both stale, §"Stale-register contract"), then
  `f32@(0x1CDF680 + s4·4 + i·0x1C) = 7000.0` (`0x355A08`), `f0 = 7000.0`, next s4.
- Rand gate: `n = s32(u32@0x357AB4 + i·4 + s4·2)`; when `n % 10 != 0` (signed div/mfhi) or
  `s4 >= 2` → timer block. Else `slot = 0x357AC0 + s4·2 + i·4`; `s0 = 0`;
  `u16@slot += sdk::rand_lcg() & 0x1FFF`; `state = flow_get_357d5c()`:
  - `state == 2`: copy the quad at `s7 + g2·0x90 + 0x70` (`g2 = u32@(0x2D35E0+s4·4)`) to
    `sp+0x20`; `f0 = f32@(fp + g1·0xC + 8)` (`g1 = u32@(0x2D35C8+s4·4)`) stored at `sp+0x24`;
    `f0 = atan2f(−sp+0x28, sp+0x20)`; `f20 = f0 + (−π/2)` (`0x3559E4`); `s0 = 0` → merge.
  - `state == 5 or 21`: gate `f32@(fp+g1·0xC+8) − f32@(fp+g1·0xC+4) > 30.0` else timer block.
    `f20 = π`. With `R3 = s7 + g3·0x90` (`0x2D3610`), `R2 = s7 + g2·0x90` (`0x2D35E0`),
    `f4 = fp+g1·0xC+8`, `den = R3.74 − R2.74`: denominator 0 → copy the **R3** quad, `t0 = 0`;
    `t = (f4 − R2.74)/den`; `t < −0.3` → copy the g4-record quad (`0x2D35F8`), `t0 = −1`;
    `t > 1.2` → copy the R3 quad, `t0 = 1`; else lerp `R3·t + R2·(1−t)`, `t0 = 0`.
    `sp+0x24 = f4`. `s0 = t0`; `s0 != 0` → timer block, else merge.
  - otherwise: `f20 = 0`; same lerp block with `R3` from `0x2D3610`, `R2` from `0x2D35E0`,
    `f3 = fp+g1·0xC+8`, and an `a1` flag (0 equal/lerp, −1 `t < −0.3`, 1 `t > 1.2`); the
    denominator-0 and `t > 1.2` copies are the **R3** quad. `sp+0x24 = f3`; `s0 = a1`;
    `s0 != 0` → timer block, else merge.
  - **merge** (0x242F44): struct `sp+0x00 = cvt(sp+0x20)`, `sp+0x04 = cvt(sp+0x24)`,
    `sp+0x08 = cvt(sp+0x28)`, `sp+0x10/12/14 = 0` (three `sh`), `sp+0x0C/16/17/1C` stale;
    `u = s16@slot` (the raw code picks between `u16` and `u16 − 0x10000` by `u16 > 0x7FFF`,
    i.e. the signed value either way); `f0 = cosf(cvt.s.w(u) · 9.58738e-05)`;
    `f0 = wrapPi(f20 − (f0 + 1.0)·0.1)`; `sp+0x18 = f0`; call `0x23C178(0xA, sp+0x00)`; then
    `sp+0x18 = wrapPi(sp+0x18 + rand_float_0_to_1()·(π/10))` and call `0x23C178(0xA, sp+0x00)`
    again. Fall into the timer block.
- **Timer block** (0x243044/0x243048): `s0 = 0x1CDF680 + s4·4 + v1` where `v1 = i·0x1C` on
  every entry except the `s4 >= 2` rand-gate miss, which enters at 0x243048 with
  `v1 = i·4` (delay slot 0x242C30). `tm = f32@[s0]`; when `!(0.0 <= tm)`: `f32@[s0] = tm +
  1.0`, next s4 — a NaN `tm` does **not** take this path (`0.0 <= NaN` is true, see the NaN
  rule). Else `dot = vec::dot3(v, v)` with `v = (S quad) − (s7 + g2·0x90 + 0x70)`
  (`S = flow_addr_1ce6630_step(lh(fighter+0x3C), g1)`, `g1 = u32@(0x2D35C8+s4·4)`, built at
  `sp+0x30`); `f20 = dot`; `f32@[s0] = tm + dot` (delay-slot store, always); when
  `tm + dot >= 7000.0` next s4 (a NaN sum passes, so a NaN timer records every frame). Else `f32@[s0] = −4.9`; lerp block with `g3 = u32@(0x2D3610+s4·4)`,
  `g2 = u32@(0x2D35E0+s4·4)`, `g4 = u32@(0x2D35F8+s4·4)`, `f3 = f32@(fp+g1·0xC+8)`,
  `den = R3.74 − R2.74`: denominator 0 or `t > 1.2` → copy the **R3** quad; `t < −0.3` → copy
  the g4 quad; else lerp `R3·t + R2·(1−t)`; `sp+0x24 = f3`. Struct as in merge with
  `sp+0x18 = wrapPi(f32@(fighter+0x20) + 3π/4)` (`0x355A04`); call `0x23C178(0xB, sp+0x00)`.
  When `dot > 7200.0` (`0x45C80000`) and `s4 < 4`: arm the C50 entry `C50i + g1·0x70`
  (`+0x20 = 1`, `+0x2C = g1`, `+0x24 = 0`, `+0x34 = s7 + g2·0x90 + 0x70`, `+0x30 = 0x241448`,
  `+0x22 = i`). No timer write here.

### 2.7 Tail (0x243304)

After the big loop (per player): `block_2d3c50_reset_tick` (0x243568) then
`block_2d3630_reset_tick` (0x2433E8). Then when `u8@mrec+0x2C == 0x73` and
`s16@fighter+0x94 == u8@mrec+0x30` (32-bit compare): call `0x2407E0(fighter, s7 + 0x32E0,
u8@mrec+0x31 − s16@fighter+0x94)`. When `u32@0x356C18 == 0` the whole body from §2.3 on is
skipped and only this mrec tail runs (fighter/mrec/s7 are already loaded).

## 3. Epilogue

`s32@0x35734C += 1`; return that new counter in `$v0` (the frame's caller reads it).

## Nested-call fidelity

Three things must hold for the unported callees (`0x23C178`, `0x226D98`, `0x2407E0`, the reset
ticks `0x243568`/`0x2433E8` and everything they reach) to leave the same RAM in the port's run:

1. **Frame sizes.** The ported entries that wrap machine-code callees declare the original's
   frame: `0x2433E8`/`0x243568` allocate `0x70`, `0x2436E8` allocates `0x10`, and the port's
   tick calls them **through the dispatcher**, so `t_sp` shifts exactly as the original's
   `addiu $sp, $sp, -0x…` did. The record builder `0x23BA70` copies uninitialized stack bytes
   (e.g. `sp+0x4B` into record `+0x98`), so nested handlers must start at the original's sp.
2. **Callee-saved registers.** The original carries live `$s0`–`$s7`/`$fp` across its jal to
   unported code — `$fp` is the side's object block (`0x1CE6DA0 + 0x54·side`, set at 0x2421F0
   from `fn_00186C68`), and the reset ticks' loop leaves `$s3`–`$s7` at loop residues. The
   record builder saves those registers into the records it builds (`sd $fp, 0xF0($sp)` at
   0x23BA8C), so a nested call that sees `$fp = 0` writes a record the original never writes.
   The port itself cannot fix this (C++ frames do not carry guest callee-saved registers); the
   **diff test** replays the original's register state: it probes every hook-boundary jal
   (`0x2425BC, 0x242618, 0x242B18, 0x242FF0, 0x24303C, 0x243234, 0x24334C, 0x243714`) in the
   original run, snapshots `s0–s7/fp/f20–f31`, and pops them onto each nested call in the
   port run, in call order.
3. **Known gap (spine).** `fight_frame_spine` runs the tick inside the whole frame with the real
   dispatcher, which carries no guest register context: the tick reads its callers' stale `f0`/`s0`
   (the gate-miss store at 0x2432D8) and leaves `f0`/`v1`/`LO` modified for its caller, and the C++
   frame chain that calls it cannot reproduce either. Enabling the port in the spine therefore
   diverges on captures where the tick runs. The spine excludes `0x242040` from its leaf installs
   (it runs as machine code there, like an unported routine) until the dispatcher carries caller
   registers; the port is verified by this test instead. The same gap underlies the `$fp` record
   divergence the register replay above works around.

## Verification

`t4r_diffharness juggle_wall_tick` (tools/diffharness/diff_juggle_wall_tick.cpp): randomized
near-mask words, gate arrays, state, counters, entry fields, timers, skeleton quads, demo bit;
the original runs the whole function as machine code, the port runs with `0x23C178`, `0x226D98`
and `0x2407E0` nested through the outside hook (with the register replay above). `T4R_JWT_NOFUZZ=1`
runs the tick once per capture on the raw captured state. PASS on all 26 captures.
Mutants: `build/mut_jwt.sh` (11/12 killed).
