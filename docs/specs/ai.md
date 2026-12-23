# CPU AI: entry chain, state block, queue (verified 2026-12-04; porting in core/fight/ai.*)

Facts transcribed from the raw disassembly. The AI synthesises a virtual pad word for the CPU
fighter: the per-fighter input glue `fn @ 0x19F200` calls `fn @ 0x1C3A08` instead of reading a
pad when `lbu fighter+0x19D` selects CPU, and feeds the resulting `state`/`edge` words to the
input writer `fn @ 0x19DA48` (docs/specs/requirements.md §4.1).

Status: entry chain, state block, action queue and the small leaves verified and ported; the core
`fn @ 0x1C3E60` and its behaviour callees are being mapped.

## Entry chain (verified)

- `fn @ 0x19F200`: `mode = lbu fighter+0x19D`; `mode < 5` -> jump table `0x30A000[mode]` =
  {`0x19F250` (pad), `0x19F56C`, `0x19F8F0`, `0x19F914`, `0x19F924`} (table dumped via the
  interpreter). The CPU-side branches call `fn @ 0x1C3A08(fighter, &state, &edge)` at
  `0x19F800`, `0x19F8C0` and `0x19F9AC`, then the writer `0x19DA48`.
- `fn @ 0x1C3A08(f, &state_out, &edge_out)` is a five-instruction wrapper to `fn @ 0x1C3940`.
- `fn @ 0x1C3940(f, &state_out, &edge_out)`, with `port = lhu f+0x3E`:
  1. `0x35617C = lw (0x2A9420 + 4*port)` - the fighter standing on that port ("self").
  2. `0x356178 = 0x361060 + 0x480*port` - the per-port AI state block.
  3. `0x356180 = fn @ 0x25C028()` (demo active). Context fighter: demo off -> `lw f+0x60`;
     demo on -> `lw f+0x68` when `lw self+0x4C == 6`, else `lw f+0x60`.
  4. `0x356180 = fn @ 0x1C3E60(context)` - the AI core; the global ends up holding its return.
  5. `new = lhu AI+0x6`, `prev = lhu AI+0x8`: `*edge_out = new & (new ^ prev)`, `AI+0x8 = new`,
     `*state_out = new` (all halfwords).

## AI state block: `0x361060 + 0x480*port` (verified fields)

| off | type | meaning (writer in parentheses) |
| --- | --- | --- |
| 0x00 | u32 | queue scan-direction selector for `0x1CB650` (below) |
| 0x04 | u32 | frame counter: `++` when `lh self+0x94 == AI+0x3C`, else that value is copied to `AI+0x3C` (`0x1C3E60`); its low bit picks the `0x1CB650` scan direction |
| 0x06 | u16 | the synthesised button word; the leaves write it, the wrapper reads it |
| 0x08 | u16 | last frame's button word (edge = `new & (new ^ prev)`) |
| 0x0C | u32 | scripted direction-sequence pointer (see `0x1C46D0`); 0 = none |
| 0x10 | u16 | direction-sequence step |
| 0x3C | u32 | copy of `lh self+0x94` (`0x1C3E60`) |
| 0x40 | u32 | cleared every frame (`0x1C3E60`) |
| 0x44, 0x48, 0x54 | s32 | timer triple: `0x1C3458(v)` sets `0x44 = v`, `0x48 = 0`, `0x54 = v + 0x28`; `0x1CB5B0` clears `0x44`/`0x48` and sets `0x54 = 0x28`; `0x1C3A28` counts them down |
| 0x5C, 0x60, 0x64 | s32 | countdowns set to -1 by `0x1CB5B0` (`0x60` only when `> 0`); `0x64` rearms from `lbu [AI+0x84]+0x1D` (`0x1C3A28`) |
| 0x68 | s32 | countdown; gate of `0x1D0C38` (below) |
| 0x78, 0x298 | - | read by the behaviour leaves (`0x1CD268`, `0x1D3468`); meaning unknown |
| 0x84 | u32 | last fired action's payload pointer (written by `0x1C4548`) |
| 0x8C | s32 | `0x1CB5B0`: `lh AI+0x33C + lh(AI+0x33C + 2*((r&3)+1))` with `r = fn @ 0x2A2538()` |
| 0xF4 | s32 | counter: `++` in `0x1CB5B0` when the payload's `lw +8` has bit `0x00400000` |
| 0x33C..0x344 | s16[5] | base + deltas read by `0x1CB5B0` for `AI+0x8C` |
| 0xA4 | s32 | action-queue count (below) |
| 0xA8 | s32 | fired count: `0x1CA168` adds its count; `0x1CB720` picks `idx < this` |
| 0xAC, 0xB0 | u32 | registered callback pointers used by the twins `0x1D2860` / `0x1D2958` |
| 0xC4 | s32 | gate: while `>= 0` the twins `0x1D2860` / `0x1D2958` do nothing |
| 0x268, 0x26C | u32, s32 | timer pair of `0x1D34C0` (below) |
| 0x31C..0x330 | - | snapshot: `self+0xC0` struct words `+8`, `+4`, `lhu +8` -> `0x31C/0x320/0x324`; same from `context+0xC0` -> `0x328/0x32C`, and `0x330 = fn @ 0x1B9898(lhu [context+0xC0]+8)` (`0x1C3E60`) |
| 0x356..0x35A, 0x360..0x366 | u16/s16 | random-range pairs adjusted by `0x1C3A28` |
| 0x374 | s16 | probability threshold: the twins fire their callback when `(rng() & 0xFFF) < lh AI+0x374` |
| 0x3CC..0x426 | - | per-frame scratch, zeroed/scanned by `0x1C3E60` |

## Action queue at `0x365CE0` (verified)

12-byte entries: `+0` u16 fired flag (0 = pending), `+4` u32 payload, `+8` pointer.

- `fn @ 0x1CA168(cb)`: `n = AI+0xA4`; for each entry `i` in `[0, n)`: if `lhu entry+0 == 0` and
  `cb(entry, AI)` != 0 -> `entry+0 = 1`, count++. Then `AI+0xA8 += count`; return count.
- `fn @ 0x1CB650(p)` (ported): the index of the `(p+1)`-th entry (of `AI+0xA4`) whose fired
  halfword is `> 0` (signed); scans up from 0 when `(lhu AI+4 & 1) == lw AI+0`, down from
  `AI+0xA4-1` otherwise; -1 when fewer qualify. Reads only.
- `fn @ 0x1CB720()` (ported): if `AI+0xA8 <= 0` return -1. Else
  `state = 0x3569D8`, `0x3569D8 = state*5 + 3`, `r = (fn @ 0x2A2538() + state) & 0x7FFF`,
  `p = AI+0xA8 * r` (32-bit mult), `p = p >= 0 ? p : p + 0x7FFF`, `idx = fn @ 0x1CB650(p >> 15)`.
  If `idx < 0` return idx. Entry `e = 0x365CE0 + 12*idx`: `fn @ 0x1C4548(lhu [e+8]+0, lhu [e+8]+2,
  lw e+4)`, then `fn @ 0x1CB5B0(lw e+4, 1)`; return idx.

## Small leaves (verified, ported in core/fight/ai.*)

- `fn @ 0x1C3E28()` -> 0 unless `lw self+0x6D0 == 1`; else `1` when `lw 0x35601C % 24 == 0`
  (unsigned div, `movn` on the remainder), else 0.
- `fn @ 0x1C46C0()` -> `lw self+0x334 > 0` (unsigned) ? 1 : 0.
- `fn @ 0x1D0C38()`: if `AI+0x68 >= 0` -> `AI.h6 = 0x4000`; else if `AI+0x64 < 0` -> `AI.h6 = 0`;
  else `AI.h6 = AI.h8 & 0xF000`. Always returns 1.
- `fn @ 0x1C46D0()` (ported): the scripted direction step. With `seq = lw AI+0xC`: 0 -> return 0
  untouched. Else `step = lhu AI+0x10`, store `step+1`; clear `AI+0xC` when
  `(s16)(step+1) >= lhu seq+2`; read the pair at `t3 = lw(seq+4) + 4*(s16)step`. The direction
  halfword's highest set bit among bits 1..9 gives `code` (bit 1 -> 1 ... bit 9 -> 9, none -> 0);
  the flags halfword at `t3+2` gives `((f&1) << 7) | (f&2 ? 0x10 : 0) | (f&4 ? 0x40 : 0) |
  (f&8 ? 0x20 : 0)`. `AI.h6 = lhu(0x30C4D0 + 2*code) | bits`; return 1. The table `0x30C4D0`
  (u16[10], dumped) = `{0, 0xC000, 0x4000, 0x6000, 0x8000, 0, 0x2000, 0x9000, 0x1000, 0x3000}` -
  the d-pad words (`docs/specs/input.md`), index 0 = none.
- `fn @ 0x1D34C0()` (decoded, not yet ported - needs `0x1CD1A8`): if `AI+0x268 == 0` return 0;
  `t = --AI+0x26C`; if `t != -1`: return 0, but when `t < 0` also `AI+0x268 = 0` and return 1.
  When `t == -1`: `r = fn @ 0x1CD1A8()`; `r == 0` -> return 0; else `AI.h6 = r`; if `r < 0`
  `AI+0x268 = 0` and return 1, else return 0.

## Direction install, fire and notify (verified 2026-12-05, ported)

- `fn @ 0x1C4458(seq)` - install a scripted direction sequence: `AI.h10 = 1`;
  `limit = lhu seq+2`, `base = lw seq+4` (the `lw` rides the `bne` delay slot, so it runs on both
  paths); `AI+0xC = (limit == 1 ? 0 : seq)` - a one-entry sequence is applied now and not kept.
  Then the shared entry tail below applies the entry at `base`; returns 0.
- Shared entry tail (also the body of `0x1C46D0`): `code` = highest set bit among bits 1..9 of
  `lhu base` (none -> 0); bits from `lhu base+2`: `((f&1) << 7) | (f&2 ? 0x10) | (f&4 ? 0x40) |
  (f&8 ? 0x20)` - bits 2 and 3 are tested with the `bnel ..., +1` idiom: a branch-likely whose
  delay slot holds the `ori`, so the OR runs only when the bit is set. `AI.h6 = lhu(0x30C4D0 +
  2*code) | bits`.
- `fn @ 0x1C3458(v)`: `AI+0x54 = v + 0x28`, `AI+0x48 = 0`, `AI+0x44 = v`; returns the AI block
  (its `v0` is the global reloaded).
- `fn @ 0x1C4548(id, flags, payload)` - fire one queued action (`id16 = id & 0xFFFF`,
  `flags16 = flags & 0xFFFF`, both via `andi` before anything else):
  - `id16 == 0x8001` / `0x8002` (the `addiu 0x7FFF`/`sltu < 2` wrap trick): install the sequence
    at `&0x356190` / `&0x356198` (header: `lhu +2` limit, `lw +4` entry base).
  - `id16 > 0x8004` (`sltu` against `0x8004`): install the sequence at
    `lw(lw(self+0x58) + 0x12C) + 8*id16 - 0x40028` (the `lui 0xFFFB`/`ori 0xFFD8` constant is
    `-0x40028`, so the header is `tablebase + 8*(id - 0x8005)`).
    Both install paths then `AI+0x84 = payload` and return -1.
  - Otherwise the button word: `code = 9` when `id16 & 0x200` (bit 9 peeled off in front), else
    the highest set bit among bits 1..8 (the original scans the u16 bit table at `0x30C4F0`
    downward), 0 when none; word = `lhu(0x30C508 + 2*code)` - a copy of the d-pad table at
    `0x30C4D0` - OR-ed with the staging words: for each of `flags` bits 0..3 set (walked through
    a shift register), OR in `lhu(0x356188 + 2*i)`. `word &= 0xFFFF`; `AI.h6 = word`,
    `AI+0x84 = payload`; returns the word.

## Per-frame tick `fn @ 0x1C3A28()` (ported as `ai_frame_tick`)

Globals: `0x356178` = AI, `0x35617C` = self, `0x356180` = context. In order:

- `AI+0x4C = ((lw AI+0x320 & 0x205) == 1)`.
- When `AI+0x84 != 0` and `AI+0x64 < 0`: copy `lbu(payload+0x1D)` into `AI+0x64` when nonzero
  (the store rides a branch-likely, so a zero byte leaves the negative counter alone).
  Then decrement `AI+0x64` when `>= 0`, and each of `AI+0x44, 0x54, 0x7C, 0x60, 0x5C, 0x58,
  0xC4, 0xC8, 0x310` when `>= 0`.
- `AI+0x2A8 = AI+0x29C`; when `AI+0x9C != 0` and `AI+0xA0 != lw(self+0xC0)` clear both.
- With `a1 = lhu AI+0x320`: when `AI+0x50 != 0` it becomes 1 iff `a1` is `0x1052` or `0x3029`,
  and `AI+0xEC` clears when `AI+0x50` fell to 0; when `AI+0x50` was clear it becomes
  `(a1 == lbu(a1 + 0x254) || a1 == 0x3029)` - the original probes through the low half of
  `AI+0x320` itself, not through self - and `AI+0xEC` clears.
- When `lbu(self+0x254)`: `AI+0x54 = 0x28`, `AI+0x64 = -1`, clear `AI+0xF8/0x48/0x44/0x218/
  0x124/0x144`. When `lbu(self+0x259)` and `AI+0x1C < 3`: `AI+0x7C = 0x1E`.
- RNG (`fn @ 0x2A2538`) is drawn at most twice: first only when `lbu(context+0x259)` and
  `AI+0x18 < 2` - if `rand & 0xFFF < lh AI+0x35A` (signed) then `AI+0x8C -= 3`; then always -
  if `rand & 0xFFF >= lh AI+0x380` and `lw(self+0x6BC) < AI+0x38`: `AI+0x8C -= 3`, the four
  words at `AI+0x27C` shift up by one (top dropped), `lw(context+0xC0)` is pushed into
  `AI+0x27C`, and `AI+0x288 = 1` iff the pushed value equals both the old `AI+0x27C` and the
  old `AI+0x280`. Finally `AI+0x38 = lw(self+0x6BC)`.
- Tail, when `lbu(self+0x254)` and `lw(0x2A8BF8)` is neither 1 nor 0xA: `AI+0x54 = 0x28`,
  `AI+0x64 = -1`, `AI+0x48 = AI+0x44 = 0`, then the halfword bumps. The compiler scheduled
  these bumps across guard branches whose always-run delay slots re-store stale registers, so
  the final values are: `AI.h356 = (s16(old356+10) < lh 0x358) ? old356+10 : lh 0x358`;
  `AI.h35A = (s16(old35A+10) < lh 0x35C) ? old35A+10 : lh 0x35C`; and when `AI+0x2B0 > 0`
  (else the tick returns here) `AI.h364 = (s16(old364+40) < lh 0x366) ? old364+40 : lh 0x366`
  and `AI.h360 = (s16(old360+20) < lh 0x362) ? old360+20 : lh 0x362`. All comparisons signed.
- `fn @ 0x1CB5B0(payload)`: when `lw payload+8` has bit `0x00400000` (the original's
  `lui 0x40` - bit 22, not bit 30) bump `AI+0xF4`. When `lbu payload+0x30 == 0` return 0. Else
  `r = fn @ 0x2A2538()` (the SDK LCG, docs/specs/move_setup.md): `AI+0x5C = -1`; `AI+0x8C = lh AI+0x33C
  + lh(AI+0x33C + 2*((r&3)+1))`; `AI+0x60 = -1` when currently `> 0`; `AI+0x64 = -1`;
  `AI+0x54 = 0x28`; `AI+0x48 = 0`; `AI+0x44 = 0`; return the AI block address.
- `fn @ 0x1CB720()` (queue pick, ported): `count = AI+0xA8`; `<= 0` -> -1. `r = fn @ 0x2A2538()`
  first, then `state = 0x3569D8`, `0x3569D8 = state*5 + 3`, `rp = (r + state) & 0x7FFF`,
  `p = count * rp` (the R5900 `mult` writes `rd` = low 32 bits), `p < 0` -> `p += 0x7FFF`,
  `idx = fn @ 0x1CB650(p >> 15)`; `< 0` -> -1. Entry `e = 0x365CE0 + 12*idx`:
  `fn @ 0x1C4548(lhu [e+8], lhu [e+8]+2, lw e+4)` then `fn @ 0x1CB5B0(lw e+4)`; return idx.
- `fn @ 0x1D2860` / `fn @ 0x1D2958` (the twins, ported as `ai_prob_callback` with the slot as
  argument - `AI+0xAC` / `AI+0xB0`): return 0 when `(s32)AI+0xC4 >= 0`, when the slot pointer
  is 0, or when `(rand() & 0xFFF) >= (s16)AI+0x374` (signed `slt`). Else call the slot pointer
  with `a0 = AI` and dispatch on its result `r`: `-1` -> return 0; `-2` -> return 1; `-3` ->
  return 0 when `AI+0xA8 <= 0`, else `1` when `fn @ 0x1CB720()` returns `>= 0`; any other `r`
  writes `AI.h6 = r` - and when `r` is `0x2000` or `0x8000` also calls `fn @ 0x1C3458(0x10)` -
  and returns 1.

## Behaviour leaves around the queue (ported batch 5)

- `fn @ 0x1CD1A8()` (ported as `ai_self88_arm`): return 0 when `lh self+0x88 != 0`. Else arm
  `AI+0x54 = 0x28`, `AI+0x64 = -1`, clear `AI+0x48/0x44`, and return `0x8000` when
  `(lw AI+0x330 ^ 0x217) == 0`, else `0xC000` (the `movn` picks `0xC000` when the xor is
  nonzero).
- `fn @ 0x1D3468()` (ported as `ai_scan_1400_pick`): 0 when `lbu self+0x176 == 0` or
  `lw AI+0xA4 <= 0`. Else queue-scan (`fn @ 0x1CA168`) with callback `fn @ 0x1CAEF8` =
  `lw [entry+8]+0xC & 0x1400`; when the scan counts anything call `fn @ 0x1CB720` (result
  discarded) and return 1, else 0. (The callback is ported: `ai_scan_1400_test`, diff test
  `ai_scan_1400_test`.)
- `fn @ 0x1D34C0()` (ported as `ai_countdown_268`): 0 when `AI+0x268 == 0`. Else
  `n = lw AI+0x26C - 1` (always stored). When `n != -1`: the clear of `AI+0x268` rides a
  `bltzl`, so it runs exactly when `n < 0` (a nonnegative count keeps `AI+0x268`); return 1.
  When `n == -1`: call `0x1CD1A8`, clear `AI+0x268` either way (always-run delay slot), then
  return 0 if the call returned 0, else `AI.h6 = r` and return 1.
