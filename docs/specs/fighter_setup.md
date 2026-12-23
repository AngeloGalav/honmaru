# Fighter setup (J8.1.3, D18)

Status: **map, first pass 2026-12-09.** How the original builds a fighter object, its rig and its banks
while a fight loads. This is the init D18 ports so that the live engine can run the ported fight code
(`fight::head_aim`, `fight::body_collision`, the frame spine) on real fighters instead of the synthetic
stand-ins in `FightState`.

Markers: **verified** (command, capture or code read), **inferred**, **unknown**.

## 1. Resources drive the setup (verified, code read + `t4flow.py slots`)

- The resource-slot loader `fn 0x203E00` walks the 120 slots at `0x2C1148` (0x54 bytes each, menus.md §4).
  When a slot's data has arrived, it calls the per-slot handler `fn 0x202D78(slot)`. That path clears
  the halfword `0x356888` through `fn 0x1EF128` (ported: `flow_clear_356888`, diff test
  `flow_clear_356888`; the flag's meaning is unknown — written at `0x1EF1E4`, read at `0x1EF394`).
  The same area sets the word `0x35688C` through `fn 0x1EF420` (ported: `flow_set_35688c`, diff
  test `flow_set_35688c`; also unknown — read/cleared at `0x1EF94C`/`0x1EF95C`, read at
  `0x1EF554`/`0x1EFA50`). The handler also stores a word `0x35796C` (at `0x2036E4`), read back by
  `fn 0x202728` (ported: `flow_get_35796c`, diff test `flow_get_35796c`; meaning unknown). The
  handler's callee `fn 0x2569C0` reads the word `0x3579B4` through `fn 0x20E4B0` (ported:
  `flow_get_3579b4`, diff test `flow_get_3579b4`; set only by `fn 0x20E4B8`, meaning unknown) and
  sets `0x357434` to 1 through `fn 0x2566D8` (ported: `flow_set_357434_1`, diff test
  `flow_set_357434_1`, meaning unknown).
- The handler switches on the slot's **kind**, u16 at slot+2 (the `kind` column of `t4flow.py slots`).
  It also reads two high-RAM block address getters: `fn 0x205DF8` returns `0x5CB000` (ported:
  `block_5cb000_ptr`, diff test `block_5cb000_ptr`), `fn 0x205E08` returns `0x5CD940` (ported:
  `block_5cd940_ptr`, diff test `block_5cd940_ptr`) and its callee `fn 0x20AEC8` reads
  `fn 0x2062E0`'s `0x1B21640` (ported: `block_1b21640_ptr`, diff test `block_1b21640_ptr`); the
  buffers' purpose is unknown (**inferred**: record/ghost scratch). The handler also branches on
  `fn 0x20B730`'s word `0x1B33AE0` (ported: `flow_get_1b33ae0`, diff test `flow_get_1b33ae0`), a
  flag set and cleared by the record manager around `0x20B6D8`/`0x20B8E8` (meaning unknown).
  `fn 0x20CAB8(i)` returns `u32@(0x1B33B08 + 8·i)` — one word of the 8-byte-entry table there
  (juggle_walls.md §5.7b uses `0x20CAB8(2)` as an effect accumulator; ported: `flow_get_1b33b08`,
  diff test `flow_get_1b33b08`).
