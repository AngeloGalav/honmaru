# Camera view record build `fn @ 0x180498` (verified, 2026-12-20)

The view builder's second tail callee (`docs/specs/camera_view.md` §5, 2401 live hits), called
as `0x180498(camera_slot_ptr(0))` — the input record is the camera slot matrix at `0x1CC96B0`.
Frame 0xE0 (`ra` at `sp+0xD0`, `s0..s7` at `sp+0x50..0xC0`). It fills **record A at 0x2C66A0**
(and, on the non-demo path, **record B at 0x2C6890 = A + 0x1F0**) and always returns
`0x2E0000` (the `lui 0x2E` sits in the tail `beqz` delay slot, so it runs on every path) — the
view builder passes that through as its flow word. Disassembly `build/dis_180498.txt`.

Constants: `s7 = 0x2C0000`, `A = s1 = 0x2C66A0`, `B = 0x2C6890`, fighter table
`0x2A9420` (`lui 0x2B` + `-0x6BE0`), recorder block pointer `u32@0x357468` (`gp−0x5708`),
demo fighter pair `u32@0x2B9420` / `u32@0x2B9424`, `gp−0x5754 = f32@0x35741C` (0.0),
`gp−0x5750 = f32@0x357420` (0.0), `gp−0x7738 = f32@0x355438` (750.0), `gp−0x7734 = f32@0x35543C`
(−750.0), `f32@0x3569C8` (−max float), `u32@0x2DFBBC` (a runtime pointer; `+0x1C` is a float),
`0x357988 = gp−0x51E8`.

## 1. Head (both paths)

```
s0 = a0 (input record, 4 quads)
[A+0x00..0x3F] = [s0+0x00..0x3F]                       // 4 lq/sq
M = camera_slot_focal_ptr(0) = 0x1CC96F0
[A+0x40+0x10·j] = vec_mat(M, [s0+0x10·j])              // VU0 vmulax/vmadda, j = 0..3
camera_slot_10_copy(A+0x80, 0)
view_record_build(A+0x90)
vec::transpose_to(A+0x110, A+0x90)
s3 = 0; s2 = 0
[A+0xDC] = f32@0x35741C
f0 = camera_result_float(1)                            // delay slot: [A+0xEC] = f32@0x357420
[A+0x1D0] = f0
[0x357988] = 0
[A+0x1D4] = f32@0x3569C8                               // delay slot of the demo_active call
if (!demo_active()) goto §3
if (0x25C5A0()) goto §3
```

## 2. Demo path (demo_active and `0x25C5A0() == 0`)

```
F = 0x25C068()                       // pad fighter (round_flow.md §state 0x12)
port = s16(F+0x3C)
if (!demo_bit(0x40, port)) { s2 = 0; s0 = A; goto §4 }   // blezl s2 at 0x18064C
s2 = 1; s0 = A
G = u32@(0x2A9420 + 4·port)
[A+0x1F0..0x1FF] = [u32@([G+0xF08]+0x18C) + 0x7C0..0x7CF]   // quad
[A+0x200..0x20F] = [[G+0xF08]+0x160..0x16F]                 // quad
[A+0x210] = [G+0xDA8]; [A+0x214] = [G+0xDAC]
[A+0x1D4] = f32@([G+0xF08]+0x168)
```

Then the SDK McInvM44-style shuffle (`0x180654..0x1806B8`). With `P = camera_slot_ptr(0) =
0x1CC96B0` and rows `m0..m3` = the quads at `P+0x00/0x10/0x20/0x30`; `vf0` is 0 (no EE code in
the program ever writes `vf0` — `qmfc2 v1, vf0` at `0x18066C` is the only `vf0` read and the
interpreter forces `vf0` to zero, so the model is `vf0 = 0`). The MMI forms (ee_mmi.cpp):
`pextlw d, S, T = (T.w0, S.w0, T.w1, S.w1)`, `pextuw d, S, T = (T.w2, S.w2, T.w3, S.w3)`,
`pcpyld d, S, T = (T.w0, T.w1, S.w0, S.w1)`, `pcpyud d, S, T = (S.w2, S.w3, T.w2, T.w3)`;
`qmtc2`/`qmfc2` move the whole quad. The result is the transpose of the matrix's first three
columns plus a fourth row of the negated dot products of `m0..m2` with `m3.xyz`:

