# Camera shot record — `0x21E678`

The director (`0x216928`, `docs/specs/camera_director.md` §2) calls `0x21E678(0x2CA540, A, B)`
after the shot selector, once per frame. Frame 0x90. Facts from the raw disassembly
(`build/dis_21E678.txt`) and the interpreter, 2026-12-20.

Args: `tbl = a0` (the camera flow table `0x2CA540`), `A = a1`, `B = a2` (the two fighters).
The three `lui 0x2D` constants below are fixed addresses that coincide with `tbl` offsets for
this one table; the machine code uses the constants, not `tbl + …`.

```
if pad_active_p2() == 0: return                       // u32@0x357D8C
if flow_state() == 0xC: callee 0x21C6C8(0x2CA7B0, A, B)   // = tbl + 0x270 (lui 0x2D, addiu -0x5850)
mode = u32@0x2CA540                                   // = tbl + 0x0 (lui 0x2D, addiu -0x5AC0)
v1   = u32@(tbl + 0x270)      // the director's "m"
sel  = u32@(tbl + 0x274)      // the director's "q"

if mode == 0 or v1 ∈ {6, 8, 9, 0xA, 0xC} or (v1 == 7 and sel >= 3):
    ── tail ──
    callee 0x2187B0(tbl + 0xB0,  A, B)
    callee 0x2187B0(tbl + 0x190, A, B)
    callee 0x2187B0(tbl + 0x270, A, B)
    if u32@(tbl+0xB0)  != 0 and u32@(tbl+0xCC)  == 0: goto final
    if u32@(tbl+0x190) != 0 and u32@(tbl+0x1AC) == 0: goto final
    if u32@(tbl+0x270) != 0 and u32@(tbl+0x28C) == 0: goto final   // == 0 still calls 0x21F050
    callee 0x21F050(tbl, A, B)
else:
    ── switch on mode (mode != 0 here) ──
    mode == 1: callee 0x21BD78(tbl + 0x270, A, B)
    mode == 2: flow_state() == 0x15 ? callee 0x21BFF8(tbl + 0x270, B, A)   // A/B swapped
                                     : callee 0x21BFF8(tbl + 0x270, A, B)
    else:      nothing
final:
    if flow_state() == 8: u32@0x2CA544 = 0            // = tbl + 0x4
    return
```

The gate comes from the pipelined compare chain at `0x21E6E8..0x21E73C`: the branches to
`0x21E73C` carry `a1 = 0` (tail) and only the fall-through sets `a1 = 1` (switch); `v1 == 7`
with `sel < 3` is the one `0x21E720`-chain entry that reaches the switch (its `beq`s against
8/9/0xA all miss). `flow_state()` (`0x1BB590`, `lw -0x5340($gp)` = `u32@0x357830`) is called at
the three points shown — callees can change it, so the port calls it there too, never caches
it. The `lui $s7, 0x2D` at `0x21E6C8` sits in the `bne` delay slot, so `s7 = 0x2D0000` on every
path.

Traps found while porting (the interpreter caught all three — hand-decoding the `lui`/`addiu`
pairs by eye produced `0x2AA540`/`0x2AA7B0`, which are wrong):

- the mode word is `0x2CA540` (`0x2D0000 − 0x5AC0`), **not** `0x2AA540`;
- the final clear is `0x2CA544`, **not** `0x2AA544`;
- the `0xC` record is `0x2CA7B0` (`0x2D0000 − 0x5850`), **not** `0x2AA7B0`.

## Callees

| Addr | Ported | Args | Size |
| --- | --- | --- | --- |
| `0x197A48` | `pad_active_p2()` | — | stub |
| `0x1BB590` | `flow_state()` | — | stub |
| `0x21C6C8` | hook | `(0x2CA7B0, A, B)` | 12 insns: `0x2186E8` init + `sw 0xA` at +0 |
| `0x21BD78` | hook | `(tbl+0x270, A, B)` | 159 insns |
| `0x21BFF8` | hook | `(tbl+0x270, A, B)` | 435 insns |
| `0x2187B0` | hook | `(sub-record, A, B)` ×3 | 54 insns: 13-entry jump table (`0x317AF0`) on `u32@(sub)`; cases init the sub-record (`0x21C6F8` writes `0xA`, `0x21C778` writes `0xB`, …) or return |
| `0x21F050` | hook | `(tbl, A, B)` | 227 insns |

The five hooked callees are new census entries.

## Nested-state facts (diff-test emulations)

The nested callees are not self-contained: some read state the original inherited.

- **Registers.** In the original, the jal at `0x21E678` inherits its register state; below
  `v0`/`v1`/`a0-a2` that state is all-zero (verified with the interpreter: `a3 = 0` etc. at
  every hook entry). The diff test's hook therefore zeroes all GPRs (except `gp`/`sp`/`ra`)
  and all FPRs before `call_nested`.
- **Stack.** `0x2186E8` (the record init) copies 16 bytes of its own frame into the record and
  `func_218888`/`func_21B4B8` read uninitialized frame locals (e.g. the FLT_MAX vs 0.5 writes
  at sub-record `+0x60`/`+0x90`). The diff test snapshots the RAM above the compare end (the
  stack) before the original run and restores it before the port run, and the hook starts
  nested callees at `kStackTop − 0x90` (`dispatch_set_sp`), the sp the original's jal had.

## Port

`camera_shot_record(ram, tbl, A, B, call)` in `core/fight/camera_shot_record.{h,cpp}`, dispatch
entry `P(0x21E678, 0x90, none, …)` with the `hook_call` lambda.
