# The resource loader (DATA.BIN records into RAM)

Status: **verified** 2026-12-18 from listings (`build/re/disasm.s`, `docker/ghidra.sh decompile`) and the
main_menu capture, unless a line says otherwise. Facts only; the port is `src/fight/loader.{h,cpp}`, the diff
tests `tools/diffharness/diff_loader.cpp`.

Every screen and the fight get their DATA.BIN records through **resource slots**. A screen requests a slot
(record kind + file number + destination); the servicer `0x203E00` (main loop step 9, main_loop.md) resolves
the record, queues a read, waits for it, runs the slot kind's post-load hook and marks the slot loaded. Screens
poll `0x201A88(slot)` (loaded) in their setup sub-states (menus.md §3.2 sub 1, §8 sub 1).

Three layers:

1. the slot table `0x2C1148` and its small routines (§2);
2. the servicer `0x203E00` and the post-load hooks `0x202D78` / `0x203978` (§3);
3. the read queue `0x1CC8800`, its pump `0x214CB8` (loop tail, main_loop.md step 11) and, below it, the
   IOP sector read (§4).

The native engine keeps layers 1–3 as the original's and replaces only the IOP call under the pump (§4.4).

## 1. Record numbers

`0x196F98(file, kind)` returns the index **row**; the record is row − 1 (modes.md §6). The index is at
`0x313380 + 16·row`: +0 sector (from the start of DATA.BIN), +4 size, +8 checksum, +0xC u16 row, +0xE s16
key (−1: the record is stored plain; data_bin.md). The resolver table `0x309760` has 71 rows of
`{s32 a, s32 read type, s32 type, s32 self}`:

| type | row |
| --- | --- |
| 0 | a + file |
| 1 | 0x3E0 + a + 4·file |
| 2 | 0x140 + a + 6·file; game kind 7 or 9 with kind 0x13: 0x142 + 6·file; game kind 9 with kind 0x19 / 0x1A: 0x118 + (0 / 1) + 2·f, where f = 0x12 for file 0x1F, 0x13 for file 0x22, else file / 4 (signed) |
| 3 | 0x77 + a + 3·file |
| 4 / 5 / 6 | 0x456 / 0x44E / 0x44C + a + file |
| other | 0 |

Kind 5 with file 100, 0x65, 0x67 gives rows 0x72, 0x73, 0x74 before the table is read.