- The handler's callee `fn 0x248298` reaches `fn 0x2623C8`, which works on a block at `0x2DCDD0`
  (`0x2DD6F4`/`0x2DD6F8`/`0x2DD6FC`, 4 entries from a table at `0x32A9A0`); `fn 0x2623B8` stores an
  f32 to `0x2DD7C4` in that block (ported: `flow_set_f_2dd7c4`, diff test `flow_set_f_2dd7c4`;
  meaning unknown). Its callee `fn 0x27D830` reads the block address returned by `fn 0x27FBB0`,
  `0x1E375E0` (ported: `block_1e375e0_ptr`, diff test `block_1e375e0_ptr`; purpose unknown):
  `0x27D830(a, b)` stores `u32@0x1E375E0+0x10 = a` and `+0x14 = b`, and then — when either is 0 —
  sets word `0x63` of the `0x1CC9420` table to 1 (`0x215510`, ported), else clears `+8`
  (ported: `flow_set_1e375e0_pair`, diff test `flow_set_1e375e0_pair`; meaning unknown).
  `fn 0x27DF50(a, b)` is the same with word `0x6C` (same port and diff test).
  `fn 0x273FB0(a, b)` sets `u32@0x1E34C70 = a` and `u32@0x1E34C74 = b` (ported:
  `flow_set_1e34c70_pair`, diff test `flow_set_1e34c70_pair`; meaning unknown), and `fn 0x275998(a, b)`
  sets `u32@0x1E34D10 = a` and `u32@0x1E34D14 = b` (ported: `flow_set_1e34d10_pair`, diff test
  `flow_set_1e34d10_pair`; meaning unknown). `fn 0x274DA8(a, b)` (also under `0x248298`) sets
  `u32@0x1E34CC0 = a` and `u32@0x1E34CC4 = b` and then clears `u16@p+0x52` for each of the
  `u32@(b+0x28)` pointers at `b+0x30` (ported: `flow_set_1e34cc0_pair_clear_52`, diff test
  `flow_set_1e34cc0_pair_clear_52`; meaning unknown). `fn 0x273930(a, b)` (also under `0x248298`) is
  the same for the block at `0x1E34C20` — it sets `u32@0x1E34C20 = a`, `u32@0x1E34C24 = b`, clears those
  `u16@p+0x52`, and finally stores `u8@0x1E34C2D = 1` and `u16@0x1E34C30 = 0xFFFF` (ported:
  `flow_set_1e34c20_pair_clear_52`, diff test `flow_set_1e34c20_pair_clear_52`; meaning unknown).
  `fn 0x20E4D8` returns `0x1B349D0`, a block used by the rig-side
  `0x209868` (ported: `block_1b349d0_ptr`, diff test `block_1b349d0_ptr`; purpose unknown), and
  `fn 0x20E4E8` returns its sibling `0x1B348D0` (ported: `block_1b348d0_ptr`, diff test
  `block_1b348d0_ptr`), read by the rig functions `0x1FEF68`/`0x209348`/`0x20C730`, and
  `fn 0x20F908` returns `0x1B348E0` (+0x10 into that block; ported: `block_1b348e0_ptr`, diff test
  `block_1b348e0_ptr`). The handler also stores through `fn 0x215580`, a setter of the word
  `0x1CC9254` (ported: `flow_set_1cc9254`, diff test `flow_set_1cc9254`; meaning unknown), and
  `fn 0x2155B0` sets the sibling word `0x1CC9248` (ported: `flow_set_1cc9248`, diff test
  `flow_set_1cc9248`). `fn 0x215628` sets the global `0x356C0C` to 1 and returns 1 (ported:
  `flow_set_356c0c_1`, diff test `flow_set_356c0c_1`; meaning unknown), and `fn 0x215638` returns
  the address of the global `0x356C18` (ported: `flow_addr_356c18`, diff test `flow_addr_356c18`;
  meaning unknown). `fn 0x2167D0` stores an f32 to `0x1CC969C` (ported: `flow_set_f_1cc969c`,
  diff test `flow_set_f_1cc969c`; meaning unknown) and `fn 0x2167E0` returns that word's address
  (ported: `flow_addr_1cc969c`, diff test `flow_addr_1cc969c`), and `fn 0x2167F0` stores an f32 to
  the sibling word `0x1CC96A0` (ported: `flow_set_f_1cc96a0`, diff test `flow_set_f_1cc96a0`) and
  `fn 0x216800` returns that word's address (ported: `flow_addr_1cc96a0`, diff test
  `flow_addr_1cc96a0`). The
  handler's move walker
  `fn 0x206B50` tests the move-record byte +0x2F with `fn 0x206B40`, which returns 1 exactly when
  the byte is 1, 2 or 3 (ported: `move_2f_in_1_to_3`, diff test `move_2f_in_1_to_3`).
- For character kinds, the s16 at slot+6 is the **side**: the fighter is `u32@(0x2A9420 + 4·side)`.
  Side 99 means a model that is not a fighter, built in a separate object (`fn 0x20D660` / `0x20D670`;
  `fn 0x20D660` returns the object address `0x2C7A34` — ported: `block_2c7a34_ptr`, diff test
  `block_2c7a34_ptr`; `fn 0x20D670` returns `0x2C7A40` in the same block — ported:
  `block_2c7a40_ptr`, diff test `block_2c7a40_ptr`).
- The data pointer is slot+0x34. All the kinds of one model record point at the same load buffer (P0
  record 664 → 0x77C0C0 in `stance_a`).
