# CPU AI: entry chain, state block, queue (verified 2026-12-04; porting in src/fight/ai.*)

Facts transcribed from the raw disassembly. The AI synthesises a virtual pad word for the CPU
fighter: the per-fighter input glue `fn @ 0x19F200` calls `fn @ 0x1C3A08` instead of reading a
pad when `lbu fighter+0x19D` selects CPU, and feeds the resulting `state`/`edge` words to the
input writer `fn @ 0x19DA48` (docs/specs/requirements.md §4.1).

Status: entry chain, state block, action queue and the small leaves verified; the core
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
| 0x04 | u32 | frame counter: `++` when `lh self+0x94 == AI+0x3C`, else that value is copied to `AI+0x3C` (`0x1C3E60`) |
| 0x06 | u16 | the synthesised button word; the leaves write it, the wrapper reads it |
| 0x08 | u16 | last frame's button word (edge = `new & (new ^ prev)`) |
| 0x3C | u32 | copy of `lh self+0x94` (`0x1C3E60`) |
| 0x40 | u32 | cleared every frame (`0x1C3E60`) |
| 0x64, 0x68 | s32 | gates of `0x1D0C38` (below) |
| 0x78, 0x84, 0x8C, 0x298 | - | read by the behaviour leaves (`0x1CD268`, `0x1D3468`); meaning unknown |
| 0xA4 | s32 | action-queue count (below) |
| 0xA8 | s32 | fired count: `0x1CA168` adds its count; `0x1CB720` picks `idx < this` |
| 0x268, 0x26C | u32, s32 | timer pair of `0x1D34C0` (below) |
| 0x31C..0x330 | - | snapshot: `self+0xC0` struct words `+8`, `+4`, `lhu +8` -> `0x31C/0x320/0x324`; same from `context+0xC0` -> `0x328/0x32C`, and `0x330 = fn @ 0x1B9898(lhu [context+0xC0]+8)` (`0x1C3E60`) |
| 0x3CC..0x426 | - | per-frame scratch, zeroed/scanned by `0x1C3E60` |

## Action queue at `0x365CE0` (verified)

12-byte entries: `+0` u16 fired flag (0 = pending), `+4` u32 payload, `+8` pointer.

- `fn @ 0x1CA168(cb)`: `n = AI+0xA4`; for each entry `i` in `[0, n)`: if `lhu entry+0 == 0` and
  `cb(entry, AI)` != 0 -> `entry+0 = 1`, count++. Then `AI+0xA8 += count`; return count.
- `fn @ 0x1CB720()` (decoded, not yet ported): if `AI+0xA8 <= 0` return -1. Else
  `state = 0x3569D8`, `0x3569D8 = state*5 + 3`, `r = (fn @ 0x2A2538() + state) & 0x7FFF`,
  `p = AI+0xA8 * r` (32-bit mult), `p = p >= 0 ? p : p + 0x7FFF`, `idx = fn @ 0x1CB650(p >> 15)`.
  If `idx < 0` return idx. Entry `e = 0x365CE0 + 12*idx`: `fn @ 0x1C4548(lhu [e+8]+0, lhu [e+8]+2,
  lw e+4)`, then `fn @ 0x1CB5B0(lw e+4, 1)`; return idx.

## Small leaves (verified, ported in src/fight/ai.*)

- `fn @ 0x1C3E28()` -> 0 unless `lw self+0x6D0 == 1`; else `1` when `lw 0x35601C % 24 == 0`
  (unsigned div, `movn` on the remainder), else 0.
- `fn @ 0x1C46C0()` -> `lw self+0x334 > 0` (unsigned) ? 1 : 0.
- `fn @ 0x1D0C38()`: if `AI+0x68 >= 0` -> `AI.h6 = 0x4000`; else if `AI+0x64 < 0` -> `AI.h6 = 0`;
  else `AI.h6 = AI.h8 & 0xF000`. Always returns 1.
- `fn @ 0x1D34C0()` (decoded, not yet ported - needs `0x1CD1A8`): if `AI+0x268 == 0` return 0;
  `t = --AI+0x26C`; if `t != -1`: return 0, but when `t < 0` also `AI+0x268 = 0` and return 1.
  When `t == -1`: `r = fn @ 0x1CD1A8()`; `r == 0` -> return 0; else `AI.h6 = r`; if `r < 0`
  `AI+0x268 = 0` and return 1, else return 0.

## AI core `fn @ 0x1C3E60(context)` (1528 B, mapping in progress)

Verified opening: `AI+0x84 = 0`; the `AI+0x3C`/`AI+0x04` counter rule and the `+0x31C..0x330`
snapshot above; then zeroes `AI+0x40C/0x410` and halfwords `0x418..0x426` and scans the word
array at `AI+0x3CC` for the first nonzero entry. Its 28 callees: `0x1B9898`, `0x1C3A28`,
`0x1C3E28`, `0x1C46C0`, `0x1C46D0`, `0x1C5F68`, `0x1C6200`, `0x1CBF50`, `0x1CD268`, `0x1CDF00`,
`0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1CFEE0`, `0x1D0028`, `0x1D05F0`, `0x1D0C38`, `0x1D0C70`,
`0x1D0DD0`, `0x1D1F08`, `0x1D2190`, `0x1D2860`, `0x1D2958`, `0x1D2CC8`, `0x1D3468`, `0x1D34C0`,
`0x1D35C0`, `0x25C028`.

Related entry points elsewhere: `fn @ 0x1C3920 -> 0x1C3478` (1188 B) is called from the
per-fighter step `fn @ 0x198DD0`; `fn @ 0x1C3A08` is also called from `fn @ 0x19F200` only.
The behaviour leaves call `fn @ 0x1CA168` (queue scan, callback arg) and `fn @ 0x1CB720`
(queue pick) - e.g. `0x1CD268`, `0x1D3468`.
