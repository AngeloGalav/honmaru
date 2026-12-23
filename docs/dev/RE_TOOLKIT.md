# Reverse-engineering toolkit (`tools/re/`)

Python scripts, adapted from GT3 Revisited (`THIRD-PARTY-NOTICES.md`), that analyse the game program
(`SLUS_203.28`) from **your own disc image** and write reports for format and behaviour research. They support
the rules in [../REVERSE_ENGINEERING.md](../REVERSE_ENGINEERING.md): read the reports, write down *facts*, and
implement from those. Never copy listings or decompiled code into the repository.

Outputs go only to the directory named on the command line: `build/…`, which is gitignored.

## Running (in Docker, nothing on the host)

```sh
docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re
```

The input can be the disc image (the boot ELF is found through `SYSTEM.CNF`) or the ELF itself. `rabbitizer`
(R5900 disassembly with MMI and VU0 macro mode) is in the dev image. A full run takes about a second.

| Option | Effect |
|---|---|
| `--text-end ADDR` | override the end of `.text` (default: the ELF's `.text` section) |
| `--labels FILE.tsv` | apply manual labels (`addr<TAB>name[<TAB>lib]`), repeatable |
| `--no-disasm` | skip `disasm.s` |
| `--backend rabbitizer\|capstone\|none` | disassembler for `disasm.s` |

## Outputs

`summary.txt`, `functions.tsv` (start, end, size, name, lib, callers, calls, tags), `callgraph.tsv`,
`sdk_functions.tsv`, `rtti_classes.tsv`, `rtti_hierarchy.txt`, `vtables.txt`, `strings.tsv`,
`string_xrefs.txt`, `magics.txt`, `symbols.txt` (for Ghidra), `db.json`, `disasm.s`.

## First run on SLUS_203.28 (2026-12-02, verified)

```
text 0x00180080-0x002A85B8, data -0x00357728, bss 0x00357780-0x01E3E804, gp 0x0035CB70
4753 functions (4083 with .eh_frame FDEs), 44772 refs, 1525 strings
by library: game=4502, libkernl=117, runtime=80, libmc=17, libcdvd=14, libdma=8, libc=6, libpad=5, libgraph=3, libgcc=1
rtti: 18 types (5 game classes: HiFilm{Pause,Play,Rec,Restore,Stop}Mode)
```

That first run (GT3's evidence only) left "game=4502". Two more kinds of evidence were added to `t4re/sdk.py`
for SDK 2.3/2.4 (same day, verified):

- **Hardware registers** accessed by functions without FDEs (`analysis.py` records `A.hw`): IPU registers, the
  IPU FIFO and DMA channels 3/4 give `libmpeg` (libmpeg and libipu are not told apart), GS privileged registers
  give `libgraph`, and the other DMA registers give `libdma`. libmpeg's MPEG-2 decoder messages
  (`[MPEG ERROR]`, `macroblock`, `_sequenceScalableExtension()`, …) are matched too.
- **The SDK block.** Game code has `.eh_frame` FDEs and the Sony libraries don't. The libraries are linked as
  one run, `0x0027FF80–0x002A1744`, ending where the runtime region starts. Unlabelled functions without
  FDEs in it become `sdk` (library unknown). Runs of FDE functions in it that contain a g++ runtime function
  (`__rtti_*`, `bad_cast`, …) become `libgcc`.

```
by library    game=4003, libc=6, libcdvd=14, libdma=19, libgcc=94, libgraph=7, libkernl=117, libmc=17, libmpeg=87, libpad=5, runtime=80, sdk=304
sdk block     0x0027FF80-0x002A1744
```

Of the 4,003 "game" functions, 3,960 have FDEs and lie outside the SDK block (game code). The rest:

- 19 small functions without FDEs (start-up code at `0x00180080`, a few stubs);
- 24 FDE functions inside the block that no rule names.

At most 43 functions (1.1 %) may be library code counted as game. The 304 `sdk` functions are library code,
but which library is unknown. Telling them apart (`libpkt`, `libvu0`, `libgraph`, `libdev`, …) is useful but
not needed, because the reimplementation replaces the SDK as a whole.

## VU1 toolkit (`tools/vu/vu1.py`, 2026-12-07)

This is a self-contained VU1 micro-mode **disassembler and interpreter**, with a VIF1 unpacker (STCYCL, BASE,
OFFSET, ITOP, MSCAL/MSCALF/MSCNT, UNPACK) and a GIF PACKED reader. It is written from the public VU
architecture and contains no program code. It reads the microcode from a PCSX2 save state's
`vu1MicroMem.bin`.

Model:
- FMAC results round toward zero.
- Stalls: 4-cycle FMAC latency; MAC and clip flags are pipelined.
- Q/DIV latency is 7 cycles; the EFU results are not bit-exact.
- One delay slot per branch.

```sh
docker/dev.sh python3 -I tools/vu/vu1.py disasm build/pcsx2_dump/vu1MicroMem.bin [start [end]] > build/vu1.asm
```

Its output is a disassembly of the game's microcode, so it goes to `build/` only (rule 1). The replay
drivers that feed it EE DMA chains are scratch scripts (`build/vp_replay.py`; their use is described in
`docs/specs/stage_vertex_pipeline.md` §6 and `character_render.md` §6).

## Not yet adapted from GT3 Revisited

`build_map.py`, `locate_spec.py`, `version_map.py`, `program_map.py` and `query.py` (address maps across disc
versions, spec locators) were not copied: there is one Tekken 4 program so far. Copy them when a second
version (PAL, NTSC-J) is supported.

## The port queue (`tools/re/port_queue.py`)

The queue lists what the live fight still needs, in porting order (J8.1.3). It reads:
- `build/re` (functions and call graph);
- the port table `core/fight/dispatch_table.cpp`;
- the `fn @ 0x…` / "original's 0x…" lines in `core/fight` and `core/sdk` headers;
- `docs/dev/port_queue_notes.tsv`;
- the coverage in `build/coverage` (routines the original entered in whole fight frames, written by
  `fight_frame_spine` with `T4R_FRAME_COVERAGE`).

Commands: `port_queue.py` (report in `build/port_queue.md`), `port_queue.py next`, `port_queue.py show ADDR`.
The procedure is `docs/dev/PORTING_CHECKLIST.md`.