- `fn @ 0x1CD268()` (ported as `ai_scan_always_pick`): 0 when `AI+0x78 == 0` or
  `AI+0xA4 == 0`. Else scan with callback `fn @ 0x1CA2D0` (always 1) when
  `lw AI+0x298 < lbu(lw(self+0xC0)+0x30) - lh self+0x94` (signed), or `AI+0x18 >= 3` (that
  branch lands directly on the scan), or `lh self+0x88 == 2`; when the scan counts anything,
  `fn @ 0x1CB720` and set `AI+0x8C = -1` when the pick returns `>= 0`. Returns 1 whenever it
  gets past the two gates.

## Move-list collectors (ported batch 6)

- R5900 quirk used by all three: `mult` also writes `rd = LO` (the interpreter models it,
  `tools/diffharness/ee.cpp`). So `mult $rd, $rs, $rt` with a nonzero `rd` is a real multiply
  into `rd`, not dead code.
- Shared move-list walk (all three collectors): `self+0x58 = self+0xB8`, then the entry list
  at `lw(lw(AI+0x80)+0xC)`: stride 0x14, u16 id at +0, `0x8000` terminates. Id `0x8003`
  expands to `lbu(entry+0x12)` sub-entries at `lw(lw(self+0x58)+0x10C) + 0x14*lhu(entry+8)`
  (+8 is a sub-entry **index**, multiplied by the mult quirk); any other id is one sub-entry,
  the entry itself. Sub-entries are stride 0x14 with the move id at +8.
- `fn @ 0x1CD1F0()` (ported as `ai_self88_arm_2`): like `0x1CD1A8` (arm when `lh self+0x88 == 0`,
  same arms) but returns `0x8000` when `lw AI+0x330` is one of `0x217 / 0x31F / 0x412`, else
  `0xC000`.
- `fn @ 0x1C50B8()` (ported as `ai_state_id_in_set`): a pure predicate on the context state id
  `lhu(lw(self+0xC0)+0x14)` - returns 1 for exactly 75 ids and 0 for everything else (the
  original is a binary-search switch; the port keeps the sorted set and the diff test sweeps
  all 65536 ids). The set is 37 pairs `{b, b+1}` plus the lone `0xAA9F`, with
  `b in {0x3F0, 0x3F4, 0x103D, 0x1041, 0x1CB0, 0x1CB4, 0x295C, 0x2960, 0x38CF, 0x38D3,
  0x404E, 0x4052, 0x4C34, 0x4C38, 0x589D, 0x58A1, 0x63F7, 0x63FB, 0x7068, 0x706C, 0x7BA1,
  0x7BA5, 0x8790, 0x8794, 0x93E8, 0x93EC, 0xA031, 0xA035, 0xAA9D, 0xABA9, 0xABAD, 0xB7F0,
  0xB7F4, 0xC408, 0xC40C, 0xCFCD, 0xCFD1}`.
- `fn @ 0x1C9F58(rec, idx, extra)` (ported as `ai_move_flag_test`): `flags = lw rec+8 &
  0xFFFF0000`; when `flags & 0x1C0000 == 0` it gains `0xC0000`; return `(flags &
  lw(0x2B4F00 + 4*(idx + 6*extra))) != 0`. The table at `0x2B4F00` holds per-AI-level class
  masks (verified ROM: `0x1C0000, 0x1C0000, 0xC0000, 0x100000, 0, 0, 0x1C0000, 0x1C0000,
  0x180000, 0x100000, 0x100000, 0, 0x100000, ...`). The `extra` term rides the mult quirk
  (`mult a2, a0` with `a0 = 0x18` from a delay slot); the only caller passes 0.
- `fn @ 0x1CBA60()` (ported as `ai_collect_12c`): walk; keep sub-entries whose record has bit
  `0x100000` of `lw rec+0x28` (the original masks `0x7FF0FFFF` first, which keeps bit 20);
  store up to 4 sub-pointers at `AI+0x12C + 4*n`; `AI+0x128 = n`, returned.
- `fn @ 0x1CBB98()` (ported as `ai_collect_14c`): draws `fp = rand() & 0xFFF` first. Walk; a
  sub-entry is kept when, in order: not (`lw AI+0x294 != 0` and `lw rec+8 & 0x400000`); else
  if neither `lw rec+8 & 0x200000` nor `lw rec+4 & 0x80000`: reject unless `lw rec+8 &
  0x400000` and a fresh `rand() & 0xFFF < lh AI+0x34E` (signed); reject when `lw rec+4 &
  0x20000`; reject when `lbu rec+0x1D != 0`, `lh self+0x40 == 0` and `fp >= 0xD` (a zero byte
  still reaches the flag test); reject when `0x1C9F58(rec, lw AI+0x18, 0) == 0`. Store up to
  0x30 sub-pointers at `AI+0x14C + 4*n`; `AI+0x148 = n`, returned.
- `fn @ 0x1CBD98()` (ported as `ai_collect_220`): when `lw AI+0x214 != 0` clear it and return
  0 (nothing else written). Else clear `AI+0x24C` and walk, keeping sub-entries with
  `lbu sub+0x10 == 1` and `lbu sub+0x11 == lbu sub+0x12`; one with `lw rec+0x28` bit `0x100000`
  is dropped when `rand() & 0xFFF < lh AI+0x380` (signed). Store up to 10 sub-pointers at
  `AI+0x220 + 4*n`; when `lbu sub+0x11 < 0x3C` raise `AI+0x24C` to it (unsigned max);
  `AI+0x21C = n`, returned.

## Queue fill `fn @ 0x1C8FA8()` (ported batch 7 as `ai_queue_fill`)

Fills the action queue at `0x365CE0` from the move list; called from `0x1D0C70` and `0x1D0DD0`.
Globals: `AI = lw 0x356178`, `self = lw 0x35617C`, `core = lw 0x356180` (the AI core's fighter).

1. `self+0x58 = self+0xB8`; walk the move list at `lw(lw AI+0x80)+0xC` exactly like the
   collectors (`ai_move_list_walk`): plain entry -> the entry itself (count 1); `0x8003` ->
   sub-array `[self+0x58+0x10C] + lhu entry+8 * 0x14` with `lbu entry+0x12` sub-entries;
   `0x8000` ends the walk.
2. Per sub-entry `sub`, in order:
   - frame window: reject when `lh self+0x94 < lbu sub+0x10` or `lbu sub+0x11 < lh self+0x94`
     (signed halfword, unsigned bytes).
   - gate value `v = (lhu sub+8 + lh(self+0x40) * 0xC00 + 1) & 0xFFFF` (the character id
     scales the move id by 0xC00). The original is a binary-search switch over `v`; the
     classes (verified by a full 65536-value sweep against the interpreter, and independently
     by walking the switch tree):
     - default: pass, no RNG draw.
     - reject, no RNG draw: `v` in {0xFC, 0x3D61, 0x9D1B}.
     - pass when `rand() & 0xFFF < 0xCC` (1 draw): 60 values -
       0xE8-0xEA, 0xCDC-0xCDE, 0x18D2-0x18D4, 0x24DD-0x24DF, 0x2597, 0x2599, 0x259A,
       0x30EE-0x30F0, 0x3CE1-0x3CE3, 0x48D8-0x48DA, 0x54DD-0x54DF, 0x60D0-0x60D2,
       0x6CE9-0x6CEE, 0x84D8-0x84DA, 0x90E3-0x90E5, 0x9D07-0x9D09, 0xA8D7-0xA8D9,
       0xB4DB-0xB4DD, 0xC0F1-0xC0F3, 0xCCD8-0xCCDA, 0xCD72, 0xCD73, 0xCD75.
     - pass when `rand() & 0xFFF < 0x199` (1 draw): 0x306, 0xF8F, 0x1C04, 0x274C, 0x385F,
       0x3F34, 0x4B85, 0x5801, 0x6351, 0x6F91, 0x86E5, 0x934C, 0x9F80, 0xAB02, 0xB752,
       0xC34E, 0xCEE1.
     - pass when `(rand() & 0xA0) == 0` (1 draw): 0xF7, 0xF8, 0xF9, 0x18A, 0x9D0C, 0x9D19,
       0x9D1A, 0x9D28, 0xA8F7.
     - pass when `(rand() & 0x70) != 0` (1 draw): 0x310F.
     - pass when `lw AI+0x3C4 != 0` and then `rand() & 0xFFF < 0x400` (draw only when
       `AI+0x3C4` is set): 0x126, 0x138, 0xD3A, 0xD44, 0x1923, 0x193B, 0x251A, 0x252F,
       0x312F, 0x3147, 0x3D24, 0x3D38, 0x491E, 0x492D, 0x5531, 0x559E, 0x6119, 0x6129,
       0x6D4F, 0x6D6A, 0x7916, 0x7927, 0x8524, 0x8528, 0x914F, 0x9160, 0x9D44, 0x9D55,
       0xA914, 0xA91F, 0xB528, 0xB531, 0xC16A, 0xC17A, 0xCD2D, 0xCD40.
   - a passing gate runs the entry's requirement list `0x1A4460(sub, self, core)` (evaluator
     `0x1B5088`); failure rejects.
   - accepted sub-entry: when 180 are already accepted, return the count immediately (the
     181st writes nothing). Else `rec = 0x1A0250(lhu sub+8)`; store `rec` at `queue+4` even
     when the entry is then rejected below. When `lw rec+4 & 0x800000 == 0`: clear the fired
     halfword `queue+0`, store the sub pointer at `queue+8`, count++, `queue += 0xC`.
3. Return the count.

## Behaviour leaves `0x1D0C70` / `0x1CFEE0` (ported batch 8)

Both are called from the AI core with no arguments (globals as above).

