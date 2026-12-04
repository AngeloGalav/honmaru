# Disc formats

Layouts of Tekken 4's files, as facts (offsets, types, counts), never as file contents. Details per format go
in `formats/`.

## Disc (verified, `7z l` on the NTSC-U image)

| Path | Size | What |
|---|---|---|
| `SYSTEM.CNF` | 57 | `BOOT2 = cdrom0:\SLUS_203.28;1`, `VER = 1.00`, `VMODE = NTSC` |
| `SLUS_203.28` | 1,956,544 | the program (MIPS R5900 ELF, stripped) |
| `IRX/IOPRP243.IMG` | 253,201 | IOP replacement modules image (SDK 2.4.3 IOP kernel modules, inferred from the name) |
| `TEKKEN/DATA.BIN` | 2,695,536,640 | every game asset in one archive: sector-indexed from the program, first 4 KiB of each file flipped — [details](formats/data_bin.md) |

## Archive: `TEKKEN/DATA.BIN`

Decoded (J1): a plain sector archive whose 1,121-record index lives in the program at `0x00313390`; each
file's first 4 KiB is flipped by its index entry unless marked raw, and every file carries a word-sum
checksum. Full layout, addresses and verification: [formats/data_bin.md](formats/data_bin.md).

## Textures: prebuilt GIF packets

Character and UI textures are stored as complete GIF packets (A+D upload registers + IMAGE payload +
the CLUT). The game sends them to the GS unchanged except for a VRAM base added to BITBLTBUF.DBP;
character pages are streamed through one VRAM slot. Layout, relocation rule and verification:
[formats/texture_packets.md](formats/texture_packets.md).

## Movesets: transition lists and requirement lists

A move record's `+0x0c` points at 0x14-byte transition entries (direction/button command, requirement list,
target move id, flags, frame window; sentinels `0x8000` end, `0x8003` call a shared sub-list, `0x8004`
return). Requirement lists are `{u16 id, u16 param}` pairs ended by id `0x107`; bit 15 marks an effect.
Command sequences (ids ≥ `0x8005`) index an 8-byte `{u16 frames, u16 steps, ptr}` table behind the moveset
header. Layouts, every condition id and the walk order: [specs/requirements.md](specs/requirements.md);
the record itself: [specs/frame_data.md](specs/frame_data.md).
An entry's `+0x12` is the frame of the *current* move at which the fired target takes over (not the target's
start frame). The end entry's own `+0x10..+0x11` window is the look-ahead window. How a fired entry is queued
and picked up the next frame: [specs/transitions.md](specs/transitions.md).