- For a fighter, the handler first sets the build globals:
  - `0x39B36C` = the fighter;
  - `0x39B370` = &fighter+0xF08 (the rig pointer);
  - `0x39B374` = 13·side;
  - `0x39B378` = fighter+0xDD0;
  - `0x39B37C` = s16 fighter+0x48;
  - `0x39B368` = (side == 99).

| Kind | Source (stance_a) | Handler calls | Role |
|---|---|---|---|
| 9 | rec 1016 (stage set) | `0x1BA050`, `0x1B9DF8`, `0x251378`, `0x197A98`, `0x25B280`, `0x1BA088(fighter, slot, …)`, `0x20E168(0x2C7E08)` | fighter-object setup (inferred) |
| 0x12 (18) | model record (664 for file 57) | `0x200298(rig, data)`. Then, for a fighter: `0x1A0378(u16 f+0x40)`, and f+0xDB0 = rig+0x1E4 × gp constant. Then `0x243C18(rig)` | the **rig** from the CHRTK4 container (§2) |
| 0x13 (19) | model record | `0x202208`, `0x2000F8(&rig, slot, 13·side, f+0xDD0, data)`, `0x2001F0(rig, data)` | unknown |
| 0x14 (20) | model record | `0x244130(rig, slot)` | unknown |
| 0x15 (21) | model record | `0x245080(rig, slot, s16 f+0x48)`, `0x243BE8(rig)` | unknown |
| 0x16 (22) | model record | `0x245210(rig, slot)` | unknown |
| 0x17 (23) | model record | `0x243CA8(rig, s16 f+0x48, slot)`, `0x244090(rig)`, `0x243B80(rig)` | unknown |
| 0x18 (24) | model record | `0x1FF438(rig, data)`, `0x243AA0(rig)` | unknown |
| 0x19 (25) | moveset record (319 + 6f) | `0x205FD0(side, …)`, `0x19FA08(fighter, side, …)` | the fighter's moveset and state (inferred) |
| 26, 27, 30 | bank / model record | other handlers (not yet read) | |
| 31, 32, 33 | records 18, 20, 21 (side −1) | — | the shared body bank (18) and the hand motions (20, 21; HANDOFF "hand banks") |

## 2. The rig from CHRTK4: kind 0x12 → `0x200298(rig, data)` (verified, code read)

- `0x200298` looks up the CHRTK4 container in the data three times (`0x2000A0(i, 3, data)`, i = 0..2)
  and passes each one found to `0x200530(container, rig)`.