- `fn @ 0x1D0C70()` (ported as `ai_fill_and_pick`): when `lhu AI+0x320 == 0x7402`,
  `lbu [self+0xC0]+0x30 == 0` and `0x1C50B8(self) == 0` (state id not in the set): arm
  `AI+0x54 = 0x28`, `AI+0x48 = AI+0x44 = 0`, `AI+0x64 = -1`, `AI+0xA8 = 0`, set
  `AI+0x80 = [self+0xC0]` (in the `0x1C8FA8` call's delay slot) and fill the queue;
  `AI+0xA4 = count`. Return 1 in every surviving case, 0 when the opening tests fail.
  - `count <= 0`: `AI+0x6 = 0`, return 1.
  - `(rand() & 0xFFF) < lh AI+0x39E` (signed): scan the queue with callback `0x1CAE88`
    (returns 0 always - the branch is dead in practice); when it counted anything:
    `AI+0x8C = -1`, `AI+0xDC = AI+0xD8 = 1`, `0x1CB720()`, return 1.
  - `(rand() & 0xFFF) >= lh AI+0x39C`: `AI+0x6 = 0`, return 1.
  - scan with callback `0x1CAE78` (passes when `lw [entry+8]+0xC & 0x400`); when it counted
    anything: `0x1CB720()`, return 1; else `AI+0x6 = 0`, return 1.
- `fn @ 0x1CFEE0()` (ported as `ai_button_arm`): returns `s1` (0/1) throughout.
  - When `lw AI+0x94 < 0`: `b = lbu [core+0xC0]+0x30`; `b != 0` and `(s32)(b - 30) >=
    lh core+0x94` -> return 0. Every other path (including the `b != 0` pass, whose `bnel`
    delay slot reloads `v0 = lw AI+0x9C` before the `beqz`) continues at the `AI+0x9C`
    test: `== 0` -> the `self+0x17F` block, else the `AI+0x90` test.
  - `AI+0x90` test: when `lw AI+0x90 == 0`: `v = 0x1CD1A8()`; `v == 0` -> return 0;
    else `AI+0x6 = v` (halfword), return 1. `AI+0x90 != 0` -> the `self+0x17F` block.
  - `self+0x17F` block: `lbu self+0x17F == 0`: return 0 when `lw AI+0x90 == 0`, else
    `AI+0x6 = lhu AI+0x8 & 0xF000` and return 1. Else `v = 0x1CD1F0()`; `v == 0` -> return
    0; one RNG draw passes when `(rng & 0xFFF) < lh AI+0x356` if `lw AI+0x320 & 0x01000000`
    else `< lh AI+0x3A4`; on pass `AI+0x6 = v` and return 1, on fail return 0.

## Req-list probe `fn @ 0x1CD0A8(id)` (ported batch 9)

- Stores `lw self+0xB8` into `self+0x58`, then walks the entry table at
  `lw (lw self+0xC0)+0xC` (stride 0x14, terminated by `lhu entry == 0x8000`).
- `lhu entry == 0x8003` (group): base = `lw (lw self+0x58)+0x10C + 0x14 * lhu entry+8`,
  count = `lbu entry+0x12`; any other id: the entry itself is one record (count 1).
  `count == 0` just skips that entry's probe and moves to the next one. Returns 1 when
  `0x1B4FC8(base + 0x14*i, id & 0xFFFF)` matches any record, else 0.

## Frame decide leaf `fn @ 0x1D0DD0()` (ported batch 9)

Globals `AI = *0x356178`, `self = *0x35617C`, `core = *0x356180`. Returns 0/1 in `v0`.

- Opening: `lbu self+0x261 != 0`, or `lw AI+0x320 & 0x404 == 0`, or `0x1C50B8(self) != 0`
  -> `AI+0x318 = 0`, return 0 (the `sw AI+0x40 = 0` at `0x1D0E24` is unreachable).
- `lw AI+0x310 < 0` -> `AI+0x314 = 0`, else `AI+0x314 += 1`.
- `0x1CD0A8(0x51)` true: `AI+0x40 = 1`; `v = lw AI+0x98 - 1` stored back **always** (the
  `bgez`'s plain delay slot runs on both paths): `v >= 0` -> `AI+6 = 0`, return 1;
  `v < 0` -> one draw: `AI+6 = 0x10`, `AI+0x98 = lh AI+0x334 + 2*(draw & 3)`
  (sign-extended), return 1.
- Else `AI+0xA8 = 0`, `AI+0x80 = lw self+0xC0`, fill the queue (`0x1C8FA8`),
  `AI+0xA4 = count` **always** (the `bgtz`'s delay slot). `count <= 0`: `AI+6 = 0`,
  return 1. `c = lw AI+0x318 + 1`; `AI+0x40 = 1`, `AI+0x54 = 0x28`, `AI+0x64 = -1`,
  `AI+0xC4 = 0x10`, `AI+0x48 = AI+0x44 = 0`, `AI+0x318 = c` **always** (the `bnez`'s
  delay slot); `c >= 0xB4` -> tail with code `0x3F`.
- Gate ladder (`0x1D0F0C`). First block: with `lw AI+0x32C & 0x200000` set and
  `lbu [core+0xC0]+0x30 == 0` the original jumps straight to the `core+0x94` test; else
  `g = lw AI+0x330` must be `0x607` and `lw AI+0x328 & 0x10000` must be 0 to reach it. The
  test `lh core+0x94 < lbu [core+0xC0]+0x31` -> `AI+6 = 0`, return 1; any failed test
  continues at the second block.
- Second block: `lw AI+0x32C & 0x100000 != 0` -> tail with the initial code `0x80`.
- `b = lbu [core+0xC0]+0x30 == 0` path: `lw AI+0x18 >= 3` -> `AI+0x40 = 0`, draw `r`:
  tail `r > 0x198 ? 3 : 7`. `lhu AI+4 & 1 != lw AI+0` -> tail 0. `lw AI+0x8C >= 0` ->
  `AI+0x40 = 0`, draw: tail `r > 0x198 ? 3 : 7`. Else `AI+0x40 = 0`, draw `& 0x3F`:
  nonzero -> draw again: tail `r > 0x198 ? 3 : 7`; zero and `lw AI+0x18 < 2` ->
  `AI+0x40 = 0`, tail `0x38`; else draw: tail `r > 0x198 ? 3 : 7`.
- `b != 0` path: `lw AI+0x298 < 0xC` and **not** `lbu [core+0xC0]+0x31 < lh core+0x94` ->
  the `0x10F` test below; every other case (incl. `lw AI+0x298 >= 0xC`) continues at the
  `lw AI+0x18` test: `lw AI+0x18 >= 2` -> tail 0; else `AI+0x40 = 0`, tail
  `lw AI+0x32C & 2 ? 0x38 : 0x28`.
- `0x10F` test (`v1 = lw AI+0x330` or `0x10F`): `v1 != 0x10F` and `lw AI+0x328 & 0x10000
  == 0`: `x = lw AI+0x1C`, `AI+0x40 = 0`; `x >= 3` -> tail 1; `x < 2` or `lw AI+0x2C <
  0xB` -> draw `r = rand & 0xF`, tail `r == 0 ? 0 : 3`; else tail 1.
  Then (`v1 == 0x10F` or bit set): `lhu AI+4 & 1 != lw AI+0` -> tail 0; `AI+0x40 = 0`,
  draw: `& 2` set and `lw AI+0x18 < 2` -> tail `0x38`; `lbu [core+0xC0]+0x1D == 0` and
  `lh self+0x82 < 0x4001` and `lw AI+0x32C & 0x200000 == 0` -> tail 4; else draw: tail
  `& 0x3F ? 2 : 4`.
- Tail (`0x1D11BC..0x1D1344`), code `s0`: `s0 == 0x80` -> `AI+6 = 0`, return 0;
  `s0 & 0x3F == 0` -> `AI+6 = 0`, return 1. Else loop: `idx = 0x20E038(6)` (see
  `sdk::rand_pick`), `mask = lw 0x30C3B0 + 8*idx` (the table holds `1 << idx` for idx
  0..5); retry while `(s0 & mask) == 0`. Then jump through `0x30C3E0[mask-1]`:
  - mask 1: `AI+6 = 0x1000`, return 1.
  - mask 2: `lh AI+0x418 != 0` and `lh AI+0x41C != lh AI+0x41E` -> `AI+6 = (lh AI+0x41E <
    lh AI+0x41C) ? 0x80 : 0x4080`; else `AI+6 = (lhu AI+4 & 7) != 0 ? 0x80 : 0x4080`;
    return 1.
  - mask 4: `AI+6 = 0x8000`, return 1.
  - mask 8: scan the queue with callback `0x1CA2F8`; mask 0x10: `0x1CA478`; mask 0x20:
    `0x1CA8F8`; any other mask jumps straight to the post-scan tail.
  - Post-scan (`0x1D12F0`): `lw AI+0xA8 > 0` -> `0x1CB720()`; `< 0` -> return 1, else
    `AI+0x310 = 0x32`, return 1. Else `lw AI+0x318 < 0xB4` -> `AI+6 = 0`, return 1;
    `(lhu AI+4 >> 1) & 7 != 0` -> `AI+6 = 0`, return 1; else `AI+6 = 0x1000`, return 1.
- Scan callbacks (`e` = queue entry, `P = lw e+4`, `S = lw e+8`). The scan (`0x1CA168`)
  calls the callback only for entries with `lhu e == 0`, writes `1` to the entry on a
  nonzero result and adds the number of hits to `lw AI+0xA8`. The callback result is the
  truthiness of the returned `v0`.
  - `0x1CA2F8`: `w = lw P+4`. `lbu P+0x1D != 0` and `w & 0x80000` and `lw P+8 & 0x200000
    == 0` -> 0; `lhu S == 0x8001` -> 1; `lbu P+0x30 == 0` -> 0; `lw P+8 & 0x400000` -> 1;
    `w & 0x20000` -> 1; else the `0x1C9F58(P, lw AI+0x18, 0)` call reduces to
    `((lw P+8 & 0xFFFF) | 0xC0000) & lw(0x2B4F00 + 4 * lw AI+0x18) != 0` -> 1; else
    `w & 0x10000`.
  - `0x1CA478`: `w = lw P+8`; 1 when `(w & 0xFFFF) == 0x10F` or `w & 0x10000`, else 0.
  - `0x1CA8F8`: `lhu S == 0x8001` -> 1; else `w = lw P+4`: 0 when `w & 0x80000 == 0` or
    `lw P+8 & 0x600000`; else `w & 0x20000 == 0`.

## Second queue fill `fn @ 0x1C7130()` and leaf `fn @ 0x1CBF50()` (ported batch 10)

`fn @ 0x1CBF50()` is the AI core's collect-and-fill leaf (only caller `0x1C3E60`), and its fill step
is `fn @ 0x1C7130()` (only caller `0x1CBF50`). Ported as `ai_collect_and_fill` / `ai_queue_fill_2`.

### `fn @ 0x1CA218(cb)` - queue cancel walk (ported as `ai_queue_cancel`)

Walk the first `lw AI+0xA4` queue entries (the count is re-read every round), skipping entries
whose fired halfword is negative. For the others call `cb(entry)`; on a nonzero result write -1 to
the halfword and count the entries whose old value was > 0. Subtract the count from `lw AI+0xA8`
and return it. The original calls the code pointer stored at `AI+0xB4`; the game's own callback is
`fn @ 0x1CA2D0` (a two-instruction leaf returning 1; ported: `leaf_one`, diff test `leaf_one`).

### `fn @ 0x1C7130()` - second queue fill (ported as `ai_queue_fill_2`)

Draw `r = rand() & 7` first: while `r` is nonzero, the first accepted sub-entry whose record equals
`lw AI+0x88` is skipped once and `r` clears. Then walk the entry table at `lw(lw AI+0x80)+0xC`
like `ai_queue_fill` - same frame window (`lh self+0x94` within `lbu sub+0x10..0x11`), same gate
classes (the gate value `(lhu sub+8 + lh(self+0x40)*0xC00 + 1) & 0xFFFF` runs the same switch
trees; all four copies in this function were walked and match the `ai_move_gate` table), same
requirement list `0x1A4460(sub, self, core)` - and store accepted sub-entries at the queue:
`queue+4 = moveset_record(lhu sub+8)` lands always, and the entry is kept unless
`lw rec+4 & 0x00800000` drops it (the original's `lui $v1, 0x80` is bit 23, not bit 31);
a keep clears the fired halfword, stores `queue+8 = sub` and
advances by 0xC. 180 kept entries abort the walk (in the first table the chained list is then
skipped).

Chained list: when the table's `0x8000` terminator itself passes the frame window at its
`+0x10..+0x11` and `moveset_record(lhu term+8)` differs from `lw self+0xC0`, the record's own list
at `lw rec+0xC` is scanned next, with `lbu sub+0x10 < 2` replacing the frame-window rule (gate and
requirement rules unchanged). Before that scan, when the terminator's move id has bit `0x8000`,
`self+0xB8` and `self+0x58` point at `lw self+0x54`; otherwise only `self+0x58` is set back to the
old `self+0xB8` (saved at `[sp+4]` on entry to the swap). Exit restores `self+0xB8` from that save.

At exit, when `lw AI+0xB4 != 0`: store the count into `AI+0xA4` and subtract
`0x1CA218(lw AI+0xB4)`'s return; return the count.

### `fn @ 0x1CBF50()` - collect-and-fill leaf (ported as `ai_collect_and_fill`)

Clear `AI+0xA8` and `AI+0xA4`. When `lw AI+0x14 == 0` skip straight to the fill. Otherwise arm
`AI+0x80 = lw self+0xC0`, `AI+0x70 = lh self+0x94` and zero `AI+0x258/0x26C/0x268`, then run one
collector:

- `lw AI+0x124 > 0` -> `0x1CBA60` (`ai_collect_12c`); a result <= 0 clears `AI+0x124/0x128`.
- else `lw AI+0x144 > 0` -> `0x1CBB98` (`ai_collect_14c`); a result <= 0 clears `AI+0x144/0x148`.
- else `lw AI+0x78 != 0` -> no collector runs.
- else `lbu [self+0xC0]+0x30 == 0` -> clear `AI+0xF8/0x21C/0x148/0x128/0x218/0x144/0x124`;
  else `0x1CBD98` (`ai_collect_220`): a result > 0 raises `AI+0x218` by 1, a result <= 0 clears
  `AI+0x218/0x21C`.

A positive collector result sets the return to 1 and `AI+6 = lhu AI+8 & 0xF000`. Then
`AI+0x70 = lh self+0x94` (the fill call's delay slot) and `AI+0xA4 =` the `0x1C7130()` return. If
`lw AI+0x34 < 0xDD` return the leaf result. Otherwise scan the queue with the always-1 callback
`0x1CA2D0`; a count of 0 returns the leaf result; `lw AI+0x430` in {3, 4} with `lw AI+0x18 > 0`
returns the leaf result; anything else runs `0x1CB720` (`ai_queue_pick`) and returns 1.

## Behaviour leaf `fn @ 0x1D0028()` (ported batch 11)

The core's behaviour code `0x11` leaf (globals AI/self/core). Returns 0 when `lw AI+0x74 != 0`.

Head (`0x1D0040`-`0x1D00F0`): with `lbu [lw core+0xC0]+0x1D != 0` and `lw AI+0x1C < 2`, draw a
rand and require `rand & 0xFFF < lh AI+0x382`. Passing it: when `lh self+0x82 < 0x4000` the
`beqz` at `0x1D00A0` always loads `v1 = 0x6000` (plain delay slot), and `lw AI+0x2C < -10`
stores `AI+6 = 0x6000` and returns 1. Otherwise (either `lh self+0x82 >= 0x4000` or
`lw AI+0x2C >= -10`) compute `(lbu [lw core+0xC0]+0x1E) - lh core+0x94` (32-bit sub, signed
compare): `< 0x15` falls to the tail; else `lh self+0x82 < 0x4001` falls to the tail; else
`AI+6 = 0x2000` and return 1. The head also falls to the tail when the context byte is 0,
`lw AI+0x1C >= 2`, or the rand gate fails.

Tail (`0x1D00FC`), with `s = lh self+0x82`: when `s >= 0x6001` and `lw AI+0x1C < 2`:

- `lbu core+0x261 != 0`: `AI+6 = 0` (the `b`'s delay slot), return 1.
- `lw AI+0x294 != 0`: `AI+6 = ((lhu AI+4 & 1) == lw AI+0) ? 0x4040 : 0x4020`, return 1.
- else draw a rand; `rand & 0xFFF < lh AI+0x380` failing stores `AI+0x8C = -2` and returns 0;
  passing stores `AI+6 = 0x2000` when `lh self+0x40 != 7`, else `0x2000`/`0x8000` by
  `lh self+0x82 < 0x4000`, and returns 1.

Every other tail path (`s < 0x6001`, or `s >= 0x6001` with `lw AI+0x1C >= 2`) runs the chain at
`0x1D01C8`: return 0 when `lh self+0x82 < 0x1001`, when a full rand `< lh self+0x82` (signed)
fails, or when `rand & 0xFFF < lh AI+0x380` passes. Otherwise `0x1C3458(8)`
(`ai_set_timer_44`), then:

- `lh self+0x40 == 7`: `AI+6 = (lh self+0x82 < 0x4000) ? 0x2000 : 0x8000`, return 1. The store
  at `0x1D0248` is `sh a0, 6(v1)` with `v1` reloaded from the global in the branch's delay
  slot at `0x1D0240`.
- `lw AI+0x29C != 0` and `rand & 7 == 0`: `AI+6 = 0x1CD1A8()` (`ai_self88_arm`), return 1.
- `lw AI+0x1C >= 3`: `AI+6 = 0x2000`, return 1.
- else a final rand: `AI+6 = (rand & 1) ? 0x8000 : 0x2000`, return 1.

## Behaviour leaf `fn @ 0x1D35C0()` (ported batch 11)

The core's behaviour code `0x16` leaf. Returns 0 when `lw AI+0xC4 >= 0` or
`lw AI+0xAC == 0`. Else it draws one rand (compared `rand & 0xFFF < lh AI+0x374`) and calls
`0x1C2D58`, whose only instruction pair makes it return -1 (its sole caller is this leaf).
The result mapping then always takes the -1 arm (`0x1D363C` falls through) to the `s0 = 0`
exit: the `-2` arm (`0x1D369C`), the `-3` arm that reaches the `lw AI+0xA8 > 0` queue pick
`0x1CB720` (`0x1D364C`), and the store block reached by `v1 >= 0` or other negatives
(`0x1D3670`: `AI+6 = v1`, with `0x1C3458(0x10)` when `v1` is `0x2000`/`0x8000`) are dead
code. Observable effect: the rand draw and a 0 return.

## Behaviour leaf `fn @ 0x1D2CC8()` (ported batch 11)

The core's behaviour code `0x15` leaf, the queued-special fire. Reads `lw AI+0x258` as an
armed flag: `< 1` returns 0 without touching anything. The entry at `lw AI+0x25C` uses the
queue sub-entry layout: frame window `lbu entry+0x10 <= lh self+0x94 <= lbu entry+0x11`
(fail: clear `AI+0x258`, return 0); the gate halfword
`(lhu entry+8 + lh self+0x40 * 0xC00 + 1) & 0xFFFF` runs the **same gate table as the queue
fills** (`ai_move_gate`: walked value-by-value with a simulator of the switch tree, all
65536 values agree with the `0x1C8FA8` table); then the requirement list at `lw entry+4`
through `0x1A4460`. Gate and requirements both passing leads to:

- `lh self+0x82 >= 0x2000` → clear `AI+0x258`, return 0;
- the move record of `lhu (lw AI+0x25C)+8`: `lbu rec+0x30` must be 0 or `<= lw AI+0x298`,
  else clear `AI+0x258`, return 0;
- `lh self+0x94 < lw AI+0x264` → return 1 **without firing and without clearing** `AI+0x258`;
- else fire: `0x1C4548(lhu e+0, lhu e+2, lw AI+0x260)` then `0x1CB5B0(lw AI+0x260, 1)`,
  clear `AI+0x258`, return 1.

## State-id predicates `fn @ 0x1C54B8 / 0x1C5538 / 0x1C5588 / 0x1C55F0` (ported batch 12)

All four test the context state id `x = lhu(lw <core or self>+0xC0 + 0x14)` (the fighter's
current context header + 0x14). `0x1C54B8` (core) returns 1 for
`x = {0xCF3F} u [0xCF41,0xCF53] u {0xCF75} u [0xCF77,0xCF89]`. `0x1C5538` (self) is a ROM
jump table at `0x30BFC0`: 1 iff `(u32)(x - 0xCF3F) < 0x47` and the index is in
`{0,6,11,16,54,60,65,70}`. `0x1C5588` (core) first requires `lhu core+0x94 in [8,16]`, then
its table at `0x30C0E0` returns 1 iff `(u32)(x - 0xCF41) < 0x49` and the index is in
`[0,3]u[5,8]u[10,13]u[15,18]u[0x36,0x39]u[0x3B,0x3E]u[0x40,0x43]u[0x45,0x48]`.
`0x1C55F0` draws a rand: if `rand & 0xFFF < s16(AI+0x34A)/2` (the shift sequence truncates
toward zero) it maps `(u32)(x - 0xCF41)` through the table at `0x30C210` - set A redraws and
returns 10 or 2 (`rand & 0xFFF < 0x400`), set B redraws and returns 5 or 1, everything else
(including out of range) returns 0; if the first draw fails, a second draw `>= 0x28` returns
0 else bit 0 of the global `0x35601C` picks 1 or 2. Set A is
`{0,2,5,7,0xA,0xC,0xF,0x10,0x36,0x38,0x3B,0x3D,0x40,0x42,0x45,0x46}`, set B is
`{1,3,6,8,0xB,0xD,0x11,0x12,0x37,0x39,0x3C,0x3E,0x41,0x43,0x47,0x48}`.

## Candidate collector `fn @ 0x1C56E0(out)` (ported batch 12)

Everything is `self` (`0x35617C`) based. First `lw self+0x58 = lw self+0xB8`; the walk starts
at `lw(lw self+0xC0 + 0xC)`. Each 0x14-byte entry's head halfword: `0x8000` ends the walk and
returns the count; `0x8003` is a group of `lbu entry+0x12` records starting at
`lw(lw self+0x58 + 0x10C) + lhu(entry+8) * 0x14` (stride 0x14); any other head is one record
at the entry itself. A record is accepted when the move gate passes (the gate value is the
usual `(lhu sub+8 + lh(self+0x40) * 0xC00 + 1) & 0xFFFF`) **and** `req_list_all(sub, self,
core)` returns nonzero; its address is then stored to `out` (one word each) and the walk
stops once 6 are stored (returns 6). The binary-search gate tree (0x1C578C..0x1C5DE8) is the
**same table** as the queue fills' (0x1C8FA8): walking all 65536 values through the original
instructions found the same classes and values, default accept, kNever = {0xFC, 0x3D61,
0x9D1B}. Reading trap: the tree's merge at 0x1C5DE8 tests `$a3` (register 7), which the
delay slot at 0x1C5790 sets to 1 - the default path *accepts*; a scratch simulator that
misreads that register turns the whole default class into reject.

## Candidate pick `fn @ 0x1C5E68()` (ported batch 12)

Uses the collector above; `buf` is 6 words of the original's stack. Order of operations:
return the AI address when `lw AI+0xF4 < 0`; return 0 when `!(lw AI+0xF4 < s16(AI+0x346) - 1)`
or when a rand draw fails `(rand & 0xFFF) < s16(AI+0x34C)`. Collect candidates: with none,
`AI+0x11C = -1`, `AI+0x120 = 0`, `AI+0xF4 = -1` and return the AI address. Otherwise
`AI+0xF4++`, read `lw self+0xC0`, draw again, and with `g = lw 0x3569D8` (a second LCG,
replaced by `g * 5 + 3`) pick `buf[((rand + g) & 0x7FFF) * count >> 15]` - the product is
computed with `mult` (which also writes LO into rd) and cannot exceed 0x7FFF * 6, so the
`prod >= 0 ? prod : prod + 0x7FFF` bias is dead code but transcribed. Then `AI+0x100 =
lw self+0xC0`, `AI+0x11C = lbu(ptr+0x10) + 1`, `AI+0x120 = ptr`, and that `lbu(ptr+0x10) + 1`
is the return value.

## Move select `fn @ 0x1C47E0()` (ported batch 12)

Walks the same sub-entry list as the collector (self+0x58/0xB8/0xC0 chain, 0x8000 end,
0x8003 groups). A record is kept when the frame window `lbu(sub+0x10) <= s16(self+0x94) <=
lbu(sub+0x11)` holds (bytes compared unsigned, frame signed), the move gate passes - again
the **same table** as the queue fills, verified by walking all 65536 values of this copy
(0x1C48B0..0x1C4F0C) - and `req_list_has` finds 0x5C, 0x5A, 0x5B or 0x5D (short-circuit in
that order). Up to 16 pointers go to a stack buffer; the walk stops at 16. With none,
returns 0. Else `sdk::rand_pick(count)` selects one and its requirements decide the return:
0x5C -> 3, 0x5A -> 1, 0x5B -> 2; else with `head = lhu(sel)`: 0x5D absent -> head; head <
0x8005 -> `lhu(sel+2) & 0xF`; else `ai_install_direction(lw(lw self+0x58 + 0x12C) + head *
8 - 0x40028)` and return 0x8005.

## Move request `fn @ 0x1C5F68()` (ported batch 12)

The queued-move behaviour the core calls first. With `s16(self+0x14C) == 0` and both
`0x1C54B8`/`0x1C5538` false: clear AI+0x11C/0x120/0x100/0xF4, return 0. Otherwise AI+0x54 =
0x28, AI+0x48 = AI+0x44 = 0, AI+0x64 = -1; `changed` = lw self+0xC0 != lw AI+0x100.

- `s16(self+0x14C) > 0`: run the candidate pick (0x1C5E68) when changed; then if
  `s16(self+0x94) == lw AI+0x11C` fire `ai_fire_action(lhu(ptr), lhu(ptr+2),
  moveset_record_alt(self, 0))` for ptr = lw AI+0x120, else clear AI+6. Return 1.
- `s16(self+0x14C) <= 0` with `0x1C54B8` true: `0x1C5588` false clears AI+6; else
  `0x1C55F0`'s code fires as (0, code) when nonzero (0 clears AI+6). Return 1.
- `0x1C54B8` false but `0x1C5538` true: draw rand; let `x = s16(AI+0x34A) + 0x28` and `y = x
  if x > -1 else x + 0x1000 - 1`; return 1 unless `(rand & 0xFFF) < x - ((y >> 12) << 12)`
  (the original's round-toward-zero remainder sequence). Then bit 0 of global 0x35601C set
  returns 1; else draw again and `m = rand - ((t >> 2) << 2)` with `t = rand if rand > -1
  else rand + 3` (so m = rand % 4): fire (0, 5) for m 1, (0, 1) for m 0, (0, 2) for m 2,
  (0, 6) for m 3; any other m returns 1 without firing.
- Both predicates false (only reachable with `s16(self+0x14C) < 0`): not changed clears AI+6;
  else AI+0xF4--, AI+0x100 = lw self+0xC0 (read before the draw, written in its delay slot),
  return 1 unless `(rand & 0xFFF) < s16(AI+0x34A)`, then the move select (0x1C47E0) decides:
  0x8005 returns 1 (it installed a sequence), 0 clears AI+6, else fire (0, code).

Reading trap: the equality test in the first branch is `bnel` - a likely branch - so the
`sh AI+6, 0` in its delay slot runs only on the not-equal path.

## Direction and context helpers (0x1D1F08 subtree, batch 13)

- `0x1C53C8()`: 1 iff the context state id `lhu(lw core+0xC0 + 0x14)` is 0xB4 or 0xB7.
- `0x1C5470()`: 1 iff that state id is one of {0xA95F, 0xA95B, 0xA95E, 0x9DD6, 0x9DD4}.
- `0x1D0DA0()`: 1 when `u16 AI+0x328` is neither 0 nor 0x607; else 1 iff `lw AI+0x2A0 > 0`.
- `0x1D3528()`: 0 while a demo plays (`0x25C028`) or the global `lw 0x2A8BF8` is 7 or 8;
  else the count of the 20 words at AI+0x2C0 equal to `lw core+0xC0`, but only when
  `lbu(lw core+0xC0 + 0x30) != 0` (else 0).
- `0x1D2AE0(param)`: with `param == -1` it decides a side flag: when `lw AI+0x40C != 0`
  **or** `lw AI+0x410 != 0` the flag is `!(s16(AI+0x41C) < s16(AI+0x41E))`; when both are 0
  it is 0 when `u32(u16(core+0x80) - 0x101) < 0x7EFF`, else 1 when
  `((u16(core+0x80) + 0x7FFF) & 0xFFFF) < 0x7EFE`, else bit 4 of a rand draw. The flag is
  flipped when `lw core+0xDA8 < lw self+0xDA8`. Any other param is the flag as-is (callers
  pass 0 or 1; larger values land inside the table and crash, so they never occur). Then it
  installs the direction sequence at `0x30C520 + 8 * flag` (two headers, limit 9, entry
  bases 0x30C7D0 / 0x30C7F8), sets AI+0x64 = -1, AI+0x54 = 0x28, AI+0x48 = AI+0x44 = 0 and
  returns -1 (the v0 left by the AI+0x64 store).

Reading trap: the face-distance path of `0x1D2AE0` runs only when **both** AI+0x40C and
AI+0x410 are zero - the `bnez` on 0x40C and the `beqz` on 0x410 merge into the shared
0x41C/0x41E comparison block.

## Queue behaviour `fn @ 0x1CAFC0()` (ported batch 14)

Gate: `sdk::fptoui_sat` (the SDK 0x29F110 with its decomposer 0x29E780, ported as
`core/sdk/cvt.*`) of the f32 global 0x357858; a result > 0xB86 returns 0. The conversion
reads the bits as plain IEEE-754: zero/subnormal/NaN/negative -> 0, +Inf or unbiased
exponent >= 32 -> 0xFFFFFFFF, else the truncated value. The decomposer `0x29E780(x, out)`
writes a 16-byte record: out+4 = sign; kind at out+0 and in v0 — 2 zero/subnormal,
4 +Inf, 1 NaN with out+0 = 1 for a quiet NaN (mantissa bit 20) else 0, 3 normal with
out+8 = exp - 127 and out+0xC = (mant << 7) | 0x40000000. Ported: `sdk::float_decompose`.

Queue entries (12 bytes at 0x365CE0) carry `lw entry+4` = sub-entry (word +4 flags, byte
+0x30) and `lw entry+8` = action halfword pointer; halfword 0x8002 is the direction
action. The three scan callbacks: 0x1CAC98 = not-direction and low halfword of
`lw sub+4` == 0x1052; 0x1CACC8 = bit 0 of `lw sub+4` set and `lbu sub+0x30` == 0;
0x1CAD48 = direction (0x8002).

With `lw AI+0x2AC != 0`: count = scan(0x1CACC8) unless the state `lw AI+0x330` is 0x217
or `lw AI+0x3C4` == 0; return count when `lw AI+0x1C < 3`, else count + scan(0x1CAD48).
Else with `lw AI+0x29C == 0` the tail decides; else by state `lw AI+0x330` (context =
`lw core+0xC0`):

- 0x31F: `rand_pick(0x3FFF) == 0` stages the guard and returns -1; else scan(0x1CAC98)
  then the tail. Guard: AI+0x268 = 1; d = `lbu(context+0x30) - s16(core+0x94)`;
  AI+0x26C = 0 (d <= 0), rand_pick(4) (0 < d <= 4), rand_pick(d-4)+4 (d > 4).
- 0x10F: `lw AI+0x1C >= 3` scans 0x1CAD48 then the tail; else stage the guard, then
  return -1; with a demo playing, 0x1C5470 true and `(rand & 7) == 0` also clears
  AI+0x26C.
- 0x217: scan(0x1CAC98) then the tail.
- 0x412: `lhu self+0xC8` in {0x2821, 0x3029} -> scan(0x1CACC8) then the tail; else
  scan(0x1CAC98), then if `(rand & 0xFFF) % 50 == 0` or
  `rand % 2 + 5 - lw AI+0x3C4 < 0x1D3528()`: v = `lw AI+0x3C4`, and when v != 0 add
  scan(0x1CACC8); v = `lw AI+0x1C`; otherwise v = `lw AI+0x1C`. v >= 3 adds
  scan(0x1CAD48); the tail decides.
- 0x706: scan(0x1CACC8); `lw AI+0x1C >= 3` adds scan(0x1CAD48); the tail decides.
- anything else: the tail.

Tail: with `lw AI+0x2C >= -70` the count stands; else `lw AI+0x1C < 3` replaces it with a
fresh scan(0x1CAD48).

Reading trap: the R5900 `mult rd,rs,rt` form also writes rd = low product (as in
0x20E038); the inline rand_pick sequences here rely on it, so they are exactly
`sdk::rand_pick`.

## Queue entry test chain `fn @ 0x1CAAA8` (ported batch 15)

Sub-entry flags word `lw sub+4` bits: 23 (0x00800000) rejects the entry (the `lui 0x80`
form is bit 23, not bit 31 - verify masks against an interpreter trace); bit 27
(0x08000000) licenses `lbu sub+0x1D != 0`; bit 17 (0x00020000) rejects. Bit 22 of
`lw sub+8` (0x00400000) rejects. `lbu sub+0x30` must be nonzero and < `lw AI+0x298`.

Requirement nodes (0x1A43A0): the first node is `lw sub+0x18` itself (the entry branch
skips the +0xC, which only advances), then +0xC steps. Node +0 points at (id, param)
pairs terminated by id 0x107, each evaluated by 0x1B5088 in order while the running
result holds; an empty chain passes. The walk returns the first passing node; its
s16 +4 must be > 0. Flag hit (0x1C9F58): mask = `lw sub+8 & 0xFFFF0000`, or-ed with
0xC0000 when bits 18..20 are clear; 1 iff mask meets `lw(0x2B4F00 + 4 * idx + 0x18 *
sel)`. 0x1D1EE8 is the plain queue scan (0x1CA168) with the 0x1CAAA8 callback.

## Queue-side behaviour `fn @ 0x1D1F08()` (ported batch 15)

Reads the globals AI = `lw 0x356178`, self = `lw 0x35617C`, core = `lw 0x356180`. Gates,
in order of execution:

1. Demo (`0x25C028`): return 0 when `lh AI+0x428 >= 0x1C71` and `lw AI+0x42C == 0`, or
   when `lh core+0x14C != 0`.
2. `lhu self+0x2E4 < 0x5A` and `0x1B3F80(self) == 0` → return 0.
3. `0x1C53C8(core)` runs (return 0 on 0) unless `lw AI+0x29C != 0` with `lw AI+0x2B0 >= 0`
   and `lw AI+0x1C < 4` (the `beqz 0x29C` jumps *to* the call).
4. During a demo, `0x1C5470(core) != 0` → return 0.
5. With `lw AI+0xDC == 0` a draw `rand & 0xFFF < lh AI+0x360` must hold; else the tail.
6. `lw AI+0x298` must be in [2, 0x1E); else the tail. Then `0x1D1EE8 > 0` and
   `0x1CB720 >= 0` → return 1; else the tail.

Tail (`0x1D2034`): unless `lw AI+0x74 == 0` with the `0x1D0DA0` gate holding, and
(`lw AI+0xE8 != 0` or a draw `rand & 0xFFF < lh AI+0x364`) making `lh core+0x82 < 0x5000`
or `0x1C5088()` hold — the `0x1C5088()` gate decides between the queue path and the rand
path. Queue path: `s0 = 0x1CAFC0()`; return 1 when `s0 > 0` and `0x1CB720 >= 0`, or when
`s0 != 0` and `lw AI+0x3C4 < 3`; else `sh AI+6 = 0x1CD1A8()` and return 1. Rand path:
a draw `rand & 0xFFF < lh AI+0x35E`, `lw AI+0x298` in {9,10,11}, `lh self+0x82 < 0x4000`
and bit 22 of `lw AI+0x320` clear (`lui 0x40` is bit 22); else 0. Then `lw AI+0x1C < 2`
→ 1; else `0x1D2AE0(-1)`, `lw AI+0x8C -= 10` and return 1 (the branch skips the `v0 = 0`
delay slot, so v0 keeps the 1 loaded before the decrement).

`0x1B3F80(self)` (scripted/self check): 1 when the mode getter `0x197A28` (`lw 0x357D44`)
is 0x13, the game flow `0x1BB590` (`lw 0x357830`) is 0x15, `lw 0x3577F8 == self`, or
`lw(blk + 0x68) == self` with blk = `lw 0x2A9420` unless `lbu(blk + 0x19D)` is set, then
`lw 0x2A9424`. The loop over `0x3577F8` checks only index 0: `a0` starts at 0 and the
`blez` after `a0 += 1` exits the loop.

`0x1C5088()` takes no argument: self comes from `lw 0x35617C`; with
x = `lhu(lw self+0xC0 + 0x14)` it returns 0 when x > 0xAA9F, else `x > 0xAA9C` — so 1
only for x in {0xAA9D, 0xAA9E}.

## Action-list select `fn @ 0x1CE380()` (ported batch 15c)

Return 0 when `lw AI+0x124 <= 0`, or the two demo gates of `0x1D1F08` hold (`lh AI+0x428 >=
0x1C71 && lw AI+0x42C == 0`, or `lh core+0x14C != 0`), or `lhu self+0x2E4 < 0x5A` with
`0x1B3F80(self) == 0`. Then collect over `i < lw AI+0x128` with `entry = lw(AI+0x12C + 4i)`:
skip unless `lbu entry+0x10 <= lh self+0x94 <= lbu entry+0x11`; with
`id = (lhu entry+8 + lh self+0x40 * 0xC00 + 1) & 0xFFFF` a binary-search switch over the id
decides (the same classes as the `0x1C8FA8` gate: default check; never for 0xFC/0x3D61;
`(rand & 0xFFF) < 0xCC`, `< 0x199`, `(rand & 0xA0) == 0`, `(rand & 0x70) != 0`, and
`lw AI+0x3C4 != 0 && (rand & 0xFFF) < 0x400` on the listed ids — each class draws the LCG
exactly at its switch leaf). A yes runs the requirement list `0x1A4460(entry, self, core)`
and collects the entry into a stack list (`sp + 4 * count`).

After the loop (`0x1CEB0C`): an empty list jumps past the `lh self+0x82` test to the reset
(`AI+0x124 = AI+0x128 = 0`, `AI+0x13C = 1`) and returns 0; a non-empty list with
`lh self+0x82 >= 0x2000` does the same. Otherwise one draw: unless `(r & 0xFFF) < lh
AI+0x36A`, `sh AI+6 = lhu AI+8 & 0xF000` and return 1 (the `bnez` delay slot `0x1CEB58`
loads v0 = 1 before the fall-through). A second draw picks `idx = rand_pick(count)` (the
pass branch lands on a fresh `0x2A2538` call, so the pick is exactly `0x20E038`).

With `rec = 0x1A0250(self, lhu entry+8)` and `lbu rec+0x30 != 0`: when `lh AI+0x368 <
lw AI+0x124 + 1` reset and return 0; else `lw AI+0x124` gains 1 (the `sw` at `0x1CEBE4` is
a delay slot and survives into the fire path) and when `lw AI+0x298 < lbu rec+0x30` reset
and return 0. Else fire `0x1C4548(lhu entry+0, lhu entry+2, rec)`, then
`0x1CB5B0(0x1A0250(self, lhu entry+8), 1)` and return 1.

## Action-list siblings `fn @ 0x1CEC80()` / `fn @ 0x1CF5C8()` + helper `fn @ 0x1CE298(rec)` (ported batch 15d)

`0x1CEC80` and `0x1CF5C8` are siblings of `0x1CE380`: same demo gates, same scripted-self
gate, same frame window, and a byte-identical move-id switch (verified by a normalized
diff of the switch regions). They differ in the list they scan and the tail:

`0x1CEC80` (list `lw AI+0x144` gate / `lw AI+0x148` count / `lw AI+0x14C+4i` entries):
return 0 when `lw AI+0x144 <= 0` or the gates hold. Empty list, or non-empty with
`lh self+0x82 >= 0x2000`: `AI+0x144 = AI+0x148 = 0`, return 0. Else one draw picks
`picked[rand_pick(n)]`; with `rec = 0x1A0250(self, lhu entry+8)`: `lw rec+8` bit
0x200000 -> `lw AI+0x144++`; when `lbu rec+0x30 != 0` and (`lw AI+0x298 < lbu rec+0x30`,
or `lh AI+0x36C < lw AI+0x144`, or `lw AI+0x250 >= lw AI+0x254`, or `0x1CE298(rec)`) ->
`sh AI+6 = lhu AI+8 & 0xF000` (every likely branch carries the `lhu` in its taken delay
slot), `AI+0x144 = AI+0x148 = 0`, return 1. Else fire: unless `lw rec+4` bit 0x80000, a
draw `(r & 0xFFF) < lh AI+0x36E` must hold - a failing gate zeroes `AI+0x148/0x144`
first but fires anyway: `0x1C4548(lhu entry, lhu entry+2, rec)`, notify
`0x1CB5B0(0x1A0250(self, lhu entry+8), 1)`, return 1.

`0x1CF5C8` (list `lw AI+0x218` gate (`bltz`, so `< 0`) / `lw AI+0x21C` count /
`lw AI+0x220+4i` entries): return 0 when `lw AI+0x218 < 0` or the gates hold. Empty list
or `lh self+0x82 >= 0x2000`: `AI+0x21C = AI+0x218 = 0`, return 0. Else one draw: unless
`(r & 0xFFF) < lh AI+0x372`, `AI+6 = lhu AI+8 & 0xF000` and return 1 (the `bnez` delay
slot loads v0 = 1); else a second draw picks `picked[rand_pick(n)]`. With
`lbu rec+0x30 != 0`: when `lw AI+0x218 >= lh AI+0x370`, or `lw AI+0x250 >= lw AI+0x254`,
or `lw AI+0x298 < lbu rec+0x30`, or `0x1CE298(rec)` -> `AI+0x21C = AI+0x218 = 0`,
return 0. Else the same fire + notify, return 1.

`0x1CE298(rec)` (shared record gate): draw 1 `(r & 0xFFF) < lh AI+0x380` -> 0; draw 2
`(r & 0x1F) == 0` -> 0; with `a = lw AI+0x18`: `a < 2` with `lw AI+0x7C >= 0` -> 1;
`a >= 4` -> 1. Else 1 when `lw AI+0x32C` bit 4 is set, `lbu core+0x261 == 0`, `lw rec+8`
has no bit 0x10000 and `lhu rec+4` is neither 0x10F nor 0x51F (the `bnel` at 0x1CE348
carries `s1 = 1` in its taken delay slot); otherwise the tail at 0x1CE350 runs - every
jump path reaches it with `v1 = self` (the likely branches carry the `lw self` in their
taken delay slots) - and returns 1 exactly when `lh self+0x82 >= 0x3801`.

## Queue-scan helpers and entry tests (ported batch 16a)

`0x1C3440(a0, a1)` (target setter, no return value): `AI+0x44 = a0`, `AI+0x48 = a1`,
`AI+0x54 = a0 + 0x3C` (the `jr` delay slot). `0x1CB648` is a side-effect-free
`return 0` stub; the port omits its call sites.

`0x1C2C38(a0, a1)`: walks the halfword-pair list (stride 8) at `lw a0+0x24` and returns
1 at the first entry whose first halfword is nonzero and whose second halfword equals
`a1`; 0 at the first zero first-halfword or a null list. `0x1C2D38(arg)` is the same
walk on `lw(lw arg+0xC0)+0x24` looking for 0x8049.

`0x1C2C78(core)`: 1 when `lh core+0x14C == 0` or the list at `lw(lw core+0xC0)+0x24` is
null; else walks its `{u16 marker, u16 cmd}` entries — zero marker → 1; a cmd outside
`0x8022..0x8025` (the `(cmd+0x7FDE)&0xFFFF < 4` gate) advances; for an in-range cmd, with
`f = lh core+0x94`: `lh core+0x14A < 0` → 0 iff `marker < f`, else 0 iff `f < marker`;
both advance after. Trap: the `lhu $v0, 0($a1)` at `0x1C2C90/0x1C2CBC` are **taken** delay
slots, so the cmd gate tests the second halfword and the `0x1C2CB8` taken path compares
the marker, not `core+0x14A`.

`0x1CAF08(obj)` (record flags): with `rec = moveset_record(self, lhu obj+8)` and
`f4 = lw rec+4` it returns 0 when `lbu rec+0x1D != 0` with bit 19 of `f4` clear and bit
21 of `lw rec+8` clear (the `bnel` at 0x1CAF38 targets the `lbu rec+0x30` check, so
bit-19-set also demands `lbu rec+0x30 != 0`), when `lbu rec+0x30 == 0`, when `lw rec+8`
has bit 22 (`lui 0x40`), or when `f4` has bit 17 (the `bnez` delay slot 0x1CAF7C resets
`v0` to 0). Else 1 when `0x1C9F58(rec, lw AI+0x18, 0)` hits - `a0` is the stale `rec`,
not the AI block - or `f4` has bit 16; else 0.

`0x1CAE90(ptr)` (record gate): with `obj = lw ptr+8`: 0 unless `lbu obj+0x10 == 1` with
`lbu obj+0x12 < lbu obj+0x11` (unsigned) and `lbu obj+0x12 != 1`; `lbu obj+0x11 == 0xFF`
also returns 0 (the `beq` delay slot 0x1CAED0 resets `v0 = a2 = 0` before the jump);
else 1 iff `0x1CAF08(obj)` is nonzero.

Entry tests (queue-scan callbacks): `0x1CAD30(entry)` is `lhu(lw entry+8) == 0x8001`.
`0x1CA990`/`0x1CA958` share the gate `lw(lw entry+4 +8)` bit 22 (reject) and then test
`(lw(lw entry+8) & 0x8200) ^ 0x200 != 0` and `(lw(lw entry+8) & 0xBFE0) == 0`
respectively. `0x1CAB78(entry)` is `0x1CAAA8` without the `lbu sub+0x1D` test: 0 if
`lw sub+8` bit 22, `node+4 <= 0`, `lw sub+4` bit 23, `lbu sub+0x30 == 0`,
`lhu sub+8 == 0x412`, `b30 >= lw AI+0x298`, or `lw sub+4` bit 17; else
`0x1C9F58(sub, lw AI+0x18, 0)`. `self`/`core` come from globals 0x35617C/0x356180.

`0x1CB4F0()` (queue scan, mode-aware): `pick = (rand >> 1) & 0xFFF`, `mode = lw AI+0x18`;
a first `0x1CA168` scan with the `0x1CAD30` callback runs when `(mode == 2 && pick <
0x20) || (mode == 3 && pick < 0x400)`; then a scan with the `0x1CAB78` callback when
`lw AI+0x32C` bit 0 is set, else with `0x1CAAA8`; returns the summed counts.
`0x1CB440()`: returns 0 when `lw AI+0x18 >= 2` (no rand drawn); else one draw must
satisfy `(r & 0xFFF) < lh AI+0x34E` - on pass a `0x1CA990` scan returning `count > 0`
sets `AI+0xF8 = 1` and returns `count` (the reloaded-mode >= 2 path is dead: the scans
never touch `AI+0x18`); every other path is a `0x1CA958` scan.

`0x1CB7E8()` (queue pick + fire): its three draws are inline second-LCG picks (the
`0x1CB838`/`0x1CB940`/`0x1CB9BC` copies) - `sdk::rand_pick`'s form but with the `movn`
fixup keyed on the product's sign (`slt $v1, -1, rd` after the `mult3`), not on `n` like
`0x20E038`. `n = lw AI+0xA8`; -1 when `n <= 0` or
`0x1CB650(pick(n))` < 0. With `e = 0x365CE0 + 12*idx`: when `0x1CAE90(e)` passes
and `(r & 0xFFF) < lh AI+0x3A6`, fire `0x1C4548(lhu lw e+8, lhu lw e+8 + 2, lw e+4)` +
notify `0x1CB5B0(lw e+4)` and return `idx`. Else `AI+0x258 = 1`, `AI+6 = 0`; with
`rec = lw e+8`, `frame = lh self+0x94`: `lbu rec+0x12 < frame` ->
`AI+0x264 = pick(lbu rec+0x11 - frame)`; else `AI+0x264 = lbu rec+0x12 - frame + 1
+ ((lbu rec+0x11 - lbu rec+0x12) >> 1) + pick((lbu rec+0x11 - lbu rec+0x12) >> 1)` -
both differences read the action descriptor (`a3 = lw e+8` at `0x1CB924`; the sum adds the
halfword difference directly at `0x1CB970` and again as `pick`'s count). Then
`AI+0x25C = lw e+8`, `AI+0x260 = lw e+4`; return `idx`.

## Move check `fn @ 0x1CC0E8(move_id)` (ported batch 16b)

Answers "is this move performable right now?" (called only from `0x1CD318` with
`lhu entry+0xA`, queueing via `0x1C4458` on a 1). With `self = 0x35617C`:
`self+0x58 = lw self+0xB8`; scan the halfword list at `lw(lw self+0xC0 + 0xC)` (stride
0x14). Entry dispatch on `lhu s0+0`: `0x8000` at the very first entry goes straight to the
list-end check; `0x8003` scans `lbu s0+0x12` consecutive table entries at
`lw(lw self+0x58 + 0x10C) + lhu s0+8 * 0x14`; anything else scans the entry itself once.
A `0x8000` met later advances to the next entry and keeps going; two consecutive `0x8000`
words end the list.

Each scanned entry `s1` must pass, in order: `lhu(moveset_record(self, lhu s1+8)+0x14)
== move_id`; the frame window `lh self+0x94` between `lbu s1+0x10` and `lbu s1+0x11`
(failures jump past the requirement eval with `s5` stale - but `s5 = 1` always leaves the
loop immediately, so the stale value is always 0); the queue-fill gate table on
`(lhu s1+8 + lh self+0x40 * 0xC00 + 1) & 0xFFFF` - both copies of the binary search were
walked for all 65536 values and equal `ai_move_gate` exactly; and the entry's requirement
list `0x1A4460(s1, self, core)`. A pass sets `s7 = 1` and re-checks the current entry's
marker (a later `0x8000` ends the list with `s7` set).

List end with `s7` set: return 1. Otherwise with `rec = moveset_record(self, lhu s0+8)`:
return 0 when `rec == lw self+0xC0`, or the terminator misses the frame window
(`lbu s0+0x10/+0x11`); else re-point: with `lhu s0+8` bit 0x8000 set,
`self+0xB8 = self+0x58 = old self+0x54` (the `lw self+0x54` sits in a taken `b` delay
slot and the old `self+0xB8` write is overwritten by the following reload); with the bit
clear, `self+0x58 = 0` briefly (stale `v0` from the `andi`) before `self+0x58 = self+0xB8`
restores it. Then repeat the same scan over `lw(rec+0xC)` - with one extra test
(`lbu s1+0x10 == 1` right after the move-id match), a first-entry `0x8000` that returns
immediately (restoring `self+0xB8` via the `beql` delay slot), and every exit restoring
`self+0xB8` to its value before the re-point. Return 1 on a pass, 0 otherwise.

## Queue-scan callback set for `0x1CD318` (ported batch 16b-2)

`0x1CD318` scans the move queue with eighteen small predicate callbacks; all are
ported and diff-tested. With `sub = lw entry+4` unless noted; `w4 = lw sub+4`,
`w8 = lw sub+8` hold the move-record flags and the move id in the low halfword;
`b1D = lbu sub+0x1D`, `b30 = lbu sub+0x30`; the flag bits are 16/17/19/21/22/23
(`lui 0x1/0x2/0x8/0x20/0x40/0x80`); `flag = 0x1C9F58(sub, lw AI+0x18, 0)`;
`node = 0x1A43A0(lw 0x35617C, lw 0x356180, sub)` (requirement chain, eval via the
`0x1B5088` callback); `desc = lhu(lw entry+8)`.

Plain bit tests: `0x1CA2D8` = bit 20 of `lw sub+0x28 & 0x7FFFFFFF`; `0x1CAD60` =
bit 17; `0x1CA6B8` = bit 19 set and `b1D` clear, then bit 17 clear; `0x1CA8F8` =
`desc == 0x8001`, else bit 19 set, `w8` without bits 21/22 (`lui 0x60`), bit 17
clear; `0x1CAD88` = `b30` and `b1D` clear and bit 17 clear (its `0x1CAD78` tail is
a zero stub); `0x1CADE0` = `b1D` set, bit 17 clear, then bit 19 or bit 21 of `w8`;
`0x1CAE30` = `b30` set, bit 19 or `w8` bit 21, then bit 17 clear.

Id/bit mixes: `0x1CA9C8` = (`w8` bit 16 or low halfword 0x51F) then bit 22 clear;
`0x1CAA08` = same with 0x51F/0x10F; `0x1CAA50` = `req_list_has(lw sub+0xC, 0x55)`
then bit 22 clear; `0x1CA3B8` = the `0x1CA2F8` gate without the `desc` test but
also rejecting low-`w8` 0x412/0x706.

The `0x1CA2F8` family (`0x1CA2F8/0x1CA3B8/0x1CA6F0/0x1CA788`) share the tail:
`b30 != 0`, bit 22 clear, bit 17 clear, then `flag` (return it) else bit 16 set
returns 1 (the `bnez` delay slot preloads `v0 = 1`). `0x1CA2F8` first rejects
`b1D` set with bit 19 clear and `w8` bit 21 clear, and passes outright on
`desc == 0x8001`; `0x1CA6F0`/`0x1CA788` end with `0x1C9FA8(sub, 1)` instead of the
bit-16 test (`0x1CA788` also rejects low-`w8` 0x412).

`0x1C9FA8(sub, sel)` classifies the move id against `lw AI+0x32C`: both selectors
pass on `(state & 0xFFFF) == 0x7402`, else state bit 10 on 0x412/0x217/0x31F, bit
2 on 0x10F/0x51F; sel 0 then bit 0 on 0x217 or bit 1 on 0x10F; sel 1 bit 0 on
0x217/0x10F or bit 1 on 0x10F/0x217/0x412; anything else 0. The compiler inlined
one body per selector (0x1C9FD0, 0x1CA054) sharing the bit-2 tail at 0x1CA010.

Chain-gated tests: `0x1CA4B0` = `node` s16 +4 > 0, else bit 23 clear, `b30 != 0`,
`b1D` clear, bit 22 clear, `b30 < 12`, bit 17 clear, then `flag` else bit 16;
`0x1CA590` = bit 17/22 clear, `b30 != 0`, `b1D` clear, node s16 +4 >= 0, bit 23
clear, `flag` required, then the id must differ from 0x412 (state bit 2), from
0x412/0x10F (bit 1) or from 0x412/0x217 (bit 4), else 1; `0x1CA830` = `b30 != 0`,
bit 17 clear, node s16 >= 0, bit 23/22 clear, `b1D` clear, `flag`, then
`desc & 0x3FE0 == 0`.

## Move request `fn @ 0x1CD318(entry)` (ported batch 16b-3)

`ai_move_request_1cd318(ram, entry, eval)`: the AI's per-frame "should I start a move" decision.
`a0` is a signed entry id kept in `s3`; the return is a scan count, `-1` (a decision was taken
elsewhere) or `0`. Globals read through `gp`: AI `0x356178`, self `0x35617C`, core `0x356180`,
the installed direction sequence slot `0x3561A0`, and the second LCG state `0x3569D8`.

Opening gates, in order:

- `AI+0x13C != 0` cancels the queue through the `0x1CA2D8` callback, then reloads AI.
- `AI+0xB8 < 0x1A` or `AI+0x94 >= 0` or `AI+0x90 != 0` skips the timer re-arm; otherwise
  `AI+0x94 = AI+0x298 - ((rand & 7) + 4)`, clamped up to 3.
- `AI+0x94 > 0` returns 0 (the `0x1CD3B8` delay slot zeroes `v0`, not the timer value).
- `AI+0xDC` or `AI+0xE4` set forces `s3 = -1`.
- With `AI+0xB8 >= 0x1A` a `rand & 0xFFF` draw against the rounded half of `s16(AI+0x380)`
  also forces `s3 = -1`; otherwise `v0 = AI+0xBC` and `v0 - 1 >= 0x13` or a second draw
  against `s16(AI+0x380)` does the same.
- `0x1CD450`: a draw under `s16(AI+0x382)` with `core+0x261` set and the state halfword
  `AI+0x32C != 0x7402` may set `AI+0x8C = -1` when the context frame (`core+0x94`) sits in
  the `[rec+0x1D, rec+0x1E]` window, `s16(self+0x82) < 0x4001` and `AI+0x18 == 2`.
- `0x1CD4D8`: the `0x8049` pair test (`0x1C2D38`) with `AI+0x18 < 3` and a draw under
  `s16(AI+0x35A)` lowers `AI+0x8C` by 2.
- `0x1CD528`: `AI+0xE4` is cleared unless `AI+0x32C & 0x605`, or `u64(core+0x260) &
  0xFF00000000FF00`, or `AI+0x298 < 10`.
- `AI+0x294 == 0` or `AI+0xC0 != 0` jumps to the `0x7402` block; `AI+0x74 != 0` returns 0.

The main branch (`0x1CD5A8`) sets `s1 = -1`, then `s1 = entry` when a draw under
`s16(AI+0x380)` lands and `s16(self+0x82) < 0x4001`; with a large `self+0x82` an extra
`rand & 7 == 0` runs a `0x1CAD60` scan first. Otherwise `0x1CD5FC` picks on `rand & 0xFFF`:
`< 0x334` scan `0x1CAA50`; `< 0x3AF` the direction pick `0x1D2AE0` and `-1`; `< 0x6E2` scan
`0x1CA9C8`; `< 0x75D` with `AI+0x320` odd scan `0x1CACC8`; `< 0x829` scan `0x1CAD48`; with
`AI+0x18` in `[2,3]` and `< 0x9C3` install the `0x3561A0` direction sequence and return -1;
else scan `0x1CAA08`. The result is `s2 >= 0 ? s2 : -1`.

The `0x7402` block (`0x1CD6F4`) runs when `lhu(AI+0x32C) == 0x7402` and a draw under
`s16(AI+0x376)` with `AI+0x32C` bit 1 clear. `AI+0x18 < 2` scans nothing; `2..3` scans
`0x1CAD30` or `0x1CACF8` on `rand & 0xF`; `>= 4` scans `0x1CAD30` and calls
`0x1C3440(0xFA, 2)` on a hit. Then `AI+0x18 >= 4` returns 0, `AI+0x2BC` returns the count, a
draw under `s16(AI+0x380)` returns it, else `AI+0x8C = -1` and a `core+0x261`/`rand & 0x3F`
pair may add a `0x1CC0E8` move check.

The `AI+0x60` path (`0x1CD868`) scans `0x1CAE30` and clears `AI+0x60` to -1 on a hit. The
`0x1CD890`/`0x1CD8F4` pair routes on `AI+0x2A0`/`AI+0x29C`/`AI+0xC0`/`AI+0x2AC` to
`0x1CB4F0`, or to a `0x1CA3B8`/`0x1CA2F8` scan chosen by `AI+0x32C` bit 0.

The tail (`0x1CD97C`) walks the per-character direction table at `0x30BDD0 + 0x10 *
s16(self+0x40)`: entries are 16 B, the walk stops on a negative `s16(entry)` and each step
compares `s16(entry + AI+0x3C4 * 2)` against a draw; a survivor runs `0x1CC0E8` on
`s16(entry+0xA)` and, on success, installs `entry+0xC`, sets `AI+0x144 = 1` (the `jal rand`
delay slot stores the pre-call value) and `AI+0x58 = (rand & 0xF) + 0x1C`, returning -1.
Otherwise the cascade continues: `0x1CACC8` on `rand & 0x3F < 0xA`; `0x1CA8F8`/`0x1CA6F0` on
`rand & 0x3F < 0x20`; `0x1CACC8` plus `AI+0x8C = -1`/`AI+0x5C = 0x12` on a rare draw;
`0x1CA590` under `s16(AI+0x352)`; `0x1CA4B0` under `s16(AI+0x354)`; `0x1CA3B8` on `AI+0x32C`
bit 0; `0x1CA830` + `0x1CA8F8` on `rand & 0x3F < 0xA`.

Shared-tail merges (verified 2026-12-06 against the interpreter and the attract capture — the
first two points were ported wrong before this): the `0x1CA590`, `0x1CA4B0` and `0x1CA3B8`
branches all branch to the shared tail at `0x1CDEC0` — their own scan, then the `0x1CA8F8`
scan is added, so the return is the sum of both, exactly like the `0x1CA830` branch. The
`0x1CD8D0`/`0x1CD958` scan selects and the `rand & 0x3F` cascade's first two branches jump to
the scan `jal` at `0x1CDC00` and return its count alone. The `0x1CD410` block (the `0x1CACC8`
scan with the `AI+0x8C = -1`/`AI+0x5C = 0x12` stores) is entered only when `AI+0x5C` and
`AI+0x60` are both negative (the `bgez` at `0x1CDC14`/`0x1CDC20` skip when `>= 0`), `AI+0x320`
bit 0 is clear and `self+0x261 == 0`; its scan returns the count alone through `0x1CDEDC`. In
the `0x1CD8F4` block the `beqz` at `0x1CD938` sends a draw *under* `s16(AI+0x35A)` to the
`0x1CB4F0` return and a draw at or above it to the `0x1CD950` scan select.

The last resort uses the second LCG at `0x3569D8`: `t = ((rand + state) & 0x7FFF) << shift`,
`state = state * 5 + 3`, value `(s3 < t ? t : t + 0x7FFF) >> 15` with `s3 = -1` here. Under
`self+0x261 == 0` and `AI+0x60 < 0` a value `< 0x200` scans `0x1CADE0`, sets `AI+0x60 = 4`
(the `jal rand` delay slot again) and, on a hit, sums three shift-2 draws into `AI+0x60 + 1`
and adds a `0x1CA8F8` scan. Otherwise the shift-12 value picks `0x1CAD88` (`< 0xA`) or
`0x1CA2F8`, plus a `0x1CA8F8` scan.

Two delay-slot traps found while matching: the `bgtz` at `0x1CD3B8` returns 0 (its slot zeroes
`v0`), and the `jal` at `0x1CD870` takes `0x1CAE30` (`lui 0x1D` + `addiu -0x51D0`), not the
`0x1CAD30` used by the neighbouring scans.

## Behaviour leaf `fn @ 0x1CDF00()` (core code 0x12, ported batch 17)

The core's behaviour code 0x12 leaf (the core stores 0x12 in the checking `bnez`'s delay slot
when this returns non-zero). Reads the AI block from `0x356178`, self from `0x35617C` and the
core from `0x356180`; calls `0x25C028` (demo), `0x1B3F80`, `0x2A2538` (rand), `0x1CD318` and
`0x1CB7E8`. Gate order:

1. Demo prologue `0x1CDF08`: while a demo plays, return 0 when `s16(AI+0x428) >= 0x1C71` and
   `lw AI+0x42C == 0`; then return 0 when `s16(core+0x14C) != 0` (the `bnez` at `0x1CDF38`
   reaches the epilogue with `v0 = 0`, its own delay slot).
2. Scripted self `0x1CDF40`: with `lhu self+0x2E4 < 0x5A`, return 0 when `0x1B3F80(self) == 0`
   (the `beqz` target is the return-0 block's own delay-slot `lw` - the load is dead).
3. Timer block `0x1CDF64` (a0 = AI on both paths): when `lw AI+0x430` is 3 or 4, return 0 when
   `lw AI+0x18 > 0` (the `blezl` at `0x1CDF7C` falls through to the return-0 with its delay slot
   nullified). Then with `c = lw AI+0x6C`: `c > 0` decrements `AI+0x6C`, stores
   `AI+6 = lhu AI+8 & 0xF000` and returns 1.
4. `0x1CDFA8`: `lw AI+0x5C >= 5` stores `AI+6 = lhu AI+8 & 0xF000` and returns 1 - the `bnel`
   at `0x1CDFB0` runs its delay slot when taken, so `a1 = lw AI+0x18` is live on the path that
   continues (never the caller's stale register).
5. Return 0 when `a1 >= 4`, `lw AI+0x2BC != 0`, or `lw AI+0x250 >= lw AI+0x254`.
6. `0x1CDFF8`: with `a1 >= 3` draw the second-LCG pick with `n = 12` and return 0 when it is
   non-zero. Then with `a1 >= 2` draw the `n = 8` pick and return 0 when it is zero (the
   `bnel` at `0x1CE054` runs its delay slot `v0 = lw AI+0x48` when taken, so `v0` at `0x1CE0A4`
   is `lw AI+0x48` on every path).
7. `lw AI+0x48 == 0` goes to the move request (9). Else `0x1CE0AC`: return 1 with `AI+6 =
   0x8000` when `lw AI+0x94 > 0`; then return 1 with `AI+6 = 0x8000` when `lw AI+0x29C != 0`
   and `lw AI+0x1C < 4`; else test bit 2 of `lw AI+0x32C` (both `beql` delay slots reload it)
   - clear goes to the move request.
8. `0x1CE0EC`: draw the `n = 4096` pick; return 0 when it is `< 0x100`.
9. Move request `0x1CE134`: `r = 0x1CD318(lw AI+0x8C)`. `r < 0`: `AI+0x64 = -1`,
   `AI+0x54 = 0x28`, `AI+0x48 = AI+0x44 = 0`, return 1. (The delay-slot reload at `0x1CE13C`
   is dead.)
10. `0x1CE164`: `idx = 0x1CB7E8()`; negative returns 0. With `rec = lw(0x365CE0 + 12*idx + 4)`
    store `AI+0x54 = 0x28`, `AI+0x64 = -1`, `AI+0x48 = AI+0x44 = 0`.
    - `lw rec+0x28 & 0x7FFFFFFF` with bit 20: `AI+0x124 = 1` (the `b` delay slot at
      `0x1CE1CC`), go to the tail. This is the only `AI+0x124` write in the function.
    - Else with `lw AI+0x320` bit 19: draw; `rand & 0x3F < 0x20` gives `AI+0x144 = 1` and
      the tail (the `bnez` at `0x1CE1F4` reaches `0x1CE228`, which only stores `AI+0x144`).
    - `lw rec+4` without bit 19: straight to the tail (the `beqz` at `0x1CE208`).
    - Else draw: `rand & 0x3F < 0x30` gives `AI+0x144 = 1`; otherwise nothing is stored.
11. Tail `0x1CE234`: with `h = lw AI+0x84`, `v1 = h ? lhu(h+4) : 0` (the `beqz` delay slot
    zeroes `v1`). The `beq` at `0x1CE248` compares `v1` with `0x2821` (live - its delay slot
    sets `v0 = 0x3029` on both paths); taken goes to `0x1CE258`. Else the `bnel` at `0x1CE250`
    against `0x3029`: taken jumps to `0x1CE264` (skipping the `AI+0x6C = 12` store, its
    delay slot `lbu rec+0x30` runs), not taken falls through to `0x1CE258`. So `AI+0x6C = 12`
    is stored exactly when `v1` is `0x2821` or `0x3029`, and every path then stores
    `AI+0x88 = rec` only when `lbu rec+0x30 != 0` or `lw rec+4` has bit 19; return 1.

All three picks are the inline second-LCG form at `0x3569D8`: `p = ((rand + state) & 0x7FFF) *
n` (the `n = 12` copy uses `mult`, the others shifts), `state = state*5 + 3`, value
`(-1 < p ? p : p + 0x7FFF) >> 15` - the fixup never fires for these n (the product stays
positive), the port keeps the raw form.

## Frame state update `fn @ 0x1C6200()` (971 instructions, ported batch 17)

The core calls this every AI frame (`0x1C425C`, nop delay slot) before the behaviour chain. It
reads `AI` from `lw 0x356178`, `SELF` from `0x35617C`, `CORE` from `0x356180`; `D = lw SELF+0xC0`
is the own context, `E = lw CORE+0xC0` the opponent's. The entry reloads `a3 = AI`, `a1 = SELF`,
`a0 = 0x7FFFFFFF`, `a2 = 0x100000` from the globals, so the core's argument registers do not
matter. **Every path returns 0** (all branches converge at the epilogue `0x1C7110` with `v0 = 0`),
so the core's `bnez` after the call never fires. Callees: `0x1C53C8` (state code), `0x1D3528`
(context count), `0x1B4F08` (node index), `0x1A0308` (moveset record, via the recorder gate),
`sinf`, `atan2f`, `rand` (`0x2A2538`, the shared LCG at `0x00004858`).

### Prologue `0x1C6228`

- `AI+0xB4 = 0`.
- `AI+0x13C = 0` when `((lw D+0x28 & 0x7FFFFFFF) & 0x00100000) == 0` (the `beql` delay slot
  makes the store unconditional on the taken path only; not-taken leaves `AI+0x13C` alone).
- `AI+0xDC = lw AI+0xD8`; `AI+0xE4 = lw AI+0xE0`; then `AI+0xD8 = AI+0xE0 = 0`.
- If `!(lw CORE+0x6C0 / 10 < lw CORE+0x6BC)` (signed divide), zero halfwords `AI+0x352`,
  `AI+0x354`, `AI+0x35A`, `AI+0x35C`.
- Gate `0x1C6298` for `AI+0xDC`: draw `r = rand`; when **not** (`(r & 0xFFF) < s16 AI+0x380`)
  and `s16 SELF+0x82 < 0x2000` is false and `s16 CORE+0x82 < 0x6001` and `lw AI+0x1C < 3`,
  store `AI+0xDC = 1`.
- Presence flags: `AI+0x14 = (D != lw AI+0x80 || s16 SELF+0x94 < lw AI+0x70)`;
  `AI+0x28C = (E != lw AI+0x278 || s16 CORE+0x94 < lw AI+0x290)`.
- `0x1C6360` is a `bnel` (likely, target `0x1C6374`): `lw AI+0x80 != D` -> `AI+0x34 = 0` (the
  delay slot runs, the increment is skipped); equal -> the delay slot is skipped and
  `AI+0x34 = lw AI+0x34 + 1`. Then `AI+0x80 = D` and `AI+0x70 = s16 SELF+0x94` (delay slot,
  always).
- If `lw AI+0x320 & 0x00400000`: `AI+0x64 = -1`, `AI+0x54 = 0x28`, `AI+0x48 = 0`, `AI+0x44 = 0`.

### Frame counters `0x1C63B4`

Own counter, with `df = lbu D+0x30`:

- `df != 0`: if `df == s16 SELF+0x94` then `AI+0x250++`.
- `df == 0` with `(lw AI+0x31C & 0x00080000) == 0` and `lbu CORE+0x173 == 0`: `AI+0x250 = 0`
  (the `beql` delay slot). The `lui 0x8` word is the mask `0x00080000`, not a pointer: the
  opponent-counter base is `a0 = lw CORE+0xC0 = E` on every path.

Opponent counter, with `ef0 = lbu E+0x30`:

- `ef0 != 0`: if `ef0 == s16 CORE+0x94` then `AI+0x2B0++`.
- `ef0 == 0` with `(lw AI+0x328 & 0x00080000) == 0` and `lbu SELF+0x173 == 0`: `AI+0x2B0 = -1`.

### Wobble angle `0x1C647C`

`AI+0x24 = lw AI+0x24 + (rand & 0x3F)` (delay slot, always). With `a1 = lw AI+0x24 & 0xFFFF`:

```
f12 = (a1 <= 0x7FFF) ? f[0x355124] * (float)a1 : f[0x355128] * (float)(s32)(a1 - 0x10000)
p   = (s16)(int)(sinf(f12) * 4096.0f) * 0xC0
AI+0x20 = ((-1 < p ? p : p + 0xFFF) >> 12)      // trunc(p / 4096)
```

Then the distance scratch: `f[0x357858] = demo_active ? f SELF+0x20C : f[0x356060]`, and
`v0 = fptoui_sat(f[0x357858])`; `AI+0x2C = v0 - lw AI+0x28`; `AI+0x28 = v0` (delay slot).

### Distance class `0x1C6500`

`a2 = v0 - s16(AI+0x3C2) + lw AI+0x20 - 0x80`.

- `a2 >= s16 AI+0x3AC` -> the ladder `0x1C6638`:
  - `a2 < s16 AI+0x3AE`: `AI+0x30 = 0`, `AI+0x18 = 2`.
  - `a2 < s16 AI+0x3B0`: `AI+0x30 = 0`, `AI+0x18 = 3`.
  - `a2 < s16 AI+0x3B2`: `AI+0x18 = 4`, `AI+0x30 = lw AI+0x30 + 4 + pick(2)`.
  - else: `AI+0x18 = 5`, `AI+0x30 = lw AI+0x30 + 5 + pick(3)`.
  The picks are the inline second-LCG form (`p = ((rand + state) & 0x7FFF) * n`,
  `state = state*5 + 3`, value `(-1 < p ? p : p + 0x7FFF) >> 15`; the product is positive so
  the fixup never fires).
- else the stillness block `0x1C6568`: five `c.eq.s` tests against 0.0, in order
  `f SELF+0x6B0`, `f SELF+0x6B4`, `f SELF+0x6B8`, `f CORE+0x6B0`, `f CORE+0x6B4`. The `bc1fl`
  are likely and every nonzero test lands on the zero path (`0x1C65EC`/`0x1C65F0`, the
  `SELF+0x6B4` one with `v0 = lw AI+0x74` from the delay slot that runs when the branch is
  taken). Only when all five are zero does the flow reach `0x1C65D4` with `v0 = CORE` (the
  likely delay slot skipped) and test `f CORE+0x6B8`:
  - `f CORE+0x6B8` zero: `AI+0x18 = 1` (the `bc1t` delay slot at `0x1C65E0` loads `v0 = 1`);
    `AI+0x30 = 0`; if `lw AI+0x74 == 0` then `AI+0x8C -= 1`.
  - any other path arrives at `0x1C65F0` with `v0 = lw AI+0x74`: `AI+0x18 = 0` (the `bnez`
    delay slot); `lw AI+0x74 != 0` -> `AI+0x30 = 0`; `== 0` -> `AI+0x8C -= 2` (decremented at
    `0x1C65F8` and again at `0x1C661C`, the `b` at `0x1C6600` targeting `0x1C660C`, an original
    quirk) and `AI+0x30 = 0`. There is no unaligned-trap path here.

### Common tail `0x1C671C`

- `AI+0x8C -= 1` when `lw AI+0x74 == 0` or `lbu CORE+0x261 != 0`.
- Second distance read: `v1 = fptoui_sat(demo_active ? f SELF+0x20C : f[0x357858])` (the demo
  value equals `f[0x357858]` either way); `a2 = v1 - s16(AI+0x3B6) + lw AI+0x20`, plus
  `lw AI+0x2C` when `-1 < lw AI+0x2C`. Ladder: `a2 < s16(AI+0x3B8)+0x80` -> 1,
  `< s16(AI+0x3BA)+0x100` -> 2, `< s16(AI+0x3BC)+0x200` -> 3, `< s16(AI+0x3BE)+0x280` -> 4,
  else 5.
- `AI+0x1C = code` **in the `jal 0x1C53C8` delay slot** (so the callee sees it); `0x1C53C8`
  ignores `a0` (it reads the CORE global). If it returns nonzero and `code >= 2`, store
  `AI+0x1C = code - 1`.

### Watch counters `0x1C680C`

With `Ef = lbu E+0x30`, `E1 = lbu E+0x31`, `k = s16 CORE+0x94` (the `bnel`/`beql` here are
likely: their zero stores run only when the branch is taken):

- `AI+0x2A0`: `Ef != 0` or `(lw AI+0x32C & 0x00080000) == 0` -> `0`; else `lw AI+0x2A0 + 1`.
- `AI+0x29C = lw AI+0x2A0 > 0 ? 1 : (Ef == 0 || E1 + 1 < k ? 0 : 1)`. Call it `c29c`.
- `AI+0xB8`: `c29c == 0` -> `0` (the `beqz` at `0x1C688C` lands on the zero store at
  `0x1C68C4`); else `k < Ef - 3` -> `lw AI+0xB8 + 1`, else `0` (the `beql` delay slot).
- `AI+0xBC = (df != 0 && E1 + 1 < k) ? lw AI+0xBC + 1 : 0`.
- `AI+0x94`: `c29c != 0` and `lw AI+0x94 > 0` -> `lw AI+0x94 - 1`; `c29c == 0` -> `-1` (the `b`
  at `0x1C6920` targets the store).
- If `c29c == 0` and `lw AI+0x32C & 0x00200000`: `AI+0x29C = 1` (and `c29c = 1` from here).
- `AI+0x2A4`: `lw AI+0x32C & 0x00080000` -> `lw AI+0x2A4 + 1`; else `0` (the `beql` delay slot).
- `AI+0x2AC`: `(lw AI+0x328 & 0x00400000) == 0` -> `0`; else `1` unless `Ef != 0` and
  `E1 < s16 CORE+0x94` (then `0`). Call it `c2ac`.

### The `AI+0x298` block `0x1C69C0`

With `c29c`, `c2ac` the values just stored at `AI+0x29C`/`AI+0x2AC`:

- `c29c == 0 && c2ac == 0`: `AI+0xE8 = 0`, `AI+0x298 = 999`.
- else `Ef == 0`: `AI+0x298 = lbu(lw E+0xC + 0x11) - s16(CORE+0x94) + 1`; `AI+0xE8` is left
  alone (the `b` at `0x1C6A40` skips the zero store at `0x1C6A48`).
- else `E1 < s16 CORE+0x94`: `AI+0x2AC = 0`, `AI+0x298 = 997`, `AI+0x29C = 0` (and `c29c`,
  `c2ac` become 0 for what follows).
- else `d = Ef - s16(CORE+0x94)`: `d < 101` -> `AI+0x298 = d`; else `AI+0x2AC = 0`,
  `AI+0x298 = 998`, `AI+0x29C = 0`.

### Anchor bone `0x1C6A50`

`s0` selection: `lw CORE+0x4C != 0` -> `s0 = CORE+0xE00`, and if `lw CORE+0xF08 == 6` then
`n = node_index(4)` (`0x1B4F08`: `(a0 & 0xFFFF) < 0x6F ? lhu(0x2B0AC8 + 2*(a0 & 0xFFFF)) : 13`)
and `s0 = lw(n+0x24) + n*64 + 0x30`. Else `s0 = lw(lw CORE+0xF08 + 0x18C) + 0x2B0` - note the
`lw CORE+0xF08` dereference runs before any `== 6` check, so when `lw CORE+0x4C == 0` the value
at `CORE+0xF08` must be an aligned pointer (the `== 6` value is only reached when
`lw CORE+0x4C != 0`). Then `AI+0x2BC = (f[s0+4] <= f[0x35512C])`,
`AI+0x2B4 = (int) f[s0+4]`.

### Flag words

- `0x1C6ACC`: `AI+0xF0 = 0` unless `s16 CORE+0x82 < 0x3001` and
  (`lw AI+0x32C & 0x00200000` or `lw AI+0x330` is `0x607` or `0x706`).
- `0x1C6B0C`: `AI+0xE8 = 1` when `lw AI+0x7C >= 0` and `lw AI+0x1C < 2` and the drawn
  `(rand & 0xFFF) >= s16 AI+0x380`. The `bltzl`/`beql` are likely: with `lw AI+0x7C < 0` or
  the code `>= 2` the flow jumps to `0x1C6B54` without drawing a random and leaves `AI+0xE8`
  alone.
- `0x1C6B50`: `AI+0x294 = ((lw AI+0x32C & 0x204) != 0 && (lw AI+0x32C & 0xFFFF) != 0x7402 &&
  lbu CORE+0x261 == 0) ? 1 : 0`.
- `0x1C6B7C`: `AI+0xC0 = (lhu E+0x14 == 0x3187)`; when equal also `AI+0x2B0 = -1`.
- `0x1C6BA4` `AI+0x90`: gated by `fptoui_sat(f[0x357858]) < 0xB87` and `lw AI+0xC0 == 0`,
  else 0. With `s1 = lhu AI+0x320`, `w = lw AI+0x330`:
  - `lw AI+0x2AC != 0`: 1 iff `w != 0x217` and `s1` in {`0x2821`, `0x3029`}.
  - else `lw AI+0x29C != 0` and `s16 SELF+0x82 < 0x3001`: `w == 0x412` -> `s1` in {`0x2821`,
    `0x3029`, `0x1052`}; `w == 0x706` -> {`0x3029`, `0x2821`}; `w == 0x31F` -> {`0x3029`,
    `0x1052`}; `w == 0x10F` -> {`0x3029`}; `w == 0x217` -> {`0x1052`}; else 0.
  - else 0.
- `0x1C6D08` `AI+0x68`: `(lw AI+0x320 & 1) == 0` -> `-1`; else `lw AI+0x4C > 0` ->
  `lw AI+0x68 - 1`; else `lw D+0x28 & 4` -> unchanged; else three draws
  `(r & 7) + (r & 7) + (r & 0xF) + 0x14`.
- `0x1C6D8C`: `AI+0x74 = lbu D+0x30 ? 1 : 0`; `AI+0x78` = 0 unless both `lw D+4` and `lw D+8`
  have bit `0x00200000`, then `(lbu D+0x31 >= s16 SELF+0x94)`.
- `0x1C6DF0`: when `lw AI+0x28C != 0` and `lbu E+0x30 != 0` and `(lw E+8 & 0x00400000) == 0`,
  shift the 21-word array at `AI+0x2C0` down (`new[k] = old[k-1]`, k = 20..1) and store
  `AI+0x2C0 = E`. Always: call `0x1D3528` (args unused) and `AI+0x278 = E`; `AI+0x268 = 0`
  only when `lbu SELF+0x173 != 0` (the `bnel` at `0x1C6E84` is likely, the zero store is its
  delay slot).

### Demo aim tail `0x1C6E8C` (only when `demo_active`, else return 0)

```
x = f CORE+0x20
y = (f[0x355130] < x) ? x - f[0x355134] : ((x < f[0x355138]) ? x + f[0x35513C] : x)
if (y < 0) y += f[0x355140]
q = (int)(y * f[0x355144] / f[0x355148])
ang = atan2f((float)(int)(f SELF+0xE00 - f CORE+0xE00),
             (float)(int)(f SELF+0xE08 - f CORE+0xE08))
s0 = (s16)q - (s16)(int)(ang * f[0x35514C])
AI+0x42A = (s16) s0                       // the branch delay slot, always
AI+0x428 = ((s16) s0 < 0) ? (s16)~(s16) s0 : (s16) s0
```

The `bgez` at `0x1C6F88` targets the `sh 0x428`, so both halfwords are written on every path.

Then the recorder gates, each returning 0:

1. `lbu(lw CORE+0x68 + 0x27D) >= 0xA`: zero `AI+0x428`/`AI+0x42A`, return.
2. `matched` = any `moveset_record_alt(CORE, id) == lw CORE+0xC0` for `id` in
   {`0x8001`, `0x8004`..`0x800E`} (12 ids, no `0x8002`/`0x8003`). If matched and
   `lw CORE+0x68 == SELF`: zero both, return.
3. `lw 0x2A8BF8 != 9` -> return (no zeroing). Mode getter `lw 0x357D44 != 0x13` -> return.
   Otherwise zero `AI+0x428`/`AI+0x42A`.

## State pick `fn @ 0x1D1360()` (dispatcher selector, ported batch 17)

Returns the fight-AI selector 0..10 for `0x1D2190`'s jump table (other returns are 0/1/2/4/5/
6/7/8/9/10 as below). Reads `AI = lw 0x356178`, `SELF = lw 0x35617C`, `CORE = lw 0x356180`;
callees `0x25C028` (demo), `0x1B3F80`, `0x1C53C8`, `0x1C5470`, `0x1CA0E0`, `0x1D0DA0`,
`0x1D3528`, `0x2A2538` (rand), and (dead code) `0x1C53F8` + the `0x197B18` getter (`lw
0x357D68`; ported: `flow_get_357d68`, diff test `flow_get_357d68`). The character table row is
`0x30BDD0 + 16 * s16(SELF+0x40)`, words at +0/+4/+8.

1. Demo gate `0x1D136C`: while `demo_active`, return 0 when `s16(AI+0x428) >= 0x1C71` and
   `lw AI+0x42C == 0`; both arms converge at `0x1D1398`, so return 0 also when
   `s16(CORE+0x14C) != 0`.
2. Scripted gate `0x1D13A4`: `lhu SELF+0x2E4 < 0x5A` and `0x1B3F80(SELF) == 0` -> return 0.
3. State gates `0x1D13C8`: with `lw AI+0x2B0 < 0` and `lw AI+0xC0 == 0` the `0x1C53C8` gate is
   skipped and `v0 = lw AI+0x94` (the `beql` delay slot). Else `0x1C53C8(CORE) != 0` gives the
   same `v0`; a failing gate returns 0 unless a demo plays and `0x1C5470(CORE) != 0`.
4. `0x1D1414`: `v0 != 0` or `lw AI+0x74 != 0` reloads `v0 = lw AI+0xF0` (both `bnel` delay
   slots) and goes on; both clear returns 2.
5. `0x1D1430`: with `v0 == 0` return 0 when `lw AI+0x29C == 0` or `lw AI+0x1C >= 4`.
6. Stance `0x1D1454`: `opp = lw CORE+0xC0`; when (`lbu opp+0x30 != 0` and `lbu opp+0x31 <
   s16(CORE+0x94)`) or `s16(CORE+0x88) == 2`, store `AI+0xF0 = 2` and `v0 = 2`; else
   `v0 = lw AI+0xF0`.
7. `0x1D1498`: `v0 != 0` skips to step 9 with `v0 = lw AI+0xC8`. Else `0x1D14A0`: with
   `st = lw AI+0x330` outside {0x607, 0x706}, `lw AI+0x32C & 0x00200000 == 0` and the state id
   `lhu(lw CORE+0xC0 + 0x14) != 0x6DB9`, skip the draw; otherwise draw and store
   `AI+0xF0 = 1` when `rand & 0xFFF < s16(AI+0x374)`. Then `v0 = lw AI+0xC8`.
8. `0x1D1504` (`bgezl`): `v0 >= 0` -> `v0 = lw AI+0x298`, step 10. Else `lw AI+0xF0 == 2` does
   the same; `lw AI+0xF0 != 0` returns 4; else `v0 = lw AI+0x298`.
9. `0x1D1528`: with `lw AI+0x298` in {8, 9}, return 6 when `lw AI+0x324 == 0`,
   `lbu SELF+0x261 == 0`, row word 0 `!= 0`, `lbu CORE+0x261 == 0`, `0x1CA0E0(0) != 0` and
   `rand & 0xFFF < s16(AI+0x394)`.
10. `0x1D15B4`: `s16(SELF+0x40) != 9` goes on with `v0 = lw AI+0x298`. Character 9 needs
    `lw AI+0x298` in `[0x16, 0x1B)`, `lw AI+0x324 == 0` and `lbu SELF+0x261 == 0`, then
    `0x1CA0E0(0) != 0` and `rand & 0xFFF < s16(AI+0x394)` return 7.
11. `0x1D1628`: with `n = lw AI+0x298` satisfying `(n-4) < 7`, `lw AI+0x324 == 0`, both +0x261
    bytes clear, `0x1CA0E0(0) != 0` and `rand & 0xFFF < s16(AI+0x394)`: `st` in
    {0x412, 0x217, 0x607, 0x706} returns 8 when row word 4 `!= 0`; `st == 0x10F` returns 9
    when row word 8 `!= 0`. Fallthrough: `v0 = lw AI+0x328`.
12. `0x1D1718`: with `v0 & 0x00400000` (`lui 0x40`, bit 22 - not bit 30): the binary-search
    tree at `0x1D1734..0x1D1A50` over the state id returns 1 on a hit followed by
    `rand & 0xFFF < s16(AI+0x374)` (the draw only happens on a hit). The 58 ids (verified by a
    full 16-bit sweep): 0135, 014D, 014E, 037E, 0D53, 0D54, 0FD4, 194C, 194D, 1C46, 2549,
    254A, 28E3, 315B, 315C, 3899, 3D55, 3D56, 3FE4, 493E, 493F, 4BC2, 555C, 555D, 5839, 613E,
    613F, 6394, 6D58, 6DA9, 6DAA, 6FFA, 7933, 7934, 7B3B, 8537, 8538, 871F, 916F, 9170, 9382,
    9D64, 9D65, 9FB7, A91C, A93E, A93F, AB36, B53F, B540, B78A, C1BF, C1C0, C3A3, CD5A, CD5B,
    CF22, CF23. Then `0x1D1A84` (bit 22 again): `lw AI+0x298 < 0x1E` and `rand & 0xFFF <
    s16(AI+0x398)` store `AI+0xE8 = 2` and return 2.
13. Watch `0x1D1AC4`: when `0x1D0DA0() != 0`: return 0 when `lw AI+0x90 != 0` or
    `lw AI+0x74 != 0`; return 2 when `lw AI+0xE8 != 0`; `rand & 0xFFF < s16(AI+0x356)` stores
    `AI+0xE8 = 5` and returns 2; `0x1D3528() >= s16(AI+0x3A8)` and `rand & 0xFFF <
    s16(AI+0x3AA)` do the same (the draw only when the count test passes); `lw AI+0x2A0 >= 0x1F`
    and `rand & 0xFFF < s16(AI+0x358)` likewise.
14. `0x1D1B9C`/`0x1D1C4C`: two demo-gated blocks whose guard - bit 31 of
    `(lw(lw CORE+0xC0 + 0x28) & 0x7FFFFFFF)` - is always clear, so the bodies (with the
    `0x1C53F8` gate, a rand draw and the `0x357D68` mod/divu tests, divu-by-zero: hi =
    dividend) never run. Ported for fidelity.
15. `0x1D1CB8`: `lw AI+0x94 >= 9` draws; `rand & 0x1F == 0` returns 1. `lw AI+0x288 != 0` draws;
    `rand & 0xF == 0` returns 1. Then `0x1D1D00`: `cnt = 0x1D3528()`, one more draw, return 1
    when `draw % 2 + 5 - lw AI+0x3C4 < cnt` (the `srl/sra` pair is C's `draw % 2`).
16. `0x1D1D40`: with `lw CORE+0xC0 == lw AI+0x27C`, `lw AI+0xC0 == 0` and `rand & 0xFFF <
    s16(AI+0x35C)` return 1. `lw AI+0xC0 != 0` goes to step 17 with `v0 = lw AI+0x2A0`; else
    `rand & 0xFFF < s16(AI+0x35A)`: `lw AI+0x330 != 0x412` returns 1, else `rand & 0x3F == 0`
    returns 10, else 1.
17. `0x1D1DD4`: `lw AI+0x2A0 < 0x1F` -> `v0 = lw AI+0x298`, step 18. Else `rand & 0xFFF <
    s16(AI+0x35C)` repeats the 0x412/0x3F split (1/10/1); fallthrough `v0 = lw AI+0x298`.
18. `0x1D1E2C`: return 0 unless `lw AI+0x298` is 9, 10 or 11. The continue flag at `0x1D1E5C`
    is `lw AI+0x320 & 0x00400000 == 0` when `s16(SELF+0x82) < 0x4000`, and otherwise the
    leftover `a0 = lw AI+0x27C != 0` (the `beqz` delay slot at `0x1D1E48` only reloads `v1`).
    Then return 0 unless `lw AI+0x1C == 2`, `lw AI+0x320 & 1`, `lbu SELF+0x261 == 0`,
    `lw AI+0x74 == 0` and `lw AI+0x330 == 0x412`; `rand & 0xFFF < s16(AI+0x35E)` returns 5,
    else 0.

## Fight dispatcher `fn @ 0x1D2190()` (ported batch 17)

`s0` = scan count, `s1` = staged flag, both start 0. `v = 0x1D1360()`; `v >= 11` returns 0;
else the jump table `0x30C480[0..10]` = {1D280C, 1D2204, 1D228C, 1D280C, 1D22C8, 1D2778,
1D2798, 1D27A4, 1D27C0, 1D27E0, 1D21D4}. The shared tail `0x1D280C`: return `s1`; when `s1` is
set and `s0 > 0`, `0x1CB720() >= 0` arms `AI+0x64 = -1`, `AI+0x54 = 0x28`, `AI+0x48 = 0`,
`AI+0x44 = 0`.

- Case 0/3: the tail only (returns 0).
- Case 10 `0x1D21D4`: `0x1CA168(0x1CACC8)`; a positive count sets `AI+0x8C = -1`, `AI+0xD8 = 1`,
  `s1 = 1`; tail.
- Case 1 `0x1D2204`: scan with `0x1CA4B0` when `lw AI+0x29C == 0`, else with `0x1CAB78` when
  `lw AI+0x330` is 0x607/0x706 or `lw AI+0x32C & 0x00200001 != 0`, else `0x1CAAA8`. With
  `lw AI+0x330 != 0x412`: `s1 = s0 > 0`, tail. Else add `0x1CA168(0x1CAC38)` to `s0` first.
- Case 2 `0x1D228C`: `r = 0x1CAFC0()`; `r == 0` stores `AI+6 = 0x1CD1A8()` and returns 1;
  `r != -1` stages `s1 = 1` and tails; else return 1.
- Case 4 `0x1D22C8`: return 0 when `lw AI+0x2BC != 0`; `timer = fptoui_sat(f32 0x357858)`.
  With `lw AI+0xF0 == 1`: state id `== 0x6DB9` stores 5; else `lw AI+0x18 >= 3` or
  `rand & 0xFFF < s16(AI+0x380)` stores `0x30C460[rand_pick(7)]` = {5,3,5,4,3,4,3}; a failing
  draw stores 3. Then the F0 machine.
- Case 5 `0x1D2778`: `0x1D2AE0(-1)`, `AI+0x8C -= 10`, return 1.
- Case 6/7 `0x1D2798/0x1D27A4`: scan with the zero stubs `0x1CAD78`/`0x1CAD80`;
  `s1 = s0 > 0`; tail.
- Case 8/9 `0x1D27C0/0x1D27E0`: `0x1C4458(row word 4 / word 8)`, return 1.

F0 machine `0x1D2384..0x1D2770`: `s16(CORE+0x40) == 4` re-keys `timer -= 0x15E`;
`f0m1 = lw AI+0xF0 - 1`; `f0m1 < 2` returns 0; `f0m1 >= 8` returns 0; `timer >= 0xB87` stores
`AI+6 = 0`, `AI+0xF0 = 0` and returns 1; else the switch `0x30C4B0[f0m1]` =
{1D276C, 1D276C, 1D23EC, 1D2514, 1D25C4, 1D2634, 1D276C, 1D26B4} (cases 0/1/6 return 0 via
`0x1D276C`). The inner `s0 < 0xB87` re-checks in the case bodies are dead (the gate above).

- Case 2 `0x1D23EC`: arm the idle timers (`AI+0x54 = 0x28`, `AI+0x48 = AI+0x44 = 0`,
  `AI+0x64 = -1`); return 0 when `lbu opp+0x30 != 0` and `lbu opp+0x31 < s16(CORE+0x94)`.
  `n = lw AI+0x298`: `n < 9` stores `AI+6 = s16(CORE+0x82) < 0x4000 ? 0x8000 : 0`, return 1;
  `n < 0x1D`: `lw AI+0x18 >= 3` needs `s16(CORE+0x82) < 0x4000` (else return 0) and stores
  `AI+6 = 0x8000`; else `AI+6 = 0x8000` when `lw AI+0x18 >= 2` and `s16(CORE+0x82) < 0x4000`,
  or 0 otherwise (see port); then `0x1D2AE0(-1)`, return 1.
- Case 3 `0x1D2514`: arm the idle timers; `s16(CORE+0x82) >= 0x4001` and `lw AI+0x1C >= 2`
  store `AI+6 = 0x2000` and return 1. `lw AI+0x298 < 9` or `lw AI+0x18 >= 2`:
  `0x1C4458(0x356198)`, return 1. Else `0x1CA168(0x1CA3B8) <= 0` returns 1; `AI+0x8C = -1`,
  return 0.
- Case 4 `0x1D25C4`: `lw AI+0x320 & 0x00400000`, `rand & 7 != 0` or `lw AI+0x298 < 7` each
  store `AI+6 = 0x2000` and return 0. `s16(CORE+0x82) >= 0x4000` stores `AI+0xF0 = 3`;
  `0x1D2AE0(-1)`, return 1.
- Case 5 `0x1D2634`: arm the idle timers; `n = lw AI+0x298 >= 0x1D` stores
  `AI+6 = lw AI+0x1C <= 0 ? 0 : 0x8000`, return 1; `lw AI+0x1C < 2` and `n >= 8` store
  `AI+0x64 = 0x14`, `AI+6 = 0x3000`, return 1; else `0x1C4458(0x356198)`, return 1.
- Case 7 `0x1D26B4`: row word 0 `== 0` stores `AI+0xF0 = 1`, return 0. Arm the idle timers;
  `n = lw AI+0x298 >= 0x1D` stores `AI+6 = lw AI+0x1C <= 0 ? 0 : 0x8000` and returns 1; else
  the `0x1CA168(0x1CAD48)` scan and `0x1CB720()` decide (see port), return 1.

## Helpers `0x1C53F8` / `0x1CA0E0` / `0x1D2A50` / `0x1CAC38` (ported batch 17)

- `0x1C53F8()`: 1 when the state id `lhu(lw CORE+0xC0 + 0x14)` is in {0x13C, 0x13D, 0xB7,
  0x163, 0x9E0E, 0x9E0F, 0x91B3, 0x91B4, 0x3D70, 0x3D71, 0x3685}, else 0.
- `0x1CA0E0(param)`: returns 0 unless `lw AI+0x29C != 0`, `fptoui_sat(f32 0x357858) < 0xB87`,
  `s16(CORE+0x82) < 0x5000` and `lw AI+0x90 == 0`; else `0x1C9F58(lw CORE+0xC0, lw AI+0x1C,
  param)`.
- `0x1D2A50()`: arm the idle timers (`AI+0x64 = -1`, `AI+0x54 = 0x28`, `AI+0x48 = AI+0x44 = 0`)
  and return 0 when `((lhu AI+4 & 1) ^ lw AI) == 0`, else 0x2000.
- `0x1CAC38(entry)` (queue-scan callback): `sub = lw entry+4`; 1 when `lbu sub+0x30` is set and
  `lw sub+4` has bit 0 and no bit 17; the `0x1C9F58(sub, lw AI+0x18, 0)` test it then runs is
  discarded (both arms return 1). Else 0.

## Reaction delay pick `fn @ 0x1D02E0()` (ported batch 18)

Draws one second-LCG value (`0x3569D8` state) as `a1 = sdk::rand_pick(0x1000)` (the
`(r+g)&0x7FFF`, `*m`, `movn` fixup, `>>15` pattern; here `x >> 3`) and maps it to a reaction
code through one of two jump tables. It only draws rand and returns; it writes no RAM.

If `lw AI+0x8C <= 0x23` the switch is on `lw AI+0x18`, table `0x30C340` =
`{0x1D037C, 0x1D037C, 0x1D0390, 0x1D03D8, 0x1D03EC, 0x1D0410}`; index >= 6 returns 0.
Every arm leaves through the `0x1D0588` tail.

- `0x1D037C` (0, 1): `a1 > 0x13 ? 0 : 3`.
- `0x1D0390` (2): `a1 < 0x7A` → 5; `< 0x1EB` → 1; `< 0x214` → 3; else
  `a1 < s16(AI+0x35E) * 4096 / 1000 ? 8 : 0`.
- `0x1D03D8` (3): `a1 < 0x666` → 2; `< 0xB33` → 1; else 0.
- `0x1D03EC` (4): `a1 < 0xCC` → 2; `a1 > 0x598` → 1; else 4.
- `0x1D0410` (5): 1 when `lw AI+0x30 < 0x2D1` and `lw AI+0x294 == 0` and `a1 >= 0x11E`,
  else 4 (the `beqz` delay slot arms `s0 = 4` for every other path).

Otherwise the switch is on `lw AI+0x1C`, table `0x30C360` =
`{0x1D0464, 0x1D0464, 0x1D047C, 0x1D0494, 0x1D04E4, 0x1D0510}`; index >= 6 returns 0.
Every arm leaves through the `0x1D0558` tail, whose `0x1D0550 movn` keys on the `v0` the arm
left behind (0x332 for cases 0/1, 0x16F for case 2, its own threshold elsewhere).

- `0x1D0464` (0, 1): `a1 < 0x199` → 6; `a1 > 0x332` → 0; else 3.
- `0x1D047C` (2): `a1 < 0x28` → 2; `a1 > 0x16F` → 0; else 3.
- `0x1D0494` (3): `a1 < 0x1EB` → 2; `< 0x214` → 5; `< 0x218` → 3; `< 0x22D` → 1;
  `< 0x241` → `(lw AI+0x320 & 2) ? 8 : 0`; else 0.
- `0x1D04E4` (4): `a1 < 0x80` → 2; `< 0x90` → 5; `< 0xC0` → 8; `< 0x3C0` → 1; else 0.
- `0x1D0510` (5): 4 when `lw AI+0x30 >= 0x2D1` or `lw AI+0x294 != 0` or `a1 < 0x51`;
  then `a1 < 0xCC` → 2; `< 0x400` → 1; `a1 > 0x5EA` → 0; else 5.

`0x1D0558` tail: when the code is 3 or 6, one rand draw gates it: code = 0 unless
`(rand & 0xFFF) < s16(AI+0x386)` (the `0x1D0584 movz`). Then the `0x1D0588` tail: when the
code is still 3 or 6 and (`lw AI+0x32C` has bit 15 or `lw AI+0x330 != 0`), another rand draw
zeroes the code unless `(rand & 0xFFF) >= s16(AI+0x380)` (the `0x1D05D4 movn`).

## Side flag `fn @ 0x1D2BB8(param)` (ported batch 18)

`closer = lw CORE+0xDA8 < lw SELF+0xDA8` is computed in the `0x1D2BE0 bne` delay slot, so it
always runs. With `param != -1` the flag is `param == 1 ? 0x1000 : 0x4000`. With `param == -1`
a flag `a3` is decided:

- `lw AI+0x40C != 0` (`0x1D2C0C`): compare `lh AI+0x41C` with `lh AI+0x41E`; when they are
  equal the compare instead uses `lh AI+0x424` vs `lh AI+0x426` (the `b` at `0x1D2C28` runs
  the `slt` delay slot, so the first `slt` result is what lands). `a3 = !(lo < hi)`.
- else `lw AI+0x410 != 0` (`0x1D2C30`): `a3 = !(lh AI+0x41C < lh AI+0x41E)`.
- else (`0x1D2C40`): with `t = lhu CORE+0x80`: `a3 = 0` when `(t - 0x101) < 0x7EFF`; else
  `a3 = 1` when `((t + 0x7FFF) & 0xFFFF) < 0x7EFE`; else `a3` = bit 4 of one rand draw.

Stores `AI+6 = (a3 == closer) ? 0x1000 : 0x4000` and returns it.

## Reaction update `fn @ 0x1D05F0()` (ported batch 18)

Returns 0 when `lw AI+0xC4 >= 0`.

`0x1D060C`: when `lw AI+0x44 < 0` (the `bltzl` delay slot loads `v0 = lw AI+0x74`) go to
`0x1D0804`: a non-zero `v0` leaves at once, and the `bnez` delay slot zeroes `v0`, so it
returns 0. Otherwise at `0x1D0808` any non-negative `lw AI+0x68/0x64/0x60/0x54` returns 0;
else call `0x1D02E0` and dispatch the code on table `0x30C380` = `{0x1D0C10, 0x1D0878,
0x1D08B0, 0x1D0AF4, 0x1D09E0, 0x1D0A18, 0x1D0AD4, 0x1D0C10, 0x1D0BBC, 0x1D0B58, 0x1D0BF0}`
(code >= 11 returns 0). Shared tails:

- side path `0x1D0A7C`: `0x1D2BB8(-1)`, then `0x1C3440(rand_pick(0x14) + 0xE6, 3)`
  (`a1 = 3` from `0x1D0A94`); returns 1.
- fire gate `0x1D0C18`: queue pick `0x1CB720`; returns 1 iff it did not fail.
- store `0x1D09CC`: `AI+6 = lw AI+0x4C <= 0 ? 0x2000 : 0x6000`; returns 1.

The cases:

- 0, 7 (`0x1D0C10`): return 0.
- 1 (`0x1D0878`): queue scan with callback `0x1CAD30`; `lw AI+0x3CC != 0` → side path;
  scan > 0 → `0x1C3458(0)` + fire gate; else fall into case 2's `0x1D08B8` re-entry.
- 2 (`0x1D08B0`): `lw AI+0x3CC != 0` → side path; `0x1C3458` with `rand_pick(15) + 0xF`
  when `lw AI+0x18` is outside 0..3, `rand_pick(8) + 4` when `< 3`, else `rand_pick(10) +
  0xA`; then the `0x1D09CC` store.
- 3 (`0x1D0AF4`): `0x1C3458(rand_pick(5) + 0x14)`; `AI+6 = lw AI+0x4C <= 0 ? 0x8000 :
  0xC000`; 1.
- 4 (`0x1D09E0`): scan `0x1CAD30`; `lw AI+0x3CC != 0` → side path; scan > 0 →
  `0x1C3440(0xFA, 2)` + fire gate; else `0x1C3458(rand_pick(0x14) + 0x28)` + store.
- 5 (`0x1D0A18`): `lw AI+0x3CC != 0` → side path; `0x1C3458(rand_pick(0x14) + 0x28)` + store.
- 6 (`0x1D0AD4`): scan `0x1CAD48`; `<= 0` → same as case 3; else `AI+0x54 = 0x3C` + fire gate.
- 8 (`0x1D0BBC`): `lw AI+0x1C < 3` and `lw AI+0x298 < 0xB` → fire gate; else
  `0x1D2AE0(-1)`; 1.
- 9 (`0x1D0B58`): scan `0x1CAD60`; `<= 0` → 0; `0x1C3458(rand_pick(5) + 0x14)`; fire gate.
- 10 (`0x1D0BF0`): `lw AI+0x54 >= 0` → fire gate; else scan `0x1CAD88` > 0 ? fire gate : 0.

`lw AI+0x44 >= 0` path: `lw AI+0x18 <= 0` arms the idle timers (`AI+0x64 = -1`,
`AI+0x54 = 0x28`, `AI+0x48 = AI+0x44 = 0`) and returns 0. Else one rand draw: when
`(rand & 0xFFF) >= s16(AI+0x380)` and `0x1CA0E0(1) != 0` the idle timers arm and return 0.
Then the `AI+0x48` staging machine:

- `code == 2` (`0x1D0678`): `lw AI+0x3CC != 0` → side path; `lw AI+0x1C >= 3` → `AI+6 =
  0x2000`, 1; `(rand & 0xFFF) >= 0x20` → `AI+6 = 0x2000`, 1; else `AI+6 = 0x8000`,
  `AI+0x54 = 0x28`, `AI+0x64 = -1`, `AI+0x48 = AI+0x44 = 0`, 1.
- `code == 3`: `s16(AI+0x418) != 0` → the `0x1D0740` window; else `(rand & 0xFFF) < 0x20` →
  `AI+0x54 = 0x28`, `AI+0x64 = -1`, `AI+6 = 0`, `AI+0x48 = AI+0x44 = 0`, 1; else the window.
- window `0x1D0740`: `lw AI+0x44 >= 0x1E` → `AI+6 = lhu AI+8 & 0xF000`, 1; `lw AI+0x414 ==
  0` → side path; scan `0x1CA6F0` `<= 0` → side path; queue pick `< 0` → side path;
  `0x1C3458(0)`; 1.
- other codes (`0x1D078C`): `lw AI+0x8C > 0x23` or `lw AI+0x1C != 2` or `(rand & 0xF) != 0`
  → `AI+6 = lhu AI+8 & 0xF000`, 1; scan `0x1CAD30` `<= 0` → same; queue pick `< 0` → same;
  `0x1C3458(0)`; 1.

## AI core `fn @ 0x1C3E60(context)` (1528 B, ported batch 20, `t4r::fight::ai_core_1c3e60`)

The per-frame AI step. Opening (verified `0x1C3E60..0x1C3EEC`): `AI+0x84 = 0`; the state-id
snapshot `AI+0x3C = lhu self+0x94` rides the `beq`'s delay slot so it always stores, and
`AI+0x04++` only when the id changed; then with `sctx = lw self+0xC0`, `cctx = lw core+0xC0`
the snapshot `AI+0x31C = lw sctx+8`, `AI+0x320 = lw sctx+4`, `AI+0x324 = lhu sctx+8`,
`AI+0x328 = lw cctx+8`, `AI+0x32C = lw cctx+4`, and `AI+0x330 = lhu cctx+8` - the `0x330`
store rides the `jal 0x1B9898` delay slot, so it keeps the pre-call `lhu`, not the scan's
return. Then `0x1B9898(self, AI)` (the wall scan).

Flag and counters (verified `0x1C3EF0..0x1C40B0`): zero `AI+0x40C/0x410` and the halfwords
`AI+0x418..0x426`; `AI+0x40C = 1` when any of the 8 words at `AI+0x3CC` is nonzero, else
(second scan only when the first found nothing) when any of the 8 words at `AI+0x3EC` is.
Then halfword `++` per nonzero field: `AI+0x418` for `0x3CC`, and - only when the demo is
inactive (`lw 0x2A8BF8 != 9 || lw 0x357D38 != 4`) - also for `0x3E8` and `0x3D0`;
`AI+0x41A` for `0x3E0/0x3DC/0x3D8`; `AI+0x41C` for `0x3E8/0x3E4/0x3E0`; `AI+0x41E` for
`0x3D0/0x3D4/0x3D8`; `AI+0x420` for `0x408/0x3EC/0x3F0`; `AI+0x422` and `AI+0x424` each for
`0x408/0x404/0x400`; `AI+0x426` for `0x3F0/0x3F4/0x3F8`.

The behaviour dispatcher: the first handler returning nonzero stores its code to the global
`0x356174`; a nonzero `0x1C46D0` (step direction) stores 0 and skips the chain; when even
the last handler (`0x1D0C38`) returns 0 its `beqz` skips the store and the global keeps its
old value. Order and codes (`0x1C4308..0x1C43E4`): `0x1C6200`→1, `0x1C3E28`→0x18,
`0x1C5F68`→2, `0x1D0C70`→3, `0x1C46C0`→5, `0x1D0DD0`→4, `0x1D2860`→6 (prob slot `AI+0xAC`),
`0x1D35C0`→0x16, `0x1D2958`→7 (prob slot `AI+0xB0`), `0x1D34C0`→0x17, `0x1CFEE0`→8,
`0x1CBF50`→0xA, `0x1D3468`→0x16, `0x1CD268`→0xB, `0x1D1F08`→0xC, `0x1D2190`→0xD,
`0x1CE380`→0xE, `0x1CEC80`→0xF, `0x1CF5C8`→0x10, `0x1D2CC8`→0x15, `0x1D0028`→0x11,
`0x1CDF00`→0x12, `0x1D05F0`→0x13, `0x1D0C38`→0x63. The prob slots hold ROM getters
(`0x257D70` returns `AI+0`; ported: `deref_u32`, diff test `deref_u32`). Then `0x1C3A28` (the frame
tick) always runs.

Tail (`0x1C43E8..`): with `state = lw 0x356174`, when `state != lw AI+0x430` and `state != 9`
the history words `AI+0x430..0x484` shift up one slot (entry *i* → *i+1*, 21 entries) and
`AI+0x430 = state`. Returns 0. The tick's `AI+0x50` refresh compares `lhu AI+0x320` against
`0x1052`/`0x3029` on both paths (the `beqz` at `0x1C3B7C` lands on the second `beq` with
`v0 = 0x1052` from the first delay slot); only the set path clears `AI+0xEC` conditionally.

Diff test: `fight_ai_core_1c3e60` - synthetic world (movelist, queue, wall scene, req nodes,
rand states), HLE for `0x1B5088` (req predicate) and the prob getters, whole-RAM compare;
240 samples. It caught the `0x1CA2F8` callback's inverted `lw P+4 & 0x80000` test (the
decide-path copy now delegates to the verified `ai_entry_test_1ca2f8`).

Related entry points elsewhere: `fn @ 0x1C3920 -> 0x1C3478` (1188 B) is called from the
per-fighter step `fn @ 0x198DD0`; `fn @ 0x1C3A08` is also called from `fn @ 0x19F200` only.
The behaviour leaves call `fn @ 0x1CA168` (queue scan, callback arg) and `fn @ 0x1CB720`
(queue pick) - e.g. `0x1CD268`, `0x1D3468`.

## AI wall scan `fn @ 0x1B9898(self, ai)` (ported batch 19, `t4r::fight::ai_wall_scan`)

Called from the AI core at `0x1C3EE8`. Fills the AI's "wall seen in direction *d*" map.

- Clears `AI+0x3CC..0x408` (16 words, two blocks of 8) and `AI+0x414` (verified `0x1B98A4`
  `0x1B9958`).
- Broad phase (`0x1B995C..0x1B99A8`): identity matrix at `sp+0x80` (`0x1D59D8`), row 3
  overwritten with `(f32 SELF+0xE00, 0, f32 SELF+0xE08, 1.0)`, copied to the query
  (`0x1D5990`), `q+0x40 = 4000.0`, `q+0x70 = 2`, then `0x1952B0(0, q)` - the ported
  `scene_circle_query` at radius 4000 around the fighter's `+0xE00` position.
- Two radii `s7`: `rho = f32@0x355040 = 1500.0` (`s7 = 0`) or `4000.0` (`s7 = 1`)
  (verified `0x1B99D4/0x1B99F4`: the `bnez` at `0x1B99CC` skips the 1500 load when `s7 != 0`).
  Per `s7` the matrix at `sp+0xE0` is rebuilt as the Y rotation of `f32 SELF+0x20`
  (`0x1D6918`), and the record `sp+0xC0 = (0, 0, rho, 1.0)` (`memset` `0x2A23C4` then the
  stores). Per direction `s5` the centre `sp+0xD0 = rot * (0,0,rho,1) + SELF+0xE00`
  (`0x1D5750`, `0x1D4CF8`).
- Record walk, `fp` from the hit list head `0x2C5600` to `u32@0x2C5DF8` (8-byte entries):
  `id = lw obj+0x40`; a jump table at `0x30B6C0` (11 words) sends only `id = 3` to
  `0x1B9A6C` and `id = 9` to `0x1B9ACC`; every other `id < 0xB` and all `id >= 0xB` go to
  the tail. Type 3: sublist `lw obj+0x44`, count `lw sub+0x10`, entries from `sub+0x20`;
  type 9: count `lw sub+0x0`, entries from `sub+0x10`; stride `0x50`. Each entry goes to
  `0x1B96E8(SELF+0xE00, centre, entry)` and the raw result is stored at
  `AI+0x3CC + s7*0x20 + s5*4`; a non-zero result breaks the entry loop.
- Tail `0x1B9B24` (runs after every record): with `s5 = s7 = 0`, if `lw AI+0x3CC != 0` and
  `s6 = lw obj+0x58 != 0` and `lw s6+0x6C != 0`, store 1 at `AI+0x414` (the `beql` at
  `0x1B9B44` only zeroes `v1` when taken, so the store keeps `v1 = AI`; verified by trace).
  Then if `lw (AI+0x3CC + s7*0x20 + s5*4) != 0` the direction is done; otherwise `fp += 8`
  and the walk continues (empty list or spent list: advance directly, `0x1B9A30/0x1B9B88`).
- Advance `0x1B9B98`: `s5++`, compose the matrix with `f32@0x355044 = -pi/4` (`0x1D5C60`);
  after `s5 = 8` the next `s7`. Returns 0.

## Wall entry test `fn @ 0x1B96E8(pos, center, entry)` (ported batch 19, `t4r::fight::wall_entry_test`)

1 when the entry's quad is seen from `center` along the line from `pos`. Both positions are
copied to the stack with their y overwritten by `100.0` (`0x1B9778/0x1B9780`), so the line is
level. The entry (0x50 B): plane point `+0x00` (corner 0), corners `+0x10..0x30`, normal data
`+0x40` - the plane normal is `normalize(-(x), 0, -(z))` (`+0x44` zeroed, `+0x4C = 1.0` in
the `jal` delay slot).

- Gate 1 `0x1B97E4`: `f = dot(n, E0-pos) * dot(n, E0-center)` (both dots with `n.y = 0`);
  `c.le.s f, 0` at `0x1B97E8`, `bc1f` at `0x1B97F0` to `0x1B9864` - a failing gate returns
  `s4 = 0` (the `daddu v0, s4` at `0x1B9864`; the `sltu` at `0x1B9860` belongs to the
  inside-quad path only).
- Gate 2 `0x1B9824`: `dir = normalize(center - pos)` (`0x1D4E90` leaves its rsqrt in `v0`,
  but the `bc1t` at `0x1B982C` runs the delay slot `daddu v0, s4` = 0 before jumping to the
  epilogue) - a line square to the normal returns 0.
- Then `0x1B7678(out, n, E0, center, pos)` (the ported `intersect`, `p` passed in `t0` via
  the delay slot at `0x1B984C`) and `0x1B74F8(entry, n, out)` (the ported `inside_quad`);
  returns `0 < result`. So the function returns only 0 or 1.

Diff tests: `fight_ai_wall_scan_1b9898` (synthetic loose-object scenes with structured walls
on the eight directions, `d = 0` walls for the gate boundary, and noise entries; whole-RAM
compare) and `fight_ai_wall_entry_1b96e8`. Noise normals keep x or z non-zero so the atan2
wrapper's unported errno path (docs/specs/sdk_libm.md) is never fed `(0, 0)`.
