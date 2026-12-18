# The fighter animation state machine (J8.1)

Source: fn @ 0x253440 and its private cluster 0x2532C8, 0x2532F0, 0x253650, 0x253728,
0x253840, 0x2538A0, 0x253D50. All facts read from the raw disassembly of the NTSC-U disc
(`build/tmp/dis.py`); every claim **verified** unless marked *inferred*.

The spine 0x1833D0 calls 0x253440(f, s16@f+0xC) once per fighter per frame when u32@0x35607C is
non-zero (the `beql` at 0x18363C skips it when 0). The second argument is never read: 0x253440
overwrites a1 at 0x253484.

Six of the eight members were ported earlier under other names (see Ports); this spec covers the
whole cluster so the pump and the sampler (the last two, 0x253440 and 0x2538A0) can be read
against it.

## 0. Addresses and shared scratch

| Address | What it is |
| --- | --- |
| 0x356088 (gp−0x6AE8) | reset-request countdown; 0x253440 runs the reset path instead of the state machine when non-zero and decrements it (the `sw` in the `jal`'s delay slot, v0 = flag−1 from the `beqz`'s delay slot); 0x2533A8/0x253400 set it to 20 |
| 0x1D40EA0 | scratch node array A: 22 nodes, stride 0x90 (only the first 0x40 bytes of each are written) |
| 0x1D41B00 | scratch node array B, same shape |
| 0x2D9020 | scratch record buffer A: 23 records, stride 0x10 |
| 0x2D9190 | scratch record buffer B (= 0x2D9020 + 0x170) |

Fighter fields (all offsets from the fighter base `f`):

| Field | Use |
| --- | --- |
| u8 @0x173, 0x178, 0x17A, 0x17B, 0x17C, 0x257, 0x25F, 0x261, 0x330 | gates, see §2–§5, §8 |
| u16 @0x94, 0x96, 0x14A, 0x14C, 0x15A, 0x322, 0x328 | frame/id scalars, see §2–§5 |
| u32 @0xC0 | current move record (bank ptr @rec+0x00, flags @rec+0x28, bytes @rec+0x1C/0x10/0x30/0x31) |
| u32 @0xC4 | secondary record pointer (counter/reaction move) |
| s32 @0xCC | animation clock step, used as \|·\| in states 1 and 2/3 |
| u32 @0x334 | "busy" gate for 0x253728/0x253840 |
| f32 @0x30/0x34/0x38 | root position, snapshotted to 0xE60/0xE64/0xE68 |
| u32 @0xE6C | animation frame count |
| u32 @0xE70 | frame count << 12 (fixed-point frames) |
| u32 @0xE74 | state: 0 none, 1 anim, 2 reaction, 3 extend |
| u32 @0xE78 | record snapshot (what the running animation was started from) |
| f32×3 @0xE7C | root delta (see §6) |
| u32 @0xE88 | cleared by the reset only |
| u32 @0xE8C/0xE90 | start frame / start frame<<12 snapshot |
| u32 @0xE94/0xE98 | animation counters (see §7) |
| u32 @0xE9C / 0xEA0 | record pointers A / B (the pair/one animation sources) |
| u32 @0xEA4 / 0xEA8 | integer (frames) fed to the samplers via cvt.s.w |
| u32 @0xF08 | motion-set header: node sources @+0x18C/+0x1A8, destination @+0x1AC |
| u8 @0x26E | "animation ran this frame" flag; selects apply vs advance in the tail |

## 1. 0x2532C8(f) — snapshot (leaf)

`[f+0xE78] = [f+0xC0]`; `[f+0xE60] = [f+0x30]`, `[f+0xE64] = [f+0x34]`, `[f+0xE68] = [f+0x38]`
(four word copies, all loads before all stores). v0 = [f+0xC0].

## 2. 0x2532F0(f) — reset (calls 0x2532C8, 0x1D5990)

1. `0x2532C8(f)`.
2. `u8@f+0x26E = 0`; `[f+0xE74] = [f+0xE8C] = [f+0xE90] = [f+0xE94] = [f+0xE98] = [f+0xE88] = 0`;
   three words at `f+0xE7C` = 0.