- `0x200530` compares the magic (`"CHRTK4 "` at 0x356990, a version string at 0x356998). It records a
  state at rig+0xB0·(rig+0x1EC)+0x208, and on state 0 calls:
  - **`0x1FFEC8(rig, c)`:**
    - rig+0x200 = c, rig+0x204 = c+0xE0 (the bone table, skeleton.md §1);
    - when rig+0x1EC == 0, it allocates the arrays (`0x1FFBC8`);
    - it relocates the container in place: c+0x70 += c, and the 2×2×5 pointer table at c+0x88 gets
      += c on its non-zero entries;
    - it patches each display list it points at (`0x2006D8`, VU1 presentation, not fight state).
  - **`0x1FFD78(rig, c)`:** fills the bone arrays from the bone table (32 bytes per bone):
    - parent pointers (bone 0's parent = rig+0x188 = fighter+0xDD0);
    - the rest-rotation table rig+0x1A0 and the table rig+0x1A4 (12 bytes per bone);
    - `0x253F50(…, bone)` per bone;
    - then rig+0x188's matrix ← identity; returns the f32 at c+0x6C in f0.
- `0x1FFBC8(rig, heap, n, tag)` clears rig+0x1BC..0x1D0 and allocates through the heap routine
  `0x213E70(heap, size, tag, align)`:

  | Size | Tag | Align |
  |---|---|---|
  | n·0x40 | tag+0x40000 | 0x40 |
  | n·0x40 | tag+0x40006 | 0x40 |
  | n·0xC | tag+0x4000C | 4 |
  | n·0xC | tag+0x40012 | 4 |
  | n·0x90 | tag+0x40018 | 0x10 |
  | 0x580 | tag+0x50000 | 0x40 |
  | 0x580 | tag+0x50006 | 0x40 |
  | 0x260 | tag+0x5000C | 0x10 |
  | 0x1E0 | tag+0x50012 | 0x10 |
  | 0xA0 | tag+0x50018 | 0x10 |

  The heap is rig+0x1D8. The bone count comes from c+0x68 (the "extra" count, skeleton.md §1).
  **Unknown:** which rig field holds each allocation (the stores are in the part of the code not yet
  read).
- In `stance_a`, P0's rig is at 0x8C13F0. Its fields (verified, RAM):
  - +0x178 = 0x70 (112 bones), +0x17C = 1 (extra count), +0x180 = 1;
  - +0x188 = fighter+0xDD0;
  - +0x18C nodes, +0x190 palette, +0x194 bind, +0x198, +0x1A0 rest rotations, +0x1A4 … +0x1B0,
    +0x1C4 … +0x1D4 (heap blocks);
  - +0x1E0 = 0x3B60, +0x1E4 = 100.0, +0x1E8 = 1, +0x1F0 = −1;
  - +0x200 / +0x204 the container and its bone table.

### 2.1 Ported (verified, 2026-12-09)

`core/fight/rig.{h,cpp}`. The heap (0x213E70) and the display-list patch (0x2006D8) go through
`RigHooks`. Diff tests in `tools/diffharness/diff_rig.cpp`, bit-exact on stance_a, mid_swing and
practice_mode:

| Original | Port | Test |
|---|---|---|
| 0x200298 | `rig_build` | `fight_rig_build`: the side's kind-0x12 slot data; variants with a missing level block, a bad magic or version, and a preset level |
| 0x200530 | `rig_load` | (through `fight_rig_build`) |
| 0x2000A0 | `record_block` | (through `fight_rig_build`) |
| 0x1FFEC8 | `rig_attach` | `fight_rig_attach` |
| 0x1FFBC8 | `rig_alloc` | `fight_rig_attach` |
| 0x1FFD78 | `rig_fill` | `fight_rig_fill` |
| 0x253F50 | `rig_link_sample` | `fight_rig_fill` |

Facts settled by the ports:
- The rig has **three level entries** of 0xB0 bytes at rig+0x200: {container, bone table, state}. The
  level is CHRTK4 block 3+i of the model record. rig+0x1EC is the level being built.
- The arrays are allocated, and rig+0x178 set, only for level 0.
- rig+0x17C = the container's extra-bone count (c+0x68).
- rig+0x1E4 = the f32 at c+0x6C (100.0 for Kazuya), returned by 0x1FFD78 in f0. The kind-0x12 handler
  then sets fighter+0xDB0 = rig+0x1E4 × a gp constant.
- Rejected containers get state 4. State 2 would hang (an infinite loop), but nothing sets it before
  the check.

### 2.2 The other model kinds (verified, ported 2026-12-09 unless marked)

Slot order in the captures: kind 0x13 runs **before** 0x12. It is what creates the rig.

- **0x13:**
  - `0x2000F8` (`rig_create`): allocates the 0x410-byte rig from heap s8 slot+8 (tag 0x4001E) and sets:
    - +0x1D8 heap, +0x1DC = 13·side;
    - +0x170/+0x174 side;
    - +0x1E0 = `0x214320(side)` (0 for side 99);
    - +0x188 = fighter+0xDD0.
  - `0x2001F0` (`rig_textures`): texture blocks 0..2 → `0x20C570(rig+0xB0·i+0x210, rig+0x1E0, block)` and
    `0x280620(0)` (presentation, hooked); rig+0x1E8 = the count; rig+0x1EC is left at 2.
- **0x12** after the rig build:
  - `0x1A0378(u16 f+0x40)` = min(id, 0x13);
  - `0x243C18` (`rig_extras_split`): the extra bones from bone 111. The leading run with tag < 1000 →
    count rig+0x180, nodes rig+0x198 = node 111. The rest → rig+0x184, nodes rig+0x19C.
- **0x18:**
  - `0x1FF438` (`rig_block9`): block 9 → rig+0x1CC, its offsets +0x34 / +0x3C relocated once (flag
    +0x10).
  - `0x243AA0` (not ported): 0x130 bytes per block-9 entry (+0x30 count) into rig+0x1D0, set up by
    `0x1FF3C0` / `0x2438A0` from bone world matrices.
- **0x17:**
  - `0x243CA8` (`rig_extras_alloc`): rig+0x1C4 = slot; rig+0x1C8 = 0x60 bytes per leading extra bone.
  - `0x244090` (not ported): per extra bone, `0x243D48` (find or add a parameter entry by tag) and
    `0x243DB8` (the bone's physics constants: angle limits in degrees → radians, damping, stiffness,
    flag bits in +0x13).
  - `0x243B80` (`rig_extras_bind`): block 9's id records → the matching extra entry's +0x4C.
- **0x14 / 0x15 / 0x16** (`0x244130`, `0x245080` + `0x243BE8`, `0x245210`): partly read.
  `0x243BE8` (ported: `rig_block9_bind_records`) runs `0x244F00` (ported: `record_key_resolve_list`):
  with table `u32@(u32@(rig+0x1BC)+0x1C + 0x30)`, each entry's key word (high/low 16-bit halves) is
  replaced with the first block-9 record (array `u32@(rig+0x1D0)`, stride 0x130, count
  `u32@(block9+0x30)`) whose `+0x124`/`+0x128` match, or 0 when none does; the return is 1
  if any entry failed, 0 if all matched, and `u32@(rig+0x1CC)` itself when `u32@(rig+0x1BC) = 0`
  (nothing bound).
- **Inferred:** 0x17/0x18 (and probably 0x14–0x16) are the hair and cloth simulation of the extra bones
  111+.
- Diff test `fight_rig_kinds`: bit-exact on stance_a, mid_swing and practice_mode.

### 2.3 The moveset: kind 0x19 → `0x19FA08` (verified, code read; ported 2026-12-09)

- **Call:** the kind-0x19 handler (and the kind-9 path in `0x1BA088`) runs it as
  `0x19FA08(f, side, h, data, ext)`, after `0x205FD0(side, h)`:
  - h = `u32@(0x1B213C0 + 4·(u16 f+0x3E + 0x24))`, the moveset buffer;
  - data = the entry at +0x26, a second record with a block directory;
  - ext = 0x39B400 (`0x205DE8`, ported: `ext_block_ptr`, diff test `ext_block_ptr`).
- **`0x205FD0`:**
  - Decompresses the side's staging buffer, 0x71E300 + 0x21980·side (`0x205FA0` — ported:
    `staging_buffer_ptr`, diff test `staging_buffer_ptr`), into h with
    `0x197CC8`. That decompressor uses a flag byte (0 ends the stream) and 2-byte matches (11-bit
    distance, 0 = 0x800; 5-bit length, 0 = 32).
  - Verified in the captures: P1's staging buffer is still resident; P0's has been cleared in
    stance_a.