```
sp+0x00 = (m0.x, m1.x, m2.x, 0)
sp+0x10 = (m0.y, m1.y, m2.y, 0)
sp+0x20 = (m0.z, m1.z, m2.z, 0)
sp+0x30 = ( −(m0.x·m3.x) − m0.y·m3.y − m0.z·m3.z,
            −(m1.x·m3.x) − m1.y·m3.y − m1.z·m3.z,
            −(m2.x·m3.x) − m2.y·m3.y − m2.z·m3.z,   m3.w )
            // vadda 0, then vmsubax/vmsubay/vmsubz: per lane ee::msub(acc, b, c),
            // product rounded first, then the subtract (ee_float.h).

a3 = camera_slot_focal_ptr(0) = 0x1CC96F0
G = u32@(0x2A9420 + 4·port)                          // re-read
s0 = 0x30·s2 + A + 0x1F0;  s1 = s0 + 0x10
[s0+0x10..0x1F] = [0x30·s2 + A + 0x1D0..0x1DF]       // quad copy
[s0+0x24] = [0x30·s2 + A + 0x1E4]                    // always (delay slot of the beqz)
f1 = ([u32@([G+0xF08]+0x174)] == 0) ? 750.0 : −750.0 // gp−0x7738 / gp−0x7734
x = ee::add(f32@(s0+0x10), f1);  [s0+0x10] = x       // delay slot, BEFORE the callee reads it
vec_mat_to(sp+0x40, 0x1CC96F0, s0+0x10)              // v × focal matrix
w = f32@(sp+0x4C);  quad_scale(sp+0x40, sp+0x40, ee::div(1.0f, w))
[s0+0x20] = bits of cvt.w.s(f32@(sp+0x40))           // (int) truncation, as float bits
[s0+0x24] = bits of cvt.w.s(f32@(sp+0x48))
vec_mat_to(s0, sp, s0+0x10)                          // v × the shuffled matrix
s2 = 2; s0 = A; goto §4                               // s0 = A from the branch delay slot
```

## 3. Non-demo path (and demo-skip)

```
s1 = B = 0x2C6890; s0 = 0; s5 = 0x30; s4 = 1
for (port = 0; port < 2; port++) {
    if (!demo_bit(0x40, port)) { [0x357988] = 1; continue; }  // 0x18082C, the passing path
    G = u32@(0x2A9420 + 4·port)                              // branches past it
    dst = 0x30·s2 + B                                 // s2 = entries written so far
    [dst..dst+0xF] = [u32@([G+0xF08]+0x18C) + 0x7C0..]   // quad
    [dst+0x10..0x1F] = [[G+0xF08]+0x160..]               // quad
    [dst+0x20] = [G+0xDA8]; [dst+0x24] = [G+0xDAC]
    [A+0x1D4] = max(f32@([G+0xF08]+0x168), f32@(A+0x1D4))   // c.lt.s + mov, both paths store
    s2++; s3++
}
if (flow_test_3579e4(0x10) != 0 && s3 > 0) [0x357988] = 0   // bgtzl delay slot at 0x180854:
s0 = A                                                      // nullified when s3 == 0
goto §4
```

The clear of `[0x357988]` runs only when `flow_test_3579e4(0x10) != 0` **and** `s3 > 0` — the
store sits in the `bgtzl s3` delay slot at `0x180854`, and the likely branch nullifies it when
`s3 == 0`. `s0 = A` on both paths.

## 4. Tail (both paths; `s0 = A` on every entry)

```
f0 = ee::div(1.0f, f32@(s0+0x1D4))                   // div.s, not a multiply
[s0+0x250] = 0x30·s2 + s0 + 0x1F0                    // a pointer value
[s0+0x1D8] = f0                                       // delay slot of flow_get_1cc9900()
v0 = (flow_get_1cc9900() > 0) ? 1 : 0                 // u32@0x1CC9900, sltu zero,v0
[s0+0x1E0] = v0                                       // delay slot of pad_active_p2()
v0 = 0x2E0000                                         // lui 0x2E, delay slot of the beqz
if (pad_active_p2() == 0) { [s0+0x1E4] = 0; return 0x2E0000; }
[s0+0x1E4] = f32@(u32@0x2DFBBC + 0x1C)
return 0x2E0000
```

## 5. New callees ported with it

- `0x2632B0` → `flow_test_1d83e28`: `u32@0x1D83E28 != 0`.
- `0x25C5A0` → `demo_replay_gate`: 0 if `flow_test_1d83e28()`, else with
  `b = *(u32)0x357468`: 0 if `[b+0x1758] == 0`, 0 if `lbu([b+0x1754]+0x19B) == 0`,
  else `([b+0x1DB0] == 0)`.
- `0x25C068` → `demo_pad_fighters` (documented in round_flow.md §state 0x12): with
  `a = u32@0x2B9420`, `b = u32@0x2B9424`, `g = *(u32)0x357468`: if `lbu(a+0x19D) == 0`
  then `[g+0x7A8] = a; [g+0x1754] = b` else `[g+0x7A8] = b; [g+0x1754] = a`; returns
  `[g+0x7A8]`.

All other callees were already ported (`camera_slot_ptr`, `camera_slot_focal_ptr`,
`camera_slot_10_copy`, `view_record_build`, `vec::transpose_to`, `vec::vec_mat_to`,
`sdk::quad_scale`, `camera_result_float`, `demo_active`, `demo_bit`, `flow_test_3579e4`,
`flow_get_1cc9900`, `pad_active_p2`), so the port needs **no hook**.

Port `t4r::fight::camera_view_record_build(ram, a0, sp)` (`core/fight/camera_record.cpp`),
dispatch entry `P(0x180498, 0xE0, integer, …)`; `sp` is the port frame base (the shuffle
scratch sits at `sp+0..0x3F`, the projected quad at `sp+0x40..0x4F`, like the original).
Diff test `camera_view_record` fuzzes the slot matrix, the focal matrix, the gp floats, the
demo globals (forcing `demo_active` ~40% of iterations with a synthetic recorder block at
`0x2D8000` and the fighter pair pointed at the real fighters) and the record regions.
