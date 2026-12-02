# PCSX2 reference captures (D4)

What the project needs from PCSX2 and how to capture it. Everything here is **inferred** from the
plan (D4 agreed 2026-12-02) until a first capture lands — update this doc with verified block names
and offsets once the parser runs on a real file.

## Why

Three threads are blocked on runtime state that static analysis can't reach:

| Thread | What unlocks it |
|---|---|
| Colour textures (CLUT swizzle, texidx→CLUT pairing) | **GS VRAM** dump at a known frame, matched against blk16 pages + the `CLT` container |
| CHRTK4 display lists (0x2c trailing floats, `idx*4+0x5e` / `0x2a0` / `0x654`, skinning) | **VU0/VU1 program + data memory** dumps → disassemble the microcode that consumes the batches |
| Fight-core port (J4) + MAPTK4/tagged containers | **EE RAM** dump: the loaded/fixed-up containers and fighter objects in memory; later, frame-for-frame replay comparison |

## What to capture (one session is enough)

1. Boot the NTSC-U disc (`SLUS-20328`) in PCSX2 (stable 2.x is fine) and reach any **versus fight**
   where both fighters are visible and idle.
2. **Save a state** (default hotkey `F1`, slot 1 — confirm under Settings → Hotkeys). Note the slot.
3. Take a **screenshot** of the same frame (`F8` by default).
4. Optional but very useful: perform **one attack that connects**, then save a **second state**
   (slot 2) the moment the hit lands, plus a screenshot. This is the first J4 comparison frame.
5. Optional: on the character/stage select screen, save a **third state** — covers MAPTK4 (stage
   geometry) and the select-screen records in RAM.

State files land in `Documents/PCSX2/states/savers/SLUS-20328*.p2s` (or the configured States
folder). Screenshots in `Documents/PCSX2/screenshots/`.

**Never commit the `.p2s` or screenshots** — they contain game data (AGENTS.md rule 2). Drop the
paths here; analysis output goes to `build/` only.

## What I'll do with each capture

- Write `tools/pcsx2_state/` to unpack the `.p2s` (zip of vmstate blocks) and carve out EE RAM,
  GS VRAM, VU0/VU1 program+data memory and GS registers. If the vmstate layout fights us, fallback:
  PCSX2's built-in debugger can dump each memory range to a file (Debug → Debugger).
- Match GS VRAM against the blk16 pages (swizzle) and the `CLT` container (CLUT format, pairing) →
  colour the blk16 pages and the browser preview, then compare with your screenshot at the same frame.
- Disassemble the VU microprograms that read the CHRTK4 batch display lists → settle the 0x2c
  trailing floats, the display-list constants, and skinning (J3/J4).
- Locate the fixed-up containers in EE RAM to confirm the loader semantics recorded in
  `docs/formats/chrtk4.md` and find the MAPTK4/tagged-container loaders.

## Verified capture facts (2026-12-03)

- **`.p2s` `GS.bin` layout**: `u32 version` + register prefix + **4 MB VRAM at file offset `0x1A9`**
  + a 0x54-byte register suffix (total `0x4001FD`). `gsdump.gsbin_vram()` carves it. The VRAM is a
  faithful image: every gs-dump upload reconstructs in it at 100 % (see below). The gs-dump freeze
  VRAM is *not* faithful under the hardware renderer — use the save state.
- **GS addressing** (`tools/pcsx2_state/vram.py`, byte-exact vs capture): `bp` (TBP0/DBP/FBP/CBP) is
  in **256-byte blocks for every PSM**; `bw` in 64-pixel units → pages via `bw >> (log2(pageW) − 6)`.
  PSMT4 addresses are half-byte units (`byte = pa >> 1`, `nibble = pa & 1`), PSMCT32 word units.
  Upload payloads carry pixels raster-order, **even pixel = low nibble** of each payload byte.
  Verification: all 10 uploads (PSMT4 24×24…360×671, CT32 8×2) in `build/pcsx2_dump/paused.*`
  reproduce at 100 % — command in `docs/HANDOFF.md` 2026-12-03.
- **Keyboard automation**: `python3 build/k.py <key>` (XTEST, explicit `set_input_focus` on the
  "Tekken 4" window). `F1` = save state slot 1, `Shift+F8` = GS dump, `F8` = screenshot. Take the
  GS dump and the save state back-to-back so registers and VRAM describe the same frame.

## Reference facts to match against

- Disc: NTSC-U `SLUS-20328`, DATA.BIN at LBA 401; the record index lives in the loaded program at
  vaddr `0x00313390`, 1121 records.
- A known fighter pair: records **321/322** (one character, two variants); stage group example
  **996–999**. Note in chat which characters/stage the capture used (record numbers follow from
  that) — or just capture and I'll identify them from RAM.
- The CHRTK4 loader runs `fn @ 0x001FFEC8` fixups; TEX buffer entries are 0x40 B at `ctx+0x190`;
  CLUT slot formula `4*texidx + 0xa` (see `docs/formats/chrtk4.md`).