- **`0x19FA08`:**
  - Always: f+0x54 = f+0x58 = f+0xB8 = h.
  - If u16 h+2 is not 0, it stops there; otherwise it sets the record up once:
    - **Header pointers:** the header's offset words become pointers from B = h+0x1A0:
      - 0x04 0x08 0x0C 0x10;
      - 0xDC 0xE4 0xEC 0xF4 0xFC;
      - 0x104 0x10C 0x114 0x11C 0x124 0x12C 0x134 0x13C 0x144 0x14C 0x154 0x15C 0x164 0x16C 0x174
        0x17C 0x184 0x18C 0x194.
      - Header +0x178 + 8i = data block i, for i = 0..4 (`0x257D48`, signed count compare).
      - f+0x4C = u16 h+0.
    - **Move records** (0x34 bytes, count +0x120, table +0x11C):
      - +0x18 → the +0xEC table (×0xC);
      - +0x0C → the +0x104 table (×0x14);
      - +0x24 → the +0x114 table (×8), and +0x20 → the +0x124 table (×2); −1 becomes 0.
      - Only while u16 h+0 < 8, the motion word +0x00 is resolved through a directory, chosen like this:
        - with bit 0x4000: data block 0;
        - with bit 0x8000: ext;
        - otherwise: the header's +0x174 table.
        - Both bits are cleared. A directory word v = `u32@(dir + 4·w + 8) >> 1` gives the pointer
          dir + 2v when v ≤ 0xEFFFFFFF.
        - +0x1C = the motion's first byte.
    - **Hand banks** (this answers part of the HANDOFF "hand banks" question):

      | Fighter field | Source |
      |---|---|
      | f+0xEBC | header +0x17C (a section of the moveset record) |
      | f+0xEC0 | data block 1 |
      | f+0xEAC / +0xEB0 | +0x184 / block 2 |
      | f+0xED4 / +0xED8 | +0x18C / block 3 |
      | f+0xEE4 / +0xEE8 | +0x194 / block 4 |

      `fn @ 0x20B160(i, ms)` does the same copy for the fighter at `u32@(0x2A9420 + 4·i)`, together
      with `+0x54/+0x58/+0xB8 = ms` (ported: `player_set_moveset`, diff test `player_set_moveset`).

      A bank is read by `fn @ 0x185650(bank, idx)` (ported: `bank_entry_u16`, diff test
      `bank_entry_u16`): `u16@bank+2` is an entry count, `u32@(bank + 4·i + 8)` (for `i = idx`, or for
      `i = 0` when `idx` is outside `[0, u16@bank+2)`) is a byte offset relative to the bank with bit 0
      ignored, and the `u16` at that address is the answer — the callers compare it against a frame
      counter, so it reads as a per-entry frame count. The answer is 0 when the bank is odd, when
      `u16@bank+4 < u16@bank+6`, or when `u16@bank+4 >= 0x101`; what those two words mean is
      **unknown**. (verified by reading; the odd-bank path cannot be exercised in the interpreter,
      which traps on the first `lhu` at `bank+2`)

    - **Tables:**
      - +0x104 and +0x10C (×0x14): +0x13 = (word 0 == 0); +4 → the +0xE4 word table.
      - +0xEC (×0xC): +0 → the words; +8 → the +0xDC table (×0x50).
      - +0x12C (×8): +4 → the +0x134 table.
      - +0xDC (×0x50): words 0..6 → the +0xF4 table (×0xC).
      - +0xF4: +8 → the +0xFC table (×2).
      - +0x154 (×0x38): words 0..9 += B.
      - +0x144 (×0x14): +0x10 → the +0x14C table.
    - **Final steps:**
      - h+0x19C = `0x1B2348(f)` (0x35B240 + 0x300·`0x1AC0C0()`).
      - In demo mode (`0x25C028`), when move 0x8020's record +0x18 is set: each move with +8 == 0,
        type (+4 >> 11 & 0x1F) 14 or 15, and +0x28 & 0x10020 == 0x20 takes move 0x8020's
        +8, +0x18 and +0x2C..0x2F. Then +0x32 = 0, +0x30 = 1, +0x31 = +0x1C >> 1.
      - u16 h+2 = 1.
