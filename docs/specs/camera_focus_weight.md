# Camera focus weight — `0x25B330`

The task runner (`0x19A7B0`, frame_spine.md §5) runs `0x25B330(a0)` once per frame — `a0` is
never read. Frame `0xD0`. For every fighter it refreshes the view state object `slot = u32
f+0xF0C` (camera_focus.md): the focus weight `f32 slot+0x4C`, the move short `u16 slot+0x16`
(from `0x25ABA0`), and clears `slot+0x48` / `slot+0x10` on the way out. Facts from the raw
disassembly (`build/dis_25B330.txt`, branch targets resolved from the raw words, cross-checked
against `build/re/disasm.s`) and the interpreter, 2026-12-20.

**Delay-slot and branch-likely rules used throughout** (verified against the interpreter, which is
the oracle): a delay slot always executes — including after `bc1f`/`bnez`/`bgtz`/`blez` (so a store
sitting in a branch's delay slot runs on both paths); a `beql`/`bnel`/`bc1tl` that is NOT taken
nullifies its delay slot (the store runs only when the branch IS taken); a delay slot of a `jal`
runs before the callee's first instruction, so it sees the pre-call registers, and a value stored
there (the `sh $v0, 0x16`) is the value the caller had, not the callee's return.

## 1. Globals and fields

| name | meaning |
| --- | --- |
| `f32@0x355E04` (`gp−0x6D6C`) | height base subtracted from the transformed root height (loop 1) |
| `f32@0x355E08` (`gp−0x6D68`) | the probe y put into the per-fighter vec (loop 3) |
| `f32@0x355E0C` (`gp−0x6D64`) | the angle tolerance of case A |
| `f32@0x355E10` / `f32@0x355E14` (`gp−0x6D60/5C`) | case A's `(‖·‖ − a) / b` pair |
| `u32 f+0x3E` | char id (cpu_ai.md) — the jump-table index |
| `u32 f+0xC0` | the move record (frame_data.md); `u16 (f+0xC0)+0` = move id |
| `u8 f+0x19B` | the record-scan gate byte (camera_focus.md) |
| `slot = u32 f+0xF0C` | the view state object: `+0x00` flags (`&1` demo gate, `&2` skip gate), `+0x0C` focus flag, `+0x10` cleared when the weight dies, `+0x14` u16 "already recorded", `+0x16` u16 move short, `+0x28` ptr with `f32 +0x50C` (loop 4 height), `+0x34` u32 "keep recording", `+0x4C` the focus weight, `+0x54` f32 angle adjust |
| `u32@0x2A9420` / `0x2A9424` | demo anchor objects; the anchor vec is `[[[0x2A9420]+0xF08]+0x18C]+0x7C0` (three dereferences, then `+0x7C0`) |

Constants: `1000.0 = 0x447A0000`, `500.0 = 0x43FA0000`, `1200.0 = 0x44960000`,
`800.0 = 0x44480000`, `4000.0 = 0x457A0000`, `1.0`, `0.5`, `0.25`, `0.125 = 0x3E000000`,
`0.0625 = 0x3D800000`, `0.0078125 = 0x3C000000`. The jump table is `0x32A5A0` (64 entries).

## 2. Approach helper `0x25B2E0(a0, a1, f12, f13, f14)`

A small pure helper (20 instructions, reads only a0/a1/f12/f13/f14, clobbers f0/f14):

```
if a0 != 0: return f13                       # frozen: keep current
if a1 != 0: return f12                       # snap to target
return f13 + clamp(f12 - f13, -f14, +f14)    # move toward target by at most f14
```

The clamps are two `c.lt.s`/`bc1tl` pairs (the `mov.s` runs only when the branch is taken).
Verified by probing every branch in the interpreter.

## 3. Flow

```
s4 = flow_paused()                              # the daddu is flow_get_357784's delay slot: it runs
                                                # BEFORE that callee, so v0 is still flow_paused's
if flow_get_357784() == 0 and flow_test_3579e0(0x800) == 0: return
if demo_active():                               # demo_active zeroes a0 internally
    cam = camera_slot_ptr(0); f = fighter_at(0); n = fighter_count(); sub = flow_submode()
    if sub == 0x13: demo_loop(f22 = 1000.0, f20 = 500.0)
    elif n <= 0:    return
    else:           demo_loop(f22 = f32@0x355E04, f20 = 1000.0)
    return
if flow_get_357d5c() == 8: block3() else: block4()
```

`demo_loop(f22, f20)` runs `n` fighters from `fighter_at(0)` step `0xF20`:

```
vec_mat_to(sp, cam, f+0xE00)                    # result at sp+0x00..0x0F
y = [sp+8] - f22;  [sp+8] = y                   # a RAM write — the port must do it
slot+0x4C = (f20 < y) ? 1.0 : y / f20           # the bc1t skips the div, not the store
gate(f)
if y <= 0: slot+0x10 = 0
```

## 4. The gate (one logic, four unrolled copies: 0x25B42C, 0x25B53C, 0x25B7B8/0x25B864/0x25B908/0x25B9B8, 0x25BB68)

```
move = u16 slot+0x14
if demo_active():
    if move != 0: call_gate(f)                  # v1 = f+0xC0 in the bnel delay slot
    else:
        slot+0x48 = 0
        if f+0x19B != 0 and (slot+0x00 & 1) == 0 and slot+0x34 != 0: call_gate(f)
else:
    if move != 0: call_gate(f)
    else:
        # the sw 0x48 is the bnez(slot&2) delay slot → runs on BOTH paths
        slot+0x48 = 0
        if (slot+0x00 & 2) == 0 and slot+0x0C != 0 and slot+0x34 != 0: call_gate(f)

call_gate(f):   v0 = u16 [u32 f+0xC0]           # the move id
                a0 = f; a1 = s4; jal 0x25ABA0
                sh v0, 0x16(slot)               # the jal's delay slot: PRE-call v0, runs before
                                                # the callee; 0x25ABA0's own return is discarded
```

`0x25ABA0` (309 insns, unported → hooked) reads only a0/a1 — verified by scanning its disassembly
for register reads before definition; its callees run inside it in both runs.

## 5. Block 3 (`flow_get_357d5c() == 8`, 0x25B604..0x25BA44)

```
s3 = flow_get_357784() != 0 or flow_get_1cc98fc() != 0       # the "fast" flag, via two bnel pairs
f20 = 0.0
cam2 = camera_slot_ptr(0)                                    # also s5
f = fighter_at(0)
if demo_bit(0x40, 0): vec_mat_to(sp+0x10, cam2, [[[0x2A9420]+0xF08]+0x18C]+0x7C0); f20 = max(f20, [sp+0x18])
if demo_bit(0x40, 1): vec_mat_to(sp+0x10, cam2, [[[0x2A9424]+0xF08]+0x18C]+0x7C0); f20 = max(f20, [sp+0x18])
n = fighter_count()
f21 = atan2f(-[cam2+8], -[cam2+0])                           # both negated with neg.s (0x297EA8)
if n <= 0: return
for each fighter f (n times, step 0xF20):
    # the input vec is written at sp+0x20 = f+0x0, sp+0x24 = 0x355E08, sp+0x28 = f+0x8,
    # sp+0x2C = 1.0 (the sp+0x24/0x2C stores go through s6 = sp+0x10), then copied (ld/sd
    # pairs) to sp+0x10..0x1F — sp+0x20..0x2F KEEP the copies, they are RAM writes the port
    # must reproduce. vec_mat_to(sp+0x10, cam2, sp+0x10) in place.
    y = [sp+0x18]
    id = u16 f+0x3E
    s0 = slot + 0x4C                             # the addiu is the beqz's delay slot: BOTH cases
    if id - 2 >= 64: case B else jump table 0x32A5A0[id-2]   # case A = 0x25B788, case B = 0x25B8A0
```

**Case A**:

```
w = angle_wrap_pi(slot+0x54 + f21)            # 0x251940; a = |w| (abs.s)
if 0x355E0C < a:
    slot+0x4C = 1.0; gate(f)
elif y < 1200.0:
    slot+0x4C = approach(0, s3, 0.0, slot+0x4C, 0.0625)      # a0=0 in the bc1f delay slot
    if slot+0x4C < 0.0078125: slot+0x48 = 0; slot+0x10 = 0   # bc1tl taken path
    else: gate(f)
else:
    slot+0x4C = (a - 0x355E10) / 0x355E14                    # f2 = |w| (abs.s wrote f2)
    (same eps check / gate as above)
```

**Case B** — the same weight slot (`s0 = slot+0x4C` from the loop head):

```
if (y + 800.0) < f20:
    r = approach(0, s3, 0.0, slot+0x4C, 0.125)   # a1 = s3 in the jal delay slot
    slot+0x4C = r                                # the bc1f delay slot — stores on both paths
    if r < 0.0078125:
        slot+0x4C = 0; slot+0x48 = 0; slot+0x10 = 0  # 0x10 via the b's delay slot
    else: gate(f)
else:
    slot+0x4C = approach(0, s3, 1.0, slot+0x4C, 0.125)
    gate(f)
```

Every path decrements the fighter counter exactly once (beql/bnel/b delay slots), then
`bgtz` loops.

## 6. Block 4 (else, 0x25BA54..0x25BD00)

```
s5 = flow_get_357784() != 0 or flow_get_1cc98fc() != 0       # two bnel pairs, as block3's s3
f20 = flow_get_357818(); f22 = flow_get_357814(); f21 = 0.0  # the mov.s delay slot takes 357818
f = fighter_at(0); cam = camera_slot_ptr(0)
if demo_bit(0x40, 0): vec_mat_to(sp, cam, [[[0x2A9420]+0xF08]+0x18C]+0x7C0); f21 = max(f21, [sp+8])
if demo_bit(0x40, 1): vec_mat_to(sp, cam, [[[0x2A9424]+0xF08]+0x18C]+0x7C0); f21 = max(f21, [sp+8])
n = fighter_count()
f20 = f20 * 0.25 + f22 * 0.75                                # the blez delay slot — runs even if n<=0
for each fighter f (n times, step 0xF20):
    slot = f+0xF0C                                           # s0, the demo_active jal delay slot
    gate(f)                                                  # its skip paths fall into the test below
    h = [ [slot+0x28] + 0x50C ]
    s3 = slot + 0x4C                                         # the bc1f delay slot: set on EVERY path
    if h < f21:
        a0 = 0                                               # the inner bc1f's delay slot: both calls
        if h < 4000.0: slot+0x4C = approach(0, s5, 0.0, slot+0x4C, 0.0625)
        else:          slot+0x4C = approach(0, s5, 0.5, slot+0x4C, 0.0625)
        f1 = [s3]                                            # = the weight just stored
    elif f20 < h:
        t = 1.0 - (h - f20) / (f22 - f20)
        slot+0x4C = t                                        # the bc1f delay slot — stores either way
        if t < 0: slot+0x4C = 0                              # so slot+0x4C = max(t, 0)
        if 1.0 < slot+0x4C: slot+0x4C = 1.0                  # bc1tl: the store runs only when taken
        f1 = [s3]
    else:
        slot+0x4C = 1.0
        f1 = [s3]
    if f1 < 0.0078125: slot+0x10 = 0                         # the bc1f delay slot decrements s2
```

Nothing here is stale: `addiu $s3, $s0, 0x4C` is the delay slot of the plain `bc1f` at 0x25BC04
(runs on both paths), and `daddu $a0, $zero, $zero` is the delay slot of the plain `bc1f` at
0x25BC1C, so both approach calls see `a0 = 0` and `f1 = [s3]` always reads the weight slot.

## 7. Callees

Ported (called directly): `flow_paused` 0x1A8F70, `flow_get_357784` 0x197DB8,
`flow_test_3579e0` 0x215E50, `demo_active` 0x25C028, `camera_slot_ptr` 0x216640,
`fighter_at` 0x1B9E08, `fighter_count` 0x1B9DF8, `flow_submode` 0x197A28,
`flow_get_357d5c` 0x197A98, `flow_get_1cc98fc` 0x216FE0, `flow_get_357814` 0x1BAE50,
`flow_get_357818` 0x1BAE58, `demo_bit` 0x215E60, `vec::vec_mat_to` 0x1D5750,
`atan2f` 0x297EA8, `angle_wrap_pi` 0x251940, the approach helper `0x25B2E0` as
`t4r::fight::approach_clamp` (reads only its explicit args — verified).

Hooked (runs as original code in both runs): the gate `0x25ABA0` (a new census entry).
