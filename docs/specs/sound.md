# Sound: banks, samples, streams and the SPU2 voices (J5)

How Tekken 4 stores and plays its sound, from the disc, the program `SLUS_203.28` and a PCSX2 save of a fight
(`saves/ko_match1`, the Kazuya vs King KO on the beach stage of `water.md`). Facts only. Each statement is
marked **verified** (with the command), **inferred** or **unknown**.

Tool: `tools/sound/t4snd.py` (banks, sample WAVs, SPU2 voices, stream rings). Every number below comes from it
or from the scratch commands given. Outputs go to `build/` (they are game data).

## 1. Summary

- Sound effects and voices are **headerless PS-ADPCM banks** stored as raw DATA.BIN records. Their sample tables
  are **not on the disc next to the data**: they are static tables in the program (§3). (verified)
- Music is three raw, headerless **stereo PS-ADPCM streams** (records 276–278, 0x200-byte L/R interleave,
  44.1 kHz) streamed into two SPU2 voices. (verified, §5)
- The EE talks to an IOP driver over **SIF RPC on client `0x01CCA440`**: a per-frame byte-coded command stream
  (RPC `0x100`), disc reads (RPC `0x200`) and a few other commands (§6). (verified by reading)
- ko_match1's music is record 278 at byte offset ≈ `0x2A19400`. Which track that is, and how the track is
  chosen per stage, is still **unknown** (§7).

## 2. Where the sound data is on the disc

There is no VAG/VAGp magic and no Namco bank header in the sound records. The banks are found through the
program's bank table (§3), matched to DATA.BIN records by their exact size. (verified:
`t4snd.py banks`, the "records" column)

| Records (DATA.BIN, all raw `id_hi = 0xFFFF`) | What | Bank (§3) |
|---|---|---|
| 2 | common bank, 1,204,352 bytes, 214 samples (system, hits, announcer, …; inferred from the count) | 0 |
| 3, 113, 114, 115 | small single-purpose banks | 30, 27, 28, 29 |
| 991, 995, 999, 1003, 1007, 1011, 1015, 1023, 1027 (= 1035), 1039 (= 1043 = 1047 = 1051) | stage banks: the last record of each 4-record stage group | 1–7, 9, 10, 13 |
| 323/329, 347/353, …, 731/737, 755/761, 509, 527, 587, 593 (full list: `t4snd.py banks`) | character banks: one per character, stored in two or more identical copies inside the character's record group | 31–52 |
| 276, 277, 278 | music streams (§5) | — |
| 4 | a 22 kHz stream source (inferred, §5.3) | — |

- Identical copies: for every bank with several same-size records, the records are byte-identical (for
  example 395 = 401 and 659 = 665), except bank 51. (verified: compare of all same-size records with
  `t4snd.read_record`) Bank 51's size 0x10000 is shared by four unrelated records (527, 540, 546, 558); only
  record 527 passes the end-flag check of all 16 samples (verified: scratch `segfit.py`), so bank 51 = record
  527. Which copy the game reads (per player side or per costume) is **unknown**.
- ko_match1 loads King's bank (bank 34, record 395/401) and Kazuya's (bank 46, record 659/665). King's character
  file is record 399 and Kazuya's 657 (`j5_fight_frame.md`), so each character's bank sits a few records before
  or after its model in the same group. (verified, `t4snd.py voices`)

## 3. Bank format

### 3.1 Bank data: PS-ADPCM, no header

A bank record is a run of PS-ADPCM samples from byte 0 to the end, with nothing else. (verified: record 395 starts
with a frame `35 04 …`. All 14 of King's samples tile the record: each one ends with the end flag one 16-byte
pad frame before the next sample's start, and the last one ends at 0x11880, the record size;
`t4snd.py banks` reports "end flag before next: 14/14")

PS-ADPCM frame (16 bytes, 28 samples; SPU2 hardware format):

| Byte | Meaning |
|---|---|
| 0 | `filter << 4 \| shift` (filter 0–4, shift 0–12) |
| 1 | flags: bit 0 = end, bit 1 = repeat (loop), bit 2 = loop start. `0x07` frames are silent stop frames |
| 2–15 | 28 signed 4-bit samples, low nibble first |

