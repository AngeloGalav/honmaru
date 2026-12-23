# Record scan — the per-frame move-record processors 0x1C2B08 and 0x1C27E8

Facts from the raw disassembly (read 2026-12-18). The spine calls the pump twice per fight frame,
`0x1C2B08(0)` then `0x1C2B08(1)` (frame.cpp `call(ram, h, 0x19A460/0x19A7B0, 0x1C2B08, {which})`).
The pump walks the two tracked objects and every fighter and runs the worker on each; the worker
replays the current move bank's per-frame record list through `0x1C1240` and drives two
`0x23C178` effect calls. 4800 live fallback hits (the biggest after 0x253440).

## 1. The pump 0x1C2B08(which)

Frame 0x60. `s3 = which`, then:

1. `s4 = fighter_count()` (0x1B9DF8, ported `fighter_count`).
2. `s2 = fighter_at(0)` (0x1B9E08, ported `fighter_at`) — the `jal`'s delay slot
   (`daddu $a0, $zero, $zero` at 0x1C2B34) runs before the callee, so it is always called with
   `a0 = 0`, whatever `which` is.
3. If `which == 0`: `fighter_fill_29c_neg1([0x2A9420])` then `fighter_fill_29c_neg1([0x2A9424])`
   (0x1C1150, ported). The `which != 0` branch (plain `bnez` at 0x1C2B38, delay slot
   `s2 = v0` always runs) skips both.
4. `worker([0x2A9420], which)` then `worker([0x2A9424], which)` (0x1C27E8).
5. If `s4 > 0` (plain `blez` → epilogue): for `i = 0; i < s4; i++` call
   `worker(s2 + i * 0xF20, which)` — the loop advances `s2` by `0xF20` in the `bnez` delay slot,
   so it runs on every iteration including the last.

Both `[0x2A9420]`/`[0x2A9424]` are fighter-shaped objects (the worker reads the fighter fields
below off them); they are the same two words the frame flow tracks (frame_spine.md 5).

## 2. The worker 0x1C27E8(f, flag) — prologue gates

Frame 0x90. `s3 = f`, `s5 = flag`, `s2 = s16@f+0x94`, `s4 = s16@f+0x98`,
`s1 = u32@[u32@f+0xC0 + 0x24]` (the move bank's record-list pointer).

- `flag == 0` → `s16@f+0x320 = 0` (the `bnez` at 0x1C281C skips only that store).
- If `u32@f+0x4C != 0` → jump straight to the record-scan gate (§5).
- If `flag == 0` → jump to §4.
- Else if `s16@f+0x2C8 != 0` (§3): `s0 = u32@[u32@f+0xF08 + 0x18C]` (the stage block); zero the
  three s16 words at `sp+0x10/0x12/0x14`; then two calls
  `0x23C178(3, sp)` — first with `sp[0..8] = cvt.w.s` of the floats at `s0+0x22C0/0x22C4/0x22C8`,
  then with `sp[0..8] = cvt.w.s` of `s0+0x2B30/0x2B34/0x2B38`. Then §5.
- Else (§4): if `s16@f+0x2CA == 0` → §5. If `(u32@gp-0x6B54 /* 0x35601C */ & 1) == 0` → §5.
  Otherwise the same two `0x23C178` calls with `a0 = 4` instead of 3.

`cvt.w.s` truncates (interpreter fact); the s32 result is stored via `swc1` (bit pattern).
`0x23C178`'s return value is never read on any path.

## 3. The record-scan gate (§5)

`0x1C2958`: `v0 = u8@f+0x19B` — every path lands here with that reload (the `beql` at 0x1C28C8
nullifies its delay slot reload only on the `flag != 0 && s16@f+0x2C8 == 0 && s16@f+0x2CA != 0`
path, where `v0` is `s16@f+0x2C8 = 0` anyway). If `u8@f+0x19B == 0` → return. If
`s1 == 0` (no record list) → return.

## 4. Phase 1 — the wide scan

```
v1 = u8@f+0x260
v0 = s4 - 1                       # delay slot of the beqz — always runs
if (v1 != 0) s4 = sext16(v0)      # the counter s16@f+0x98 ticks down
s0 = s2                           # delay slot of the slt/beqz at 0x1C2984 — always runs
if (s2 < s4 && s32@f+0xCC < 0) { swap(s2, s4); s0 = s2 }
while (s4 < s0) {                 # 0x1C29AC beql / 0x1C2A54 bnel re-check
    s1 = u32@[u32@f+0xC0 + 0x24]  # the list is re-read every pass
    s2 = s0 - 1                   # the next pass counts one frame down
    for (entry = s1; u16@entry != 0; ) {   # 8-byte entries, u16 header at +0
        if (header & 0x4000)                                    # from-frame row
            if (s0 < (header & 0xBFFF)) { entry += 8; continue }   # not reached yet
        elif (header & 0x2000)                                  # until-frame row
            if ((header & 0xDFFF) < s0) { entry += 8; continue }   # already passed
        elif (header & 0x8000) { entry += 8; continue }
        elif (u16@entry != s0) { entry += 8; continue }         # exact-frame row
        0x1C1240(entry + 2, f, flag)      # return value ignored
        entry += 8
    }
    s0 = s2                       # = s0 - 1
}
```

The "skip" branches all land on the shared advance (`0x1C2A38`): `entry += 8` in the branch delay
slot, reload the header, and if nonzero continue scanning — a skip never ends the pass, only the
list terminator does. The header-bit tests are `andi` results (unsigned); `s0`/`s2`/`s4` are the
sign-extended `lh` values (signed `slt`).

## 5. Phase 2 — the 0x8000 scan

Reached when phase 1's `s4 < s0` fails (directly via the `beql` at 0x1C29AC, which loads
`s2 = s16@f+0x9C` in its delay slot and keeps `v1 = u8@f+0x260` from phase 1, or by fall-through
at 0x1C2A5C, which reloads both).