3. For i in 0..21: `copy_m(0x1D40EA0 + i*0x90, [[f+0xF08]+0x18C] + i*0x90)` (64 bytes each).
4. Returns v0 = 0 (the loop's final `slti`).

## 3. 0x253650(f) — try to start the current record as state 1

```
t0 = [f+0xC0]
if ([f+0xE78] == t0):
    if (u8@f+0x178 != 3) return 0
    if (u8@f+0x25F == 0) return u8@f+0x26E   # the beq at 0x253688 lands on the plain jr
else:
    if (u8@f+0x25F == 0) fall through         # the beq at 0x253688 is not taken (a0 != a2)
a0 = s16@f+0x94
a3 = max(0, u8@[t0+0x1C] - a0)                # movz at 0x2536A4 zeroes a negative a3
if (a3 == 0) a2 = 0                            # the daddu in the beqz delay slot
else if (u8@[t0+0x30] == 0):
    a2 = (s16@f+0x14C < 0) ? 16 : 4           # movz at 0x2536F0
elif (a0 < u8@[t0+0x30] - 1):
    a2 = min(u8@[t0+0x30] - a0 - 1, 16)       # movz at 0x2536DC
else a2 = 0
a2 = min(a2, a3)                              # movn at 0x2536F8 (moves when a3 < a2)
if (a2 < 2) return u8@f+0x26E
u8@f+0x26E = 1; [f+0xE74] = 1; [f+0xE70] = a2 << 12; [f+0xE6C] = a2
return u8@f+0x26E
```

## 4. 0x253728(f) — reaction/counter move (state 2; calls 0x1A0250, 0x1A4278)

```
if ([f+0x334] == 0 or u8@f+0x178 == 3 or s16@f+0x94 >= s16@f+0x322):   # three guards, 0x253740–60
    if ([f+0xC4] == 0) return u8@f+0x26E
    [f+0xE74] = 2; u8@f+0x26E = 1
    [f+0xE6C] = u8@f+0x17B; [f+0xE70] = u8@f+0x17B << 12
    return u8@f+0x26E
rec = moveset_record(f, u16@f+0x328)
n = s16@f+0x322 - s16@f+0x94 + 1
[f+0xE6C] = n; [f+0xE70] = n << 12
if (u8@[[f+0xC0]+0x31] >= s16@f+0x94):        # the beql at 0x25379C: taken runs its delay slot
    [f+0xE6C] = 0; [f+0xE70] = 0              # delay slot + the jump target 0x2537E0
elif (u8@[rec+0x30] != 0):
    fr = flow_reaction_start_frame_thunk(f)
    if (!(fr + 1 < u8@[rec+0x30]) && !(u8@[rec+0x31] < fr + 1)) {
        [f+0xE6C] = 0; [f+0xE70] = 0          # 0x2537DC/0x2537E0
    }                                          # else the window stays
[f+0xE74] = 2; u8@f+0x26E = 1
return u8@f+0x26E
```

## 5. 0x253840(f) — extend the running anim to state 3

```
if ([f+0x334] != 0) return u8@f+0x26E
a0 = s16@f+0x94
v1 = u8@[[f+0xC0]+0x1C] - a0
if (v1 >= 16) return u8@f+0x26E
a2 = v1 + 1
if (s16@f+0x14A <= 0) a2 = a0                 # movz at 0x253870 (moves when a3(=0) ≤ v0 fails: slt a3,v0 == 0)
if (a2 < 2) return u8@f+0x26E
[f+0xE74] = 3; u8@f+0x26E = 1
[f+0xE70] = a2 << 12; [f+0xE6C] = a2
return u8@f+0x26E
```

## 6. 0x2538A0(f) — apply the animation (calls 0x1852E0, 0x182CC8, 0x1A0250, 0x1A4278, 0x182D28, 0x252C28, 0x1D4D38)

Dispatch on `st = [f+0xE74]` (0x2538DC): st == 2 → the state-2 block; st >= 3 → st == 3 enters the
state-3 block by landing on its `sw $zero, 0xE98` (0x2539E4); st == 1 → the state-1 block (the
`beql` delay slot loads a3 = [f+0xE6C]); st <= 0 or st >= 4 → straight to the tail guard.

**st == 1** (0x253914):
```
[f+0xE9C] = [f+0xE78]
[f+0xEA4] = s16@f+0x96 - 1
[f+0xEA0] = [f+0xC0]
[f+0xEA8] = s16@f+0x94 - 1
[f+0xE94] = [f+0xE6C] - 1
[f+0xE98] = [f+0xE70] - 0x1000
[f+0xE8C] = [f+0xE6C]
[f+0xE90] = [f+0xE70]
```

**st == 2** (0x25395C): if `[f+0xC4] != 0` (the `bnel` delay slot loads a1 = [f+0xE6C]):
```
[f+0xE9C] = [f+0xC0]
[f+0xEA4] = u8@f+0x17C + [f+0xE6C] - 1
[f+0xEA0] = [f+0xC4]
[f+0xEA8] = u8@f+0x17A - 1
[f+0xE8C] = [f+0xE6C]; [f+0xE90] = [f+0xE70]; [f+0xE94] = 0; [f+0xE98] = 0
```
else (0x253968): `[f+0xE9C] = [f+0xC0]`; `rec = moveset_record(f, u16@f+0x328)`;
`[f+0xEA4] = s16@f+0x322` (the jal's delay slot, so it lands before the callee's result);
`[f+0xEA0] = rec`; `fr = flow_reaction_start_frame_thunk(f)`; `[f+0xEA8] = fr`;
`[f+0xE8C] = [f+0xE6C]`; `[f+0xE90] = [f+0xE70]`; `[f+0xE94] = 0`; `[f+0xE98] = 0`.

**st == 3** (0x2539E4/0x2539E8): `[f+0xE98] = 0` (the jump target); `[f+0xE9C] = [f+0xC0]`
(the `blez` delay slot, always runs);
`[f+0xEA4] = (s16@f+0x14A > 0) ? u8@[[f+0xC0]+0x1C] : 0`;
`[f+0xEA0] = moveset_record(f, u16@[[f+0xC0]+0x10])`; `[f+0xE8C] = [f+0xE6C]`;
`[f+0xE90] = [f+0xE70]`; `[f+0xEA8] = [f+0xE94] = 0`.

**Tail guard** (0x253A34, re-reads [f+0xE74], which nothing above changed): st == 1 → one-buffer
path with `rec = [f+0xEA0]` (the `beql` delay slot); st <= 0 or st >= 4 → return; else (2, 3) →
two-buffer path with `rec = [f+0xE9C]`.

*One-buffer path* (0x253A5C), buffer = 0x2D9020:
1. `motion_sample_relevel([rec+0x00], 0x2D9020, f, s32@[rec+0x28] >> 31, cvt.s.w([f+0xEA8]))`.
2. `keyframe_scale(0x2D9020, f)`.
3. With `nodes = [[f+0xF08]+0x1A8]`, `f4 = [0x2D9020+0x10]`, `f3 = [0x2D9020+0x18]` (both read
   before the writes):
   `[0x2D9020+0x10] = [nodes+0x00]*f4 + [nodes+0x08]*f3`;
   `[0x2D9020+0x18] = [nodes+0x20]*f4 + [nodes+0x28]*f3` (each product single-rounded, then add).
4. For i in 0..2: `[f+0xE7C+i*4] = [f+0xE60+i*4] - [0x2D9020+0x10+i*4]` (float).
5. `body_write(u16@f+0x3E, f, 0x2D9020, 0x1D40EA0)`.
6. For i in 0..21, j in 0..3:
   `sub4_to([[f+0xF08]+0x1AC] + i*64 + j*16, [[f+0xF08]+0x1A8] + i*64 + j*16, 0x1D40EA0 + i*0x90 + j*16)`.

*Two-buffer path* (0x253B98), buffers 0x2D9190 (out0) and 0x2D9020 (out1):
1. `motion_sample_relevel([rec+0x00], 0x2D9190, f, s32@[rec+0x28] >> 31, cvt.s.w([f+0xEA4]))`;
   `keyframe_scale(0x2D9190, f)`.
2. `rec2 = [f+0xEA0]`; `motion_sample_relevel([rec2+0x00], 0x2D9020, f, s32@[rec2+0x28] >> 31,
   cvt.s.w([f+0xEA8]))`; `keyframe_scale(0x2D9020, f)`.
3. `f21 = [0x2D9020+0x10]`, `f20 = [0x2D9020+0x18]`; `quat_matrix(stack, 0x2D9190+0x30)`;
   `[0x2D9020+0x10] = m[0]*f21 + m[2]*f20`; `[0x2D9020+0x18] = m[8]*f21 + m[10]*f20`
   (m = the 16 matrix words, only these four read; the stack buffer is above the compared RAM,
   so the port keeps the matrix in a local).
4. For i in 0..2: `[f+0xE7C+i*4] = [0x2D9020+0x10+i*4] - [0x2D9190+0x10+i*4]` (float).
5. `body_write(u16@f+0x3E, f, 0x2D9190, 0x1D40EA0)`; `body_write(u16@f+0x3E, f, 0x2D9020, 0x1D41B00)`.
6. For i in 0..21, j in 0..3:
   `sub4_to([[f+0xF08]+0x1AC] + i*64 + j*16, 0x1D41B00 + i*0x90 + j*16, 0x1D40EA0 + i*0x90 + j*16)`.

## 7. 0x253D50(f) — advance the animation clock

```
st = [f+0xE74]
if (st == 1):
    a1 = [f+0xE98]
    if (a1 > 0):  [f+0xE98] = a1 - |[s32 f+0xCC]|; [f+0xE94] = [f+0xE94] - 1
    elif (a1 == 0): pass
    else:         [f+0xE98] = 0; [f+0xE94] = 0
elif (2 <= st <= 3):
    a1 = [f+0xE98]; v1 = [f+0xE90]
    if (a1 < v1):     [f+0xE98] = a1 + |[s32 f+0xCC]|; [f+0xE94] = [f+0xE94] + 1
    elif (v1 < a1):   [f+0xE98] = v1; [f+0xE94] = [f+0xE8C]
elif (st == 0):
    [f+0xE90] = [f+0xE94] = [f+0xE98] = [f+0xE8C] = 0   # the beql delay slot + 0x253D88–94
```
(|x| is the `bltzl`/`negu` pair: negate when negative, u32 wrap. st >= 4 returns: the `slti`
`v0 = st < 4` in the first `beq`'s delay slot feeds the `beqz` at 0x253D78.)

## 8. 0x253440(f) — the pump

```
if (flow_paused() != 0) return                       # jal 0x1A8F70
if ([0x356088] != 0):
    [0x356088] = [0x356088] - 1                      # the jal delay slot sw, v0 from the beqz slot:
    anim_reset(f)                                    # a countdown (0x2533A8/0x253400 set 20), not v0
    goto tail(v8 = u8@f+0x26E)
rec = [f+0xC0]
u8@f+0x26E = 0
a1 = ([rec+0x28] & 1) != 0 or u8@f+0x173 != 0
s1 = ([rec+0x28] & 2) != 0
       or u8@f+0x330 != 0
       or (u8@[rec+0x30] != 0 and u8@[rec+0x31] >= s16@f+0x94)
       or s16@f+0x15A != 0
       or (u8@f+0x261 != 0 and u8@f+0x173 != 0)
if (u8@f+0x257 != 0) { s1 = 1; a1 = 1 }
st = [f+0xE74]
if (st == 1):
    if ([f+0xE98] <= 0): [f+0xE74] = 0; goto L5B0    # the blezl delay slot
    elif (a1 == 0): goto L5B8
    else: [f+0xE74] = 0; goto L5B0                   # the b delay slot at 0x25356C
elif (st < 2): goto L5B0                             # st <= 0
elif (st == 2):
    if ([f+0xE98] < [f+0xE90]): goto L5A8
    else: [f+0xE74] = 0; goto L5B0
elif (st == 3):
    if ([f+0xE98] < [f+0xE90] and u8@f+0x25F == 0): goto L5A8
    else: [f+0xE74] = 0; goto L5B0
else: goto L5B0                                      # st >= 4
L5A8: if (s1 != 0) [f+0xE74] = 0                     # the bnel delay slot; both ways → L5B0
L5B0: if (a1 != 0) goto L5CC else goto L5B8
L5B8: if (anim_try_start(f) != 0) goto tail(u8@f+0x26E)
L5CC: st = [f+0xE74]
if (st == 1) goto tail(u8@f+0x26E)
if (s1 != 0) goto tail(u8@f+0x26E)                   # 0x2535D8 → 0x25360C
if (st == 2) goto tail(u8@f+0x26E)
if (anim_reaction(f) != 0) goto tail(u8@f+0x26E)
if ([f+0xE74] != 0) goto tail(u8@f+0x26E)
anim_extend(f)
tail(v8):
if (v8 != 0) anim_apply(f) else anim_advance(f)
anim_snapshot(f)
return 0
```

The `s1`/`a1` gates at 0x253490–0x253528 are a chain of likely-branches; the flat predicates above
are the verified reduction (each `beql`/`bnel` target and delay slot checked one by one).

## Ports

| Original | Port | Where |
| --- | --- | --- |
| 0x2532C8 | `fight::copy_30f_e60_c0_e78` | frame.cpp (earlier) |
| 0x2532F0 | `fight::fighter_stage_motion_bones` | frame.cpp (earlier) |
| 0x253650 | `fight::fighter_arm_root_push` | frame.cpp (earlier) |
| 0x253728 | `fight::fighter_set_e6c_e70_e74_window` | frame.cpp (earlier) |
| 0x253840 | `fight::fighter_set_e6c_e70_e74` | frame.cpp (earlier) |
| 0x253D50 | `fight::fighter_step_root_push` | frame.cpp (earlier) |
| 0x2538A0 | `fight::anim_apply` | fighter_state.cpp |
| 0x253440 | `fight::fighter_state_pump` | fighter_state.cpp |

`anim_apply`'s quat matrix (step 3 of the two-buffer path) is computed with
`quat_matrix_words_to` (yaw.h), the word form of the ported 0x252C28: the original keeps the
matrix in its own stack frame, which is above the compared RAM and not memory the port owns.