Decoding: `s = (nibble << 12) >> shift`, plus `(h1·k0 + h2·k1 + 32) >> 6` with `(k0, k1)` from
`(0,0) (60,0) (115,−52) (98,−55) (122,−60)`, clamped to s16. (verified: `t4snd.py wav` decodes King's
sample 0 (bank 34) to 8,372 samples (0.52 s at 15,996 Hz), peak 32,560, a clean voice clip. WAV in
`build/snd/`, never committed)

### 3.2 The bank descriptor table (program `.data`)

`0x0031B190`: **55 descriptors of 16 bytes**. (verified: `t4snd.py banks`; the 880 bytes are identical in the ELF
and in the save's EE RAM)

| Off | Type | Field |
|---|---|---|
| +0x0 | u32 | address of the bank's sample table |
| +0x4 | u32 | bank size in bytes = the record size (0 = unused slot) |
| +0x8 | u16 | kind: 0 = common, 2 = stage/system slot, 3 = character |
| +0xA | u16 | global index of the bank's first sample (running sum of the counts) |
| +0xC | u32 | sample count |

Slots: 0 common, 1–30 kind 2 (stage banks in 1–13, of which 8, 11 and 12 are empty, then 14–26 empty, then 27–30
small banks), 31–54 kind 3 (characters; 53 and 54 empty). The global sample index runs from 0 to 640.
Code that reads the table: `0x002241B4` and `0x00224230` (verified: the only two references to `0x31B190` in
`build/re/disasm.s`). Which slot a stage or character uses is chosen there: **unknown** (not yet read).

### 3.3 Sample entries

The descriptors point to arrays of **8-byte entries** at `0x0031B728`–`0x0031CB08` (most banks) and in
`.sdata` at `0x00356F08`–`0x00356F27` (banks 4, 27, 28, 29). (verified: the array at `0x31B728` is byte-identical
in the ELF file and in the save's EE RAM, so it is static. Scratch `sfxseg.py`)

| Off | Type | Field |
|---|---|---|
| +0x0 | u32 | sample start, bytes from the bank start (multiple of 16) |
| +0x4 | u16 | SPU2 pitch at the base note: `0x555` = 16 kHz (most), `0x755` 22 kHz, `0x3AA` 11 kHz, `0x2AA` 8 kHz, `0xEB3` 44.1 kHz |
| +0x6 | u8 | unknown (values 0–64; 48 on every character sample) |
| +0x7 | u8 | unknown (1–20; 6 on every character sample, 10–17 in stage banks) |

Entries are in ascending offset order within a bank. (verified on all 33 non-empty banks: every bank's offsets
restart at 0 at its descriptor's pointer)

Checks (verified: `t4snd.py banks`):

- Character banks 31–52: every sample but at most one per bank ends with the end flag right before the next
  entry. None loop.
- Common bank 0: 205/214. Stage banks hold mostly looping samples (bank 6: 2 of 2 loop; ko_match1 plays both,
  so they are the beach's ambient loops (inferred: surf/crowd)). Bank 10 matches only 8/28 and is **unexplained**.

### 3.4 Live voices match the table (ko_match1)

`t4snd.py voices` finds each loaded bank in sound RAM (a 1 KiB compare) and maps every keyed-on voice's start
address to a table entry. (verified)

| Bank | Record | Sound RAM byte address |
|---|---|---|
| 0 common | 2 | `0x005010` |
| 6 stage (beach) | 1011 | `0x12B090` |
| 46 Kazuya | 659/665 | `0x15F110` |
| 34 King | 395/401 | `0x188F90` |

| Voice | Pitch | Start (word) | Bank, sample |
|---|---|---|---|
| v24 | `0x555` | `0x95848` | bank 6 sample 0 (loop) |
| v25 | `0x555` | `0xA0AD8` | bank 6 sample 1 (loop) |
| v26 | `0x3AA` | `0x52CB0` | bank 0 sample 152 |
| v30 | `0x555` | `0x31368` | bank 0 sample 70 |
| v32 | `0x555` | `0x0BC00` | bank 0 sample 16 |
| v40, v41 | `0xEB2` | `0xDE000`, `0xDE200` | music ring, §5 |
| v44–v47 | `0x759` | `0xDC000` + `0x100·i` | 22 kHz rings, §5.3 |

A voice's pitch equals its table entry's pitch (v26: entry `0x3AA`, voice `0x3AA`). So the driver plays at the
table pitch unless told otherwise (inferred). Voices with phase 0 (released) still hold stale start addresses in
the save (v00, v27–v29, v31, v33–v35): not listed.

## 4. The SPU2 state in a PCSX2 save

The `SPU2.bin` member of a `.p2s` (2,178,992 bytes in ko_match1; extract it with host python3, since the
container's python cannot read the zstd members of this save):

| Offset | Size | What |
|---|---|---|
| 0x0 | 4 | id `0x01227521` |
| 0x4 | 0x10000 | zeros |
| **0x10004** | 0x200000 | **sound RAM** (2 MiB). verified: 99 % of non-zero 16-byte frames are valid PS-ADPCM only at this alignment; every keyed-on voice's start lands on a frame with the loop-start flag; idle voices point to `0x2800` (word), where a `07` stop frame sits |
| 0x210214 + 0x108·v | 0x108 | core 0 voice `v` (0–23) |
| 0x2121D4 + 0x108·v | 0x108 | core 1 voice `v` |

Voice record fields (inferred from the values, consistent with PCSX2's voice struct): `+0x24` envelope level
(`0x7FFF` while playing), `+0x28` ADSR phase (3 = sustain while playing, 0 = off), `+0x2C` pitch, `+0x30` start
address, `+0x34` loop start, `+0x38` current address (all addresses in 16-bit words). The ADSR1/ADSR2 register
values themselves were not located in the record (**unknown**).

Sound RAM use in ko_match1 (bytes, verified by scanning for non-zero frames): `0x1000–0x2000`,
`0x3000–0x4000` (driver/reverb area, inferred), banks `0x5010–0x17B000`, `0x188000–0x19B000`, stream rings at
`0x1B8000–0x1B8800` and `0x1BC000–0x1BC800`.

## 5. Streams

### 5.1 Music records 276–278

| Record | Size | Duration at 44.1 kHz stereo (50,400 bytes/s) |
|---|---|---|
| 276 | 0x1517000 | 438.8 s |
| 277 | 0x3BDC000 | 1245.4 s |
| 278 | 0x55F6800 | 1788.5 s |

- No header: the first bytes `00 02 …` are a plain frame (filter 0, flags 2). **Every frame of record 276 has flags
  `0x02`** (1,382,144 frames). Tracks are not delimited by end or loop-start flags. (verified: scratch
  `tracks.py 276`)
- Silence does not delimit tracks either: record 278 has only two silent runs of 8 KiB or more (≈0.9 s at 1156 s and
  ≈0.3 s at 1683 s); 276 and 277 have none. (verified: scratch `silence.py`) So track boundaries come from a
  table that has not been found (§7).

### 5.2 The music ring (ko_match1)

Voices v40 and v41 play at pitch `0xEB2` (44,086 Hz, the nearest SPU2 step to 44.1 kHz) from byte `0x1BC000` (L,
inferred from the voice order) and `0x1BC400` (R), each a **0x400-byte ring of two 0x200-byte halves**.
`t4snd.py streams` finds the ring contents in record 278:

| Ring bytes | Record 278 offset |
|---|---|
| L `0x1BC200–0x1BC3FF` | `0x2A19400–0x2A195FF` |
| R `0x1BC600–0x1BC7FF` | `0x2A19600–0x2A197FF` |
| L `0x1BC080–0x1BC1FF` | `0x2A19880–0x2A199FF` |
| R `0x1BC480–0x1BC5FF` | `0x2A19A80–0x2A19BFF` |

So the stream is **0x200-byte blocks alternating L, R** (verified), and each 0x200-byte pair fills one half of
both rings (inferred: double buffering, the IOP refilling a half while the voice plays the other). The first
0x80 bytes of each ring's first half match nothing: they were being rewritten when the save was taken (inferred).
ko_match1 is ≈876 s into record 278 (`0x2A19400 / 50,400`).

### 5.3 The 22 kHz rings (v44–v47)

Four voices at pitch `0x759` (22,043 Hz) start at byte `0x1B8000 + 0x200·i`. Two 64-byte probes from one ring
match record 4 (offsets `0x39600`, `0x39680`); the other probes match no stream record. (verified:
`t4snd.py streams`) Inferred: a 22 kHz stream from record 4 (0xDD800 bytes, ≈ 72 s mono); its role (announcer?
crowd?) is **unknown**.

## 6. EE side: the sound driver's shape

The IOP driver is the LZ image embedded in the ELF (`docs/formats/data_bin.md`). The EE side is a thin client.
(verified by reading the call sites in `build/re/disasm.s`; facts only)

### 6.1 RPC commands (client `0x01CCA440`)

All go through the SDK's RPC call (`0x00281D98`) with in-buffer `0x01CC9F80` (16 bytes) and out-buffer `0x01CCA000`
(32 bytes), except the per-frame call:

| Command | Wrapper | Called from | Use |
|---|---|---|---|
| `0x100` | `0x00222958` | `0x001969F8` (main loop) | **per-frame command stream**: in `0x01CCA040` (0x80 bytes), out `0x01CCA000` (0x20) |
| `0x200` | `0x00223360` | `0x00214CB8` (read thread) | DATA.BIN sector read `{lba, buffer, size, priority}` |
| `0x600` | `0x00223400` | `0x00214BA8` | unknown |
| `0x1100` | `0x00223778` | — (no static caller) | unknown |
| `0x2100` | `0x002227F8` | `0x00214958` | unknown (boot/driver setup, inferred) |
| `0x2200` | `0x00222898` | — | unknown |
| `0x3000`, `0x3100`, `0x3200`, `0x3300` | `0x002230A0`, `0x00223140`, `0x002234A0`, `0x002231E0` | `0x00227BD8` family | unknown (inferred: stream/music control, used by the same routine) |
| `0x8000` | `0x00222AD0` | `0x00223B08` | unknown |

### 6.2 The per-frame command stream

A byte stream built during the frame at `0x01CCA040`, write pointer at `0x00357A00`, length at `0x00357A04`. It is
reset to a single `0xF0` byte (end marker) after each send, and also when the length reaches 0x7D. The opcode's
high nibble selects the command and the low nibble often carries a channel. Operand byte counts:

| Opcode | Operand bytes | Emitter |
|---|---|---|
| `0x10`, `0x11` | 0 | `0x00222C60` |
| `0x20 \| n` | 2 | `0x00222E08` |
| `0x30 \| n`, `0x40 \| n`, `0x50 \| n` | 3 | `0x00222D00`, `0x00222D48`, `0x00222D90` |
| `0x60 \| n` | 0 | `0x00222DD8` |
| `0x70 \| n` | 4 (two s16) | `0x00222E50` |
| `0x80 \| n` | 2 | `0x00222EB0` |
| `0x90` | 4 | `0x00223288`, `0x00223308` (`FF FF FF FF`) |
| `0xA0` | 5 | `0x00223640` |
| `0xA8` | 10 | `0x00223540` |
| `0xB0 \| n` | 3 | `0x002235F0` |
| `0xB8` | 6 | `0x002236F8` |
| `0xC0 \| n` | 3 | `0x002236A8` |
| `0xD0` | 5 | `0x00222C98` |

`0xA0`–`0xC0` are emitted every frame by `0x00223820` (called first by the RPC wrapper) from a state block at
`0x01CCA4A8`–`0x01CCA8EC` (inferred: per-channel volume/pan/pitch state). The meaning of each opcode
(sample key-on, stop, volume, music) is **unknown**: what it does needs the IOP driver read, or a stream log
correlated with sounds.

`0x002249E0(id)` maps a sound id to the kind the caller puts in the `0x40 | n` operand: it scans the four
0x10-byte records at `0x01CCA468` (just before the state block above) for `u32@+4 == id` and returns `u32@+8`,
or **4** when no record matches (the exit branch of the search lands past the load, so the initial register
value 4 is returned). The caller `0x00224A48` compares the kind with 4 and 8. `0x00224EF8` fills record `a3`
(`+0` and the choice of source table come from `t0`, `+4` the id read from the table at `0x0031B560`,
`0x0031B620` or `0x00356F00`, `+8` the kind from `a2`, `+C` cleared); the meaning of the ids and kinds is
**unknown**.

The 0x20-byte reply: `+0x4`/`+0x8` go to `0x00223EA0`, `+0x10`/`+0x14` are stored at `0x00357A08`/`0x00357A0C`,
`+0x18`/`+0x1C` go to `0x002153F8`, and `+0xC` is a status word whose bits 8 and 9 trigger `0x002286D0` and
`0x002286E0`, and whose bits 10 and 11 are stored at `0x00356EF4`/`0x00356EF8`. (verified by reading)
Inferred: music/stream position and status flow back here.

### 6.3 Sound requests: `0x2248A0` → `0x224758` → `0x224140` (verified 2026-12-16, code read; ported, diff tests `sound_request*`)

Base `B = 0x1CCA6B8` (the 36 × 12-byte channel records of §6.2 and the driver block around them).

**`0x2248A0(id, a1, flags)`**: `0x224758(id & 0xFFFF, a1, flags, 0, f12 = 1.0, f13 = 1.0)`. The
fight code's usual call is `(id, 0, 0x100)`.

**`0x224758(id, a1, flags, a3, f12, f13)`**, with `n = id & 0xFFF`, `kind = (flags & 0x200) ? 3 : 0`:
1. `n == 0` → return 1.
2. `0x225108(0) == 0` and `flags & 2` → return 1.
3. `n ≥ 0x2AB` or `id & 0xFFFF > 0x8FFF` → return 0.
4. `flags & 4` and `u32@0x2DFBBC == 0x2DFC18`: `0x269998(0x2DFD40, id & 0xFFFF, a1, flags, f12, f13)`.
5. `mute = (flags & 1) && u32@(0x2155C0()) != 1` (the collision-off flag at 0x356C08).
6. Return `0x224140(n, a1, 0, mute, f12, f13, t0 = kind, t1 = a3)`.

**`0x224140(id, a1, mode, mute, f12, f13, t0 = kind, t1 = a3)`** (a 0xC0-byte frame; t0/t1 are kept at
sp+0 / sp+4):
1. `n = 0x224120(id)` (id when id < 0x280, else 0); `n == 0` → return 1.
2. Find the bank: for `i` in 0..4, the record `e = 0x1CCA86C + 16·i` with `s32 e+0 = b ≥ 0` and
   `u32 e+8 == 0` (these five records are entries 0..4 of the 16-byte `{bank, address, busy}` table at
   `B + 0x1B4` that step 5 searches), whose descriptor `d = 0x31B190 + 16·b` covers `n`: `u16 d+0xA ≤ n ≤ u16 d+0xA +
   u16 d+0xC − 1`. None → return 0.
3. The sample entry `s = u32 d+0 + 8·(n − u16 d+0xA)`; `c = u8 s+7` (the channel class). Classes 6
   and 8 add `a1` (6 → 6/7, 8 → 8/9).
4. `mode == 1` and `c` in {6, 7} → return 1. `mode == 2` and `c` not in {8, 9} → `c = 10`.
5. The start address `addr` (initially 1), by the bank type `t = u16 d+8`:
   - `t == 0` or `t == 2`: `addr = u32@(B + 0x1B8 + 16·t) + u32 s+0`;
   - `t == 3`: the first `k` in 3..102 with `u32@(B + 0x1B4 + 16·k) == b` (103 when none);
     `addr = u32@(B + 0x1B8 + 16·k) + u32 s+0`;
   - other types keep 1.
6. `ch = 0x223D90(c, a1)` (sound_channel_query); `ch < 0` → return 0.
7. The volume: `v = u8 s+6 << 8`, minus 1 when non-zero. `L = cvt.w(float(v) · f12)` and
   `R = cvt.w(float(v) · f13)` (PS2 single rounding, truncating converts).
   `g = s32@(0x2CC790 + 4·kind)`, `q = f32@(0x2CC7A0 + 4·kind)`. Each side becomes
   `cvt.w(float((g · side) / 128) · q)` (the `/ 128` truncates toward zero, as the
   `+0x7F`, `movn`, `sra 7` sequence does).
8. The channel record `r = B + 12·ch`: `u16 r+0 = c`, `+2 = n`, `+4 = a1`, `+6 = L`, `+8 = R`,
   `+0xA = 4`.
9. When the command count `s32@(B + 0x21C) < 12`: the 24-byte command at `p = u32@(B + 0x228)` gets
   `{ch, u16 s+4, L', R', mute != 0, addr}`, with `L' = R' = 0` when `t1` (a3) is non-zero; then
   `u32@(B + 0x234) = 1`, `B + 0x228 += 0x18`, `B + 0x21C += 1`. Return 1 either way.

## 7. Open

- **Music track table:** a sector or byte table of track starts in records 276–278 was searched in the ELF, EE RAM
  and IOP RAM (strides 4–32, sectors and bytes) and **not found**. The IOP RAM words that look like
  record-278 sectors (e.g. `0xCD84`) are IOP code. Next: read the `0x3000`–`0x3300` callers (`0x00227BD8`), and
  take a save at the start of a stage's music and compare.
- How a stage picks its stage bank slot and its music; which copy of a character bank is loaded.
- Entry bytes +6/+7; bank 10's layout; the ADSR registers; the opcode meanings.

Ruled out: a VAG/VAGp or Namco header on the banks (none, they start with a frame); a sample table in the bank
record or in its neighbours (the table is in the program); in IOP RAM (no table of the live starts in any unit:
cluster search, scratch); stream silence or flags as track delimiters (§5.1).

## 7b. Decoded audio artifacts (verified 2026-12-08, `t4snd.py streamwav` + `wav`)

The decode path produces real audio (WAVs in `build/snd/`, never committed):

| Artifact | Source | Check |
|---|---|---|
| `ko_music.wav` (10 s stereo 44,086 Hz) | record 278 @ `0x2A19400` (the ko_match1 ring position, §5.2) | peak 27,179; RMS per second 4,387–6,527 - continuous music, no silence or clicks |
| `beach_amb0.wav` (10.00 s, loop flags 3) | bank 6 sample 0 (record 1011) - live on v24 in ko_match1 | exactly 10.00 s, peak 29,111: a produced ambient loop (surf/crowd, inferred) |
| `king_s0.wav` (0.52 s mono) | bank 34 sample 0 (record 395) | peak 32,560, a clean voice clip |
| `sfx0.wav` (0.82 s) | bank 0 sample 152 (record 2) - live on v26 | peak 32,768 |

`streamwav` stitches a channel's 0x200-byte blocks into one buffer and decodes with the ADPCM history
running across blocks (each channel is one continuous encode split into blocks, inferred from §5.2's
contiguous ring matches; the smooth result supports it).

## 8. Reproduce

```sh
I="/game/SLUS-20328 (1.00).iso"
docker/dev.sh python3 -I tools/sound/t4snd.py banks "$I"                          # §2, §3
docker/dev.sh python3 -I tools/sound/t4snd.py wav "$I" 34 0 build/snd/king_s0.wav # §3.1
# SPU2.bin from the save, with host python3 (zstd members):
python3 -c "import zipfile; open('build/snd/ko_match1_SPU2.bin','wb').write(zipfile.ZipFile('saves/ko_match1').read('SPU2.bin'))"
docker/dev.sh python3 -I tools/sound/t4snd.py voices "$I" build/snd/ko_match1_SPU2.bin   # §3.4
docker/dev.sh python3 -I tools/sound/t4snd.py streams "$I" build/snd/ko_match1_SPU2.bin  # §5
docker/dev.sh python3 -I tools/sound/t4snd.py streamwav "$I" 278 0x2A19400 10 build/snd/ko_music.wav # §7b
docker/dev.sh python3 -I tools/sound/t4snd.py wav "$I" 6 0 build/snd/beach_amb0.wav     # §7b
```

Run from the repo root, with `GAME_DATA` pointing at the folder that holds the disc image. The host extraction
needs a Python with zstd zip support (3.14).
