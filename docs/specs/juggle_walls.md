# Juggles, walls and ring-out (J4, job 8)

How a fighter's body meets the stage: the root-motion step, the body-against-stage collision (floor,
walls, ceilings), and the airborne (juggle) handling. Facts read from the raw disassembly
(`build/re/disasm.s`) with every branch target computed; each section says what is **verified** (diff
test or a traced run) and what is **inferred**.

## 1. Where it runs (verified, traced)

Traced with a whole game frame from a mid-fight memory image (`--load build/mid_fight_mem.bin@0 --call
1969F8 … --watch <P0+0xE00>`, `docs/dev/DIFF_HARNESS.md`): the only writes to P0's position word
`+0xE00` in a frame come from `fn @ 0x1833D0`, with the call stack

`0x1DEB40` (mode 4) → `0x1DFE80` → `0x19AA48` (fight frame) → `0x19A460` (movement phase) →
`0x197EE0` → `0x1833D0(fighter)`.

`fn @ 0x197EE0(flag)` (the movement phase's last fighter step, also called by `0x198DD0` with 1):

1. `0x2075F8()`. For P0 then P1: when the flag is set or `0x215E60(0x40, side)` is non-zero,
   `0x1833D0(fighter)`.
2. Replay hooks on `0x2DFBB8` (only when `u32@0x2DFBBC == 0x2DFC18`), `0x1A6270()` unless
   `0x1A8F70()`, `0x1B8C88(P0, P1)` unless `0x1A8F70()`, `0x1B9398(P0, P1)`, more replay hooks.
3. For P0 then P1 (same gate): `0x182B08(f)`, `0x193800(f+0xF08, f+0x660)`.

**`fn @ 0x1833D0(f)`, the root-motion step** (inferred roles, verified order):

1. Samples the current motion (`0x207B80`, `0x182820`, `0x1847D0` into `0x2DBA30`, `0x182CC8`), copies
   the root translation to `f+0x24..0x38` and `f+0x6C..0x74`, the root yaw through `0x1852E0`,
   `0x1844D8`, `0x251940` to `f+0x20`. `f+0xDC0` counts down to 0 unless `0x1A8F70()`.
2. When `f+0x198` is set, a second sample for the turn (`f+0xCC` scaled by `0x3980_0000`).
3. The new position: `f+0x0/+0x8` from `f+0xE00/+0xE08` minus the rotated root offset, then
   `f+0xE00 = f+0x0`, `f+0xE04 = f+0x4`, `f+0xE08 = f+0x8` (through `f+0xDD0+0x30..0x38`), plus the
   motion's per-frame delta rotated by the facing `f+0xE`/`f+0x7E`; `f+0x181 == 2` adds the vertical
   delta.
4. `f+0xE74` and `f+0xE90 > 0`: a scaled push `f+0xE7C..E84 · (f+0xE98 / f+0xE90)` (flag `0x8000000`
   in the move record's `+0x28` clears it); with that flag, `f+0xE64 = f+0x4 − floor(f+0x0)`.
5. `0x183170(f)`.

**`fn @ 0x183170(f)`**: evaluates the skeleton (22 bones of 0x90 bytes at `skel+0x18C`, `0x182D28`,
`0x18D9E0`, `0x183B88`, `0x1842F8`, `0x2586A8`, the `f+0xE74` blend with `0x1D4DD8`…), then
`0x1D5990` per bone unless `0x1A8F70()`, then `0x18B5E8(f)`, `0x1B8798(f)` unless `0x1A8F70()`,
and **`0x187808(f)`, the body-against-stage collision** (7.9 KB; it calls the floor query 13 times,
`0x18A228` and `0x18AC68` twice each, `0x1873B8` six times, `0x186D78` four times). Then replay and
`0x251E30(side, skeleton)`.

The `0x182000–0x18C000` code is therefore the fighter body and stage module, not a camera.

## 2. Stage queries used by the collision

The floor query `0x189D18` and the layer query `0x18A750` are in `stage_floor.md`.

### 2.1 `fn @ 0x18A228(point, layer)`: highest surface of a layer (verified)

The walk of `0x18A750` (the cells of layer `n` from `0x213F98(n)`, the circle gates, count 1 / ≥ 2,
the 0.1 % fan-area test and the plane height), keeping the **highest** height.

- Start value: `f32@0x356BEC` (−max float), read on every call before the collision test.
- Collision off (`u32@0x356C08 ≠ 0`): return 0.0.
- Tolerance `f32@0x3554DC` = 0.001.

Port `t4r::fight::stage_layer_max_height`; diff test `fight_stage_layer_max_height` (3000 synthetic
layers, 0 mismatches, 2026-12-05).

### 2.2 `fn @ 0x18AC68(out, point, mask)`: highest or lowest surface of the masked objects (verified)

Walks the collision objects of the list at `u32@0x3579D8` (getter `0x213F80`): `+0x30` s32 count,
`+0x34` the first object. An object is laid out like a floor cell except that `+0x10` holds its
**flags** and `+0x18` its **byte size** (the next object is `object + size`).

1. `high = f32@0x356BF8` (−max), `low = f32@0x356BF4` (+max), both flag words 0.
2. Collision off: `u32@out = 0` when `out ≠ 0`; then `mask & 0x1B001` → return 0.0; `mask & 0x4002` →
   return `low`; otherwise the walk below runs anyway.
3. For each object whose `flags & mask ≠ 0` and whose circle contains the point: count 1 → the polygon
   at `+0x20` without its own circle; count ≥ 2 → each polygon with its own circle; count ≤ 0 →
   nothing. For each polygon that contains the point, with height h: `h > high` → `high = h`, high
   flags = the object's flags; then (independently) `h < low` → `low = h`, low flags = the object's
   flags.
4. `mask & 0x1B001` → `u32@out = high flags` (when `out ≠ 0`), return `high`; else `u32@out = low
   flags`, return `low`.

The flag bits the setup sorts objects by (`0x213FB0`): `0x1`, `0x1000`, `0x2000`, `0x8000`, `0x10000`,
`0x2`, `0x4000` (seven layer lists at `0x1B3D770`). Their meanings (floor, wall, ceiling…) are
**unknown** yet.

Port `t4r::fight::stage_object_height`; diff test `fight_stage_object_height` (4000 synthetic object
lists, height and `out` checked, 0 mismatches, 2026-12-05; the mask constants and the flag bookkeeping
were mutation-checked).

## 3. To do

- `0x1873B8` (1.1 KB), `0x186D78` (1.6 KB), `0x18B5E8`, then `0x187808` (the body collision).
- The airborne (juggle) state: the launch arc `0x1B1550` is ported (`move_setup.md`); the air-time
  fields `f+0x2EC..0x308` (height correction `0x1AF0F8`) and the per-frame motion `0x1AF168` remain.
- Ring-out: Tekken 4 stages are closed by walls; whether any out-of-bounds rule exists is **unknown**.