- **Port:** `fight::moveset_setup` (`core/fight/moveset_setup.{h,cpp}`).
- **Test:** `fight_moveset_setup` re-runs the original decompressor to restore the raw record, then
  compares. It is bit-exact on stance_a, mid_swing and practice_mode (448 of 1000 iterations from a
  raw record, the rest on an already set-up one, with demo mode on and off).

### 2.4 Kind 9 → `0x1BA088`: side-less movesets and extra fighters (verified, code read; ported 2026-12-09)

- **Call:** `0x1BA088(f, data, data2, ext)`.
  - f is the fighter of side s16 slot+6 when `0x1B9DF8()` is non-zero, else 0.
  - data = slot+0x34 (record 1016 in stance_a).
  - data2 = `0x1B213C0[10]`.
  - ext = 0x39B400.
- **Movesets:**
  - n = u32 data (3 in stance_a) → 0x35781C.
  - For each i < n: `0x19FA08(f or a stack fighter, i+2, data block i, data2 block i, ext)`, and
    0x35EE40[i] = data block i.
  - These are the movesets with no side (inferred: the common moves). They are already set up in the
    captures.
- **Extra fighters** (only when f ≠ 0): for j < u32 0x3560E0 (0 in every capture so far), from f
  with stride 0xF20. The start entry is dd = u32 (u32 0x1B33B10)+0x4C, then 0x70 per fighter.
  - v = entry+0x64 picks the moveset set: 0 → 0, 1..9 → 1, 10..29 → 2, ≥ 30 → 3; 0 when set ≥ n.
  - f+0x54 / 0x58 / 0xB8 = that moveset.
  - f+0xEBC, EC0, EAC, EB0, ED4, ED8, EE4, EE8 = the moveset's header words +0x17C..+0x198 in order.
  - f+0x50 = v; f+0x4C = u16 moveset+0.
  - `0x259E00(f, entry+0x30)` places the fighter:
    - f+0x00, +0xE00 and +0x14 = x; f+0x08, +0xE08 and +0x14 = z. The second write to +0x14 wins, so
      +0x1C stays untouched.
    - Not in demo mode: f+0x04 = y.
    - In demo mode with f+0x4C == 6:
      - P = u32 f+0xF0C; P+0x58 = y + `0x189D18(f+0xE00)` (the floor);
      - f+0x04 = 0; f+0xE04 = P+0x58 + f32 0x355DCC;
      - then `0x199D88(f)`.
    - In demo mode otherwise: P+0x58 = 0; f+0xE04 = f+0x04 = y; then `0x199D88(f)`.
  - **Angles:** entry+0x40/+0x44/+0x48, in radians, become s16 turns at f+0x0C, f+0x0E (also +0x7E)
    and f+0x10. Each value is wrapped into [−π, π] (constants 0x355050/58), then +2π when negative,
    then ×65535 ÷ 2π, truncated. The wrap and divide constants are separate gp words (0x355054,
    0x355060, 0x355064); all equal 2π.
  - (u32 f+0xF0C)+0x54 = atan2f(−x, −z).
  - Counter 0x3560E4 += 1 when 0 < f+0x4C < 3.