```
s4 = s16@f+0x9E                   # delay slot of the beqz at 0x1C2A64 — always runs
if (u8@f+0x260 != 0) s4 = sext16(s4 - 1)
s0 = s16@f+0x9C
while (s4 < s0) {
    s1 = u32@[u32@f+0xC0 + 0x24]
    s2 = s0 - 1                   # delay slot — always runs
    for (entry = s1; u16@entry != 0; ) {
        if (!(u16@entry & 0x8000)) { entry += 8; continue }
        if ((u16@entry & 0x7FFF) != s0) { entry += 8; continue }
        0x1C1240(entry + 2, f, flag)
        entry += 8
    }
    s0 = s2
}
```

Note the phase-2 `s4` is *replaced* by `s16@f+0x9E` (then possibly decremented), not the phase-1
counter; and the list-empty exit jumps back to the `s0 = s2; recheck` head (0x1C2AD0), so an empty
list ends the loop after one pass (`s0` drops below `s4`… only if `s4 >= s0 - 1`; otherwise the
loop keeps passing an empty list while decrementing `s0` — port literally).

## 6. Callees

- `0x1C1240(record, f, flag)` — 5540 bytes, 31 calls: the record executor. Ported as
  `req_effect` (`core/fight/effects.cpp`); the port calls it through the dispatcher, so in the
  diff test it runs as the port while everything it nests stays original.
- `0x23C178(kind, params)` — 408 bytes: kind `< 0x43` looks up a table via `0x269180(kind, 0)`,
  converts the three s32 params at `params+0/4/8` to floats, appends `1.0`, and calls `0x23F580`;
  then reads s16 at `params+0x10/0x14`. Not ported; hook. It appears in the live census on its own
  (17 hits).
- `fighter_count`, `fighter_at`, `fighter_fill_29c_neg1` — ported (`fighters.h`, `body.h`),
  called directly.

## 7. Port

`fight::record_scan_worker(ram, f, flag, sp, call)` and `fight::record_scan_pump(ram, which,
call)` (`core/fight/record_scan.cpp`), dispatch entries `P(0x1C27E8, 0x90, …)` and
`P(0x1C2B08, 0x60, …)`. The pump calls the worker **through the dispatcher** (as the original's
`jal` does), so the worker's `0x90` frame is claimed by the dispatcher and the effect pair's
parameter block lands at the original's absolute stack addresses; the worker's `0x23C178`
parameter block lives at `sp+0x00..0x14` (real stack RAM — the hooked callee reads it back
through the interpreter). Diff test: `record_scan` (tools/diffharness/diff_record_scan.cpp).
