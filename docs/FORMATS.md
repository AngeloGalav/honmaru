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