- **Tail:** row 0x2B12B0 + 16·(u32 0x357D5C) → 0x3560E8, 0x3560EC, f32 0x357814, f32 0x357818;
  0x357460 = 0x357464 = 0. The getters of f32 0x357814 and 0x357818, `0x1BAE50` and `0x1BAE58`,
  are ported: `flow_get_357814` / `flow_get_357818`, diff tests of the same name. The standalone
  clearer of that pair, `fn 0x2598E8`, is ported: `flow_clear_357460_pair`, diff test
  `flow_clear_357460_pair`.
- **Port:** `fight::fighter_objects` / `fight::fighter_place` (`core/fight/fighter_init.{h,cpp}`).
- **Test:** `fight_fighter_init` uses a random start table and extra-fighter count, demo mode on and
  off, the floor path, and f = 0. It is bit-exact on stance_a, mid_swing and practice_mode.
- **Consequence for D18:** P0/P1's start positions do not come from here (the count is 0). They come
  from the round start (round_flow.md), which `FightState` already runs.

### 2.5 Which disc records a fighter loads (verified 2026-12-09, stance_a)

A character file's records come in a group around its model record M (664 for P0's Kazuya, 520 for
P1):

| Record | Content | Used as |
|---|---|---|
| M−3 | the moveset, compressed (starts `d5 00 38 01`; 61332 bytes for 661) | staging buffer → `0x205FD0` → moveset h (§2.3) |
| M−2 | a 5-block directory: block 0 the body motion bank, block 1 (about 1.8 KB) the hand bank, blocks 2–4 smaller banks | data (`0x1B213C0[id+0x26]`): f+0xEC0 = block 1, f+0xEB0 / ED8 / EE8 = blocks 2–4 |
| M−1 | the model without its second LOD blocks | (not yet seen loaded) |
| M | the full model (17 blocks, CHRTK4 levels at blocks 3–5) | kinds 0x12–0x18 |

- **Verified:**
  - P1's staging buffer is byte-identical to record 511 (= 520 − 9; record 517 = 520 − 3 is an
    identical copy). It decompresses with the §2.3 scheme into P1's moveset, whose raw +0x04 offset
    0x0D matches the relocated pointer.
  - P0's staging size (0xEF94 = 61332) is that of records 655 / 661.
- **Inferred:** each file has two identical groups (records M−9..M−6 and M−3..M). Which one is
  loaded is unknown and does not matter for the bytes.
- **`t4flow.py slots` is wrong for kind 25:** it resolves kind 25 through the resolver row (record 403
  for P0) instead of the character's group.

## 3. Plan for the port (D18)

Port bottom-up, each routine with a differential test that rebuilds from a fight capture's RAM (the
containers and banks stay resident), with the heap calls hooked so both sides get the same addresses:

1. The rig (`0x1FFBC8`, `0x1FFEC8` without the display-list patch, `0x1FFD78`, `0x253F50`).
2. The banks and the other model kinds (0x13–0x18).
3. The fighter object (kinds 9 and 0x19: `0x1BA088`, `0x19FA08`).
4. `FightState` builds its fighters through these ports instead of the synthetic fields. The renderer
   then runs `head_aim` and `body_collision` each frame.
