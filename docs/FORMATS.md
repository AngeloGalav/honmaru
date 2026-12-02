# Disc formats

Layouts of Tekken 4's files, as facts (offsets, types, counts), never as file contents. Details per format go
in `formats/`.

## Disc (verified, `7z l` on the NTSC-U image)

| Path | Size | What |
|---|---|---|
| `SYSTEM.CNF` | 57 | `BOOT2 = cdrom0:\SLUS_203.28;1`, `VER = 1.00`, `VMODE = NTSC` |
| `SLUS_203.28` | 1,956,544 | the program (MIPS R5900 ELF, stripped) |
| `IRX/IOPRP243.IMG` | 253,201 | IOP replacement modules image (SDK 2.4.3 IOP kernel modules, inferred from the name) |
| `TEKKEN/DATA.BIN` | 2,695,536,640 | every game asset in one archive: **format unknown** (plan J1) |

## Archive: `TEKKEN/DATA.BIN`

Unknown. To find out: the reader's call chain from `sceCdRead` in the program, then the table of contents.