The **read type** (the table's second word) is 0 for every kind but 5 → 2, 28 → 2, 29 → 3, 35 → 2,
36 → 7, 60 → 3 (verified, `build/scratch`-style dump of `0x309760`).

## 2. Slots

### 2.1 The slot record (0x54 bytes, 120 of them at `0x2C1148`)

| Off | Type | Meaning |
| --- | --- | --- |
| +0x00 | s16 | slot number |
| +0x02 | s16 | record kind (resolver row) |
| +0x04 | s16 | buffer id: `0x205CE8(id)` is the slot's buffer (u32 `0x1B213C0 + 4·id`); −1 none |
| +0x06 | s16 | owner (fighter 0/1, or 99) |
| +0x08 | s8 | setup group for `0x202208` (−1 none) |
| +0x09, +0x0A | s8 | per-kind arguments |
| +0x0C | s32 | file number of the request |
| +0x10 | s32 | id loaded (−1 after a reset) |
| +0x14 | s32 | id requested |
| +0x18 | s32 | request pending |
| +0x1C | s32 | **status**: 0 requested, 1 reading, 2 read, 3 loaded, 4 empty |
| +0x20 | s32 | read stage: 0 idle, 1 issued, 2 read, 3 done, 4 reset |
| +0x24 | s32 | parent slot whose read fills this one; 0x79 = none (the slot reads for itself) |
| +0x28 | s32 | parent whose record holds this slot's block (0x79 none) |
| +0x2C | s32 | cleared by a request and a reset |
| +0x30 | u32 | destination loaded |
| +0x34 | u32 | destination requested |
| +0x38 | u32 | read request (an entry of `0x1CC8800`) |
| +0x3C | s32 | bytes read |
| +0x40 | u32 | dependency list: s16 slot numbers |
| +0x44 | s32 | its length |
| +0x48 | s32 | a cancel is waiting for the read to end |
| +0x4C | s32 | request again after the cancel |
| +0x50 | s32 | the read's result (1 good, −3, −4 bad checksum) |

The image holds only +0..+0xA; the rest is set at boot by `0x203A50` and by requests.

### 2.2 The routines

- `0x2019A0(S)` reset: +0x20 = 4, +0x10 = −1, +0x3C = 0, +0x18 = 0, +0x2C = 0, +0x30 = 0, +0x1C = 4.
- `0x2019C8(a, b)`: slot a + b: +0x18 = 0, +0x1C = 4.
- `0x2019F8(slot)` cancel: when +0x20 = 1 and +0x24 = 0x79, `0x214BA8(+0x38)` and +0x48 = 1. Else the
  reset, and when +0x4C ≠ 0: +0x20 = 4, +0x18 = 1, +0x4C = 0, +0x1C = 0 (requested again).
- `0x201A88(slot)`: +0x1C = 3. `0x201AB0(slot)`: +0x1C = 3.
- `0x201AD0(slot, file, id, dest)` **request**: +0x18 = 1, +0x0C = file, +0x14 = id, +0x1C = 0, +0x34 = dest
  (or, with a parent, the parent's +0x34), +0x2C = 0.
- `0x201B68(slot)`: +0x48 = 0 and +0x1C ∈ {3, 4}. `0x201BA0()`: all 120 slots pass `0x201B68`.
- `0x201BE8(slot, S)` release: nothing when `0x201B68(slot)`. Otherwise r = 1, or by kind 0x1A
  `0x20B110(+6)`, 0x19 `0x20B0C0(+6)`, 0x1C / 0x1D `0x20B6D0(+6)`; when r = 1: `0x2019F8(slot)`, +0x4C = 0,
  +0x1C = 4, +0x18 = 0, +0x20 = 0.
- `0x201CF8(slot, S)`: loaded → `0x2019C8(slot, 0)`; else `0x201BE8`. `0x201D48()`: `0x201BE8` on all.
- `0x201D98(S)`: 1 when each dependency is loaded and `0x2154F0(dep)` is 0. `0x201E68(S)`: 1 when each is
  loaded.
- `0x201E38(slot, a, b)`: +0x1C = 3, +0x10 = a, +0x30 = b, +0x20 = 3 (loaded without a read).
- `0x201EF0(S)`: +0x1C = 3, +0x30 = +0x34, +0x10 = +0x14, +0x18 = 0, +0x20 = 3.
- Lists of slot numbers ended by 0x7B, each number plus a base: `0x201F18` all loaded, `0x201F88` release
  each (`0x201CF8`), `0x202000(list, b)` `0x2019C8` each, `0x202060` `0x215528` each, `0x2020C0` all
  `0x201B68`, `0x202130(list, base, file, id)` request each, dest `0x205CE8(+4)` for a slot without a
  parent, else 0.

### 2.3 Boot: `0x203A50` (from `0x229B90`)

1. Every slot: the reset, +0x48 = +0x40 = +0x44 = 0.
2. Dependency lists: from `0x311610`, per slot: skip one u16, the list starts there and runs to a −1
   (+0x40 = its start, +0x44 = its length), skip the −1.
3. Every +0x24 and +0x28 = 0x79; `0x39B248[0..70]` = −1.
4. `0x39B248` (the block of the parent's record that a kind's data is, by kind): 0→8, 1→9, 2→3, 3→10,
   4→7, 6→2, 7→1, 8→0, 11→12, 12→13, 13→14, 14→6, 15→4, 16→5, 17→11, 18→3, 19→0, 20→13, 21→12,
   22→15, 23→14, 24→9, 27→16, 30→6.
5. Parents: slot 0 has +0x28 = 0, slots 1–14 read through slot 0 (+0x24 = +0x28 = 0). For p = 0, 1, slot
   20 + 13p has +0x28 = itself, and slots 21–28 + 13p read through it. Slot 46 has +0x28 = 46, slots 47–54
   read through it.

Verified against the main_menu capture's table (every link and `0x39B248` entry) and by `loader_init`.

## 3. The servicer `0x203E00`

For each slot u (S its record, P = S or its parent by +0x24):

- **+0x48 ≠ 0 (cancelling):** r = `0x2152E0(+0x38)`. Unless r is 1, 2 or −4, wait. Then `0x214B50(+0x38)`,
  +0x38 = 0. With +0x4C = 0: keep +0x1C and +0x18, reset; when the kept status was not 1, put both back.
  With +0x4C ≠ 0: +0x1C = 0, +0x20 = 4. Then +0x48 = 0.
- **+0x18 = 0:** nothing.
- **status 0:** when +0x20 = 3, +0x30 = +0x34, +0x10 = +0x14 and the kind is not 0x1C / 0x1D, the record is
  still in place: `0x203978(S)`, +0x1C = 3, +0x18 = 0. Else +0x4C = 0; when P's +0x20 = 1 (the parent is
  reading): +0x4C = 1 and `0x2019F8(u)`. Else +0x20 = 0, and a slot without a parent queues (u,
  `0x196F98(+0xC, kind)`); +0x1C = 1.
- **status 1:** +0x20 = 1. Without a parent wait for `0x2152E0(+0x38)` ≠ 0, then +0x3C = `0x215358(+0x38)`;
  with one wait for P's status ≥ 2, then +0x3C = P's +0x3C. +0x1C = 2. Without a parent: +0x50 =
  `0x2152E0(+0x38)`, `0x214B50(+0x38)`; on −4, +0x20 = 2 and +0x1C = 0 (read again). +0x20 = 2, then as
  status 2 without its first step.
- **status 2:** +0x20 = 2. When `0x201E68(S)`: `0x215510(u, 0)`; without a parent and +0x50 = −3:
  `0x215510(u, 6)` and stop. (With a parent and +0x3C > 0, +0x3C = P's +0x3C.) `0x202D78(S)`, +0x10 = +0x14,
  +0x30 = +0x34, +0x18 = 0, +0x20 = 3, **+0x1C = 3**.

After the loop the queue (on the stack) is sorted by row, ascending (`0x22B5D0(q, n, 1)`, an insertion sort
on unsigned keys), and for each: +0x38 = `0x197160(+0x34, +0xC, kind, s8 +9)`, +0x20 = 1, and for u < 15
the word `0x3569AC` = 0.

`0x197160(dest, file, kind)` = `0x214A70(0x196F98(file, kind), dest, 0x205C10(kind), 0, read type)`.
`0x205C10(kind)` reads a per-kind word from `0x312018` in modes 1, 2, 3, 5, 0xD; in mode 4 from `0x311DD8`
(game kind 7) or `0x311EF8` (9); else `0x311CB8`.

### 3.4 The post-load hook `0x202D78(S)`

c = +0x3C (on its stack). When c > 0: data = `0x202CE8(&c, S)` (the slot's +0x34, or, when `0x39B248[kind]`
≠ −1, that block of the +0x28 parent's record, and c becomes the block's size by `0x257D78`). Kinds 0x1C /
0x1D with c = 0 take c = 1. A slot with a parent calls `0x205CD0(+4, data)` (its buffer id points at the data).

With c < 1 only kinds 1, 2 (`0x215580(0)` first), 0x26, 0x27, 0x28/0x3F–0x41, 0x3D, 0x3E, 0x46 run, with
data 0. With c ≥ 1, by kind (jump table `0x3112B0`):

| Kind | Call |
| --- | --- |
| 0 | `0x20F6B8(data)` |
| 1, 2 | `0x20A228(data, s8 +0xA, kind)` |
| 3 | `0x214240(data)` |
| 4 | `0x39B230[s8 +8]` = 0, `0x202208(S)`, `0x20E610(data)`, `0x3569AC` = data, `0x35796C` = `0x20E518(data)` |
| 5 | `0x224E28(2, +0x14, +0x34)` |
| 6 / 7 / 8 | `0x206B50` / `0x2569C0` / `0x256BE0` (data) |
| 0xC / 0xD | `0x25DAB0` / `0x25DAD8` (S, data) |
| 0xE–0x10 | `0x20CB18(data, s8 +9, kind)`; when s8 +9 = 2: `0x209348`, `0x20CBE8`, `0x20AEC8` |
| 0x11 | `0x2341A8(data)` |
| 0x1B | when +6 ≠ 99: `0x23A500(fighter[+6], data)` |
| 0x1C | `0x224E28(+6 + 3, +0x14, +0x34)`; when `0x20B730()`: `0x224E28(4, …)`, `0x201EF0(0x2C1F10)` |
| 0x1D | `0x224EF8(+6 + 2, +0x14, +0x34)`; when `0x20B730()`: `0x224EF8(3, …)`, `0x201EF0(0x2C1F64)` |
| 0x22 | `0x20D850(data)` |
| 0x23 | `0x224E28(0, +0x14, +0x34)`, `0x224EF8(0, 0, 0)` |
| 0x25 | `0x214548(0)`, `0x23A3E0(+0x34)` |
| 0x26 | `0x1DC3A8(data)` = 0 → r = `0x2142D0(0xC)`, r ≠ −1 → `0x1DC508(r, 0x100)`; else `0x215510(0x3F, 1)` |
| 0x27 | `0x2484D8(s8 +9, data)` |
| 0x28, 0x3F, 0x40, 0x41 | `0x248298(S, data)`: **the 2D layout builder** (§5.1) |
| 0x29 | `0x1EF128()` |
| 0x30 | `0x1F7A70()` |
| 0x3C | `0x224EF8(1, +0x14, 1)` |
| 0x3D / 0x3E | `0x2495B8` / `0x249808` (data) |
| 0x44 | `0x213890(data)` |
| 0x46 | `0x1FECD0(data)` |
| 9, 0x12–0x18, 0x19, 0x1E, 0x20 | fighter set-ups (through `0x2A9420[+6]`, or the demo fighter for 99) |
| other | nothing |

The port handles every kind but the fighter ones in the last-but-one row; for those it declines and the
original runs (PORTING_CHECKLIST §1). They are the fight's, not the front end's.

`0x203978(S)` (the record was still in place): c = +0x3C; when c > 0, `0x202CE8(&c, S)`, and when still
c > 0, by kind: 0 `0x20F7F0()`, 1–2 `0x20AB20(s8 +0xA)`, 0xE–0x10 `0x20CAD0(s8 +9)` then, when s8 +9 = 2,
`0x20CD78()`. Otherwise kind 2 calls `0x215580(0)`.

## 4. The read queue

### 4.1 Requests (48 × 0x28 at `0x1CC8800`)

+0 result, +4 state (0 free, 1 queued, 2 reading, 3, 4 done, 5 cancelled before issue), +8 read type, +0xC
row, +0x10 destination, +0x14 size (0: the record's), +0x18 id `0xCD00 + i`, +0x1C bytes read, +0x20 cap
(`0x205C10`), +0x24 −1. The queue `0x1CC8F80` holds 48 request pointers in issue order; `0x1CC9040` counts
requests in use; `0x1CC904C` is set while a sector read is in flight.

- `0x214958()` (boot, from `0x229968`): every request free with its id and +0x24 = −1, the queue empty, the
  counters and the busy flag 0, then the IOP calls `0x2227F8(0..2, …)` and `0x228EA0(0/2/3, 0x1B3D800 /
  0x1C1E800 / 0x1C73800)`, and `0x1CC9058` = 1.
- `0x214A70(row, dest, cap, size, type)` (type in t0): the first free request (none: request 0 at address
  0, as the original). For type < 8 other than 1 and 5: +8 = type, +0x10, +0x14, +0x20. Then +0xC = row,
  state 1, appended to the queue, count + 1.
- `0x2152E0(r)`: state 0 → −1; state 4 → the result, except −12..−10 → 0; state 5 → 2; else 0.
- `0x215358(r)`: +0x1C. `0x214B50(r)`: in state 4 or 5, state 0, result −10, count − 1.
- `0x214BA8(r)`: state 1 → 5. State 2 → the IOP abort `0x223400(sector, m)` with m by type (0 → 0, 2 → 6,
  3 → 10, 5 → 8, 6 → 9; type 4 → `0x223400(0xDEC20, 7)`).

### 4.2 The pump `0x214CB8`, once per frame

1. Tidy: queue entries whose request is free or done are cleared; then each gap is filled with the next
   non-empty entry (entries 0–46).
2. The head request, if any. busy = `0x1CC904C` ≠ 0 and `0x228E50()` = 0 (the IOP has not finished).
   - State 0, 4, 5: result 2, state 4.
   - State 1: unless busy, issue it. When the record's size is 0 and the type is not 8 or 9: +0x1C = 0,
     result −2, and the check below runs at once. Else n = +0x14, or the record's size when +0x14 < 1;
     `0x280620(0)`; by type: 0 → mode 0; 2 → mode 6; 3 and 7 → +0x10 is a buffer selector (0 →
     `0x1B3D800`, 1 → `0x205CE8(0x13)` with `0x228EA0(1, it)` when `0x1CC9058` = 1, 2 → `0x1C1E800`, 3 →
     `0x1C73800`, other → 0), mode 0; 4 → mode 7; each of these after `0x228E60(0)`. Then busy flag = 1,
     **`0x223360(sector, +0x10, n, mode)`**, +0x1C = n. Other types read nothing. State 2.
   - State 2: result −3..−1 → state 4. Unless busy, the check.
   - State 3: busy flag 0, state 4, result 2.
   - **The check** (types 0, 1, 10; other types pass): with key ≥ 0 the first min(size/4, 1024) words of
     the destination become `~w + key`; then the sum of size/4 words must equal the row's checksum. Busy
     flag 0, state 4, result 1 (good) or −4.
3. Tidy again.

### 4.3 What the EE sees

After a type-0 read, the destination holds the record **decoded** (the pump undoes the key on the EE side):
compared against the main_menu capture, every loaded front-end slot (57–119) matches the decoded record
except where its hook rewrote it afterwards (verified with a scratch script comparing `+0x34` against the
disc). Types 2 and 4 read to the IOP (sound banks; slot 60 kind 35 has destination 0x5010, slot 61 kind 36
0 → buffer 0x1B3D800 by type 7).

### 4.4 The native engine

Only `0x223360` (sector read to EE or IOP memory), `0x228E50` (IOP done), `0x228E60`, `0x280620` (cache
flush), `0x228EA0`, `0x2227F8` and `0x223400` are not ported. The engine answers mode 0 by copying the
record's raw sectors into RAM at the destination at once and reports the IOP done; the ported pump then
decodes and checks them as the original does. Modes 6 and 7 (IOP memory) write nothing to EE RAM. A read
therefore takes two pump frames instead of the disc's many; screens wait on the slot status, so only their
waiting time changes.

## 5. The front end's setup after a load

### 5.1 The 2D layout record `0x248298(S, data)` (kinds 0x28, 0x3F–0x41)

The record holds a TIM2 set at data + u32 [data + 4] and a layout (layout2d.md §1.1) at data + u32
[data + 0xC]. In order:

1. `0x2480C8()`, the layout camera. Once (word `0x357374` = 0, then 1): f = 320 / `tanf`(f32
   `0x355A74`) to `0x357AE0` (`0x297C20` is the SDK `tanf`). Every time: `0x235810(0x1CE5060; f)` and
   `0x1D5EE0(0x1CE50A0; f, 1.0, [0x355A7C], 2048, 2048, 0, [0x355A80], 200)` with the ninth float, [0x355A78],
   at the caller's stack +0.
2. For each picture i < u16 [tim2 + 6]: `0x1DCC00(0x1EE2D0(tim2, i))` (picture packing, already ported).
3. s16 id = S+0; `0x235850(L, tim2)` relocates the layout:
   - every object pointer L+0x30 + 4i (i < u32 L+0x28, re-read after each) and L+0x2C become L + offset;
   - then `0x236EE8(obj, L, tim2)` for each object, counting down from the last count read.
   `0x236EE8`: s16 +0x52 = 1 (shown), f32 +0x5C = 1.0, s16 +0x50 = 0; +8 (parent) = 0 when negative,
   else the relocated pointer of object +8. Then for each of s32 +0xC groups g (the first at obj+0x60):
   g+4 = g + 0x10 (the group's primitives), g+8 = g + its offset; each of s32 g+0xC primitives p (16
   bytes): p+8 = u32 L+0x2C + 32·p[0] + 0x10, p+0xC = `0x1EE2D0(tim2, p+4)`. The next group: from the
   relocated g+8, skip s32 g+0 blocks of 16·[+4] + 0x30 bytes.
4. By id: 0x4A `0x2623C8(L)`, `0x249E78(L)`; 99 `0x27D830`; 100 `0x273930`; 0x65 `0x273FB0`; 0x66 `0x274DA8`;
   0x67 `0x276658`; 0x68 `0x275998`; 0x69 `0x277620`; 0x6A `0x277F10`; 0x6B `0x26F468`, `0x272908`; 0x6C
   `0x27DF50`, `0x26D3B0`, `0x24E338(L)`, `0x262470(L)`; 0x6D `0x24D1E8(L)`; 0x6F word `0x357370` = L. The
   two-argument calls take (tim2, L).

### 5.2 The options pages

The page hooks 0x273FB0, 0x274DA8, 0x276658, 0x275998 and 0x277620 were ported before
(fighter_setup.md, menus.md). They store (tim2, L) in the page's block and hide its objects.

`0x277F10(tim2, L)`, page 6 (MEMORY CARD), sorts its objects into six lists. The lists are at
`0x1E34E00 + 0x4F0·k`, each with u32 +0x28 count and +0x30 [300] pointers. Steps:

1. Every count is zeroed. Word `0x1E36B98` = tim2, `0x1E36B9C` = L.
2. Each object goes by its s32 id at +0x54, tested in this order:

   | id | list |
   | --- | --- |
   | 7, 0x7E7, 0x78–0x125, 0x2774–0x2856, 10000–10003 | 0 |
   | > 49999 | 5 |
   | > 39999 | 4 |
   | 0x7535, 0x1838–0x206B | 3 |
   | 0x4E25, 0x1004–0x1837 | 2 |
   | 5 | 1 |
   | 2000–4099 | 0 if id % 100 < 40, else 1 |
   | any other | none |

   An object is appended only while its list's count < 300.
3. Word `0x357C80` = the largest count (unsigned). Words `0x3576CC`, `0x3576D8`, `0x3576E0` and
   `0x3576E4` = 0.

The options sub 0 calls `0x27DCA0`, which is `0x201AD0(100, 4, 4, 0x205CE8(0x4D))`, and `0x27DCF0`, which
does the same for slots 0x65 + k with files and ids 5 + k and buffer 0x4E + k, for k = 0..5. `0x27DDB0`
returns 1 when slots 0x65–0x6A are all loaded, checking them in order.

### 5.3 The main menu's sub 0 helpers

- `0x27D7B0` = `0x201AD0(99, 0, 0, 0x205CE8(0x4C))`.
- `0x27D800`: with b = `0x27FBB0()`, b+8 = 1, b+0 = 0, b+0xC = 0.
- `0x250C38`: words `0x1CE6610`, +4, +8, +0xC, +0x10 = 0, bytes +0x14, +0x15, +0x16 = 0, then `0x251690`,
  which does the same at `0x2D8790`.
- `0x27CF70`: word `0x357724` = 0.
- `0x197550(v)`: word `0x35600C` = v.
- `0x22A980(v)`: byte `0x1CCAFB6` = v.

Verified by `front_layout_build` (layout records from the disc, on the main_menu and options_menu captures)
and `front_requests`. 12 of 13 hand mutants are killed (`build/scratch/mut_front.py`). The survivor changes the walk from
one group to the next. It cannot show with the game's records, which give every object exactly one group
with sub-blocks (checked on the options_menu capture), so the walk's result is never used. The records'
parent indices are all −1; the test gives some objects parents.

## 6. Tests

`tools/diffharness/diff_loader.cpp`, any capture (`T4R_FIGHT_STATE`; run on main_menu):

| Test | Routines |
| --- | --- |
| `loader_row` | `0x196F98` (every kind, game kind, special file), `0x205C10` |
| `loader_init` | `0x203A50` from a scrambled table |
| `loader_slots` | `0x2019A0` … `0x202130` |
| `loader_requests` | `0x214A70`, `0x2152E0`, `0x215358`, `0x214B50`, `0x214BA8` |
| `loader_pump` | `0x214CB8` with a scripted sector read whose checksum passes or fails |
| `loader_service` | `0x203E00` on the quiet front-end slots (hooks that do nothing) in every state |
| `loader_hooks` | `0x202D78`, `0x203978` for every handled kind, their callees logged by stubs |
| `front_layout_build` | `0x248298`, `0x235850`, `0x2480C8`, `0x277F10` (§5) |
| `front_requests` | §5.2–5.3's requests and setters |
