# Ghidra headless (`docker/ghidra.sh`)

Ghidra 12.2 with [ghidra-emotionengine-reloaded](https://github.com/chaoticgd/ghidra-emotionengine-reloaded)
v2.1.39 (language `r5900:LE:32:default`), in the Docker image `tekken4-ghidra:local`. Both downloads are pinned by
SHA-256 in `docker/ghidra.Dockerfile`. Nothing of Ghidra is in the repository. The project, the extracted ELF and
every output live in `build/ghidra/` (gitignored). The scripts in `tools/ghidra/scripts/` are our own.

**Ghidra's C output is decompiler output (AGENTS.md rule 1).** Read it to understand a function, then write the
facts in `docs/specs/` in your own words. Never paste it into `src/`, `tools/` or `docs/`.
`tools/check_tree.py` (pre-commit hook and CI) rejects Ghidra's naming (`FUN_`, `DAT_`, `undefined4`, `param_1`,
`uVar1`…) anywhere in the tree.

## Commands (host)

```sh
docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re   # toolkit first
docker/ghidra.sh import                       # extract SLUS_203.28, import, apply the toolkit's functions, analyse
docker/ghidra.sh decompile <addr|name>...     # Ghidra's C for each function, to stdout
docker/ghidra.sh xrefs <addr|name>...         # references to an address; callers and callees of a function
docker/ghidra.sh info                         # language, memory blocks, function count
```

Addresses are hex with or without `0x`. Names are the toolkit's (`fn_0028B928`, `AddIntcHandler`, …). The disc
comes from `$T4R_DISC`, otherwise the first `game/*.iso`. The heap defaults to 4 GB (`GHIDRA_MAXMEM=6G docker/ghidra.sh …`).
The headless log of the last run is `build/ghidra/last.log`. Runs share one project: run them one at a time.

`import` runs `T4ImportSymbols.java` before analysis. It creates every function of `build/re/functions.tsv` with
its name, puts a `library: <lib> (tools/re)` plate comment on library code, and adds the toolkit's data labels.
Re-run `import` after the toolkit's labels change. It overwrites the project.

## State on 2026-12-02 (verified)

- `docker/ghidra.sh import`: about 30 s in total. `T4R: 4753 functions, 36 labels imported`. After analysis
  Ghidra holds 4,782 functions (`info`), and the 18 `.DVP.overlay` sections show up as separate blocks.
- `docker/ghidra.sh decompile 0x0028B928 AddIntcHandler`: about 3 s, prints both functions with their library
  plate comments.
- `docker/ghidra.sh xrefs 0x0028B928`: one caller (`fn_0028B970`), one callee.

## Adding a script

Put `T4<Name>.java` in `tools/ghidra/scripts/` (a `GhidraScript`, `//@category T4R`) and write its output to
a file under `build/ghidra/out/` passed as the first argument, as `T4Decompile.java` does. Then add a
subcommand in `tools/ghidra/t4ghidra.sh`. `T4Target.resolve` turns an address or a name into an `Address`.
