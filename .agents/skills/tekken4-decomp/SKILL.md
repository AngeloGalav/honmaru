---
name: tekken4-decomp
description: Use the decompdecomp server as a reading aid for T4R, the Tekken 4 native reimplementation. Covers starting the server, importing the game, connecting this agent over MCP, and using m2c drafts, callers and struct guesses to understand a function. Its output is decompiler output and never enters the repository.
---

# Tekken 4 — decompdecomp as a reading aid

T4R is a **native reimplementation** built like GT3 Revisited (`AGENTS.md`, `docs/PLAN-2026-12-02.md`). The
main loop is the skill `t4r-research`. decompdecomp is optional and helps with **understanding** only:
- m2c drafts and the assembly of a function, its callers and callees, the data it touches;
- struct and prototype guesses shared across functions;
- identifying SDK functions.

**Its output is decompiler output (AGENTS.md rule 1).** Read it, write the *facts* into `docs/specs/` or
`docs/FORMATS.md` in your own words, and implement from those. Never paste its C, its assembly or its headers
into `core/`, `tools/` or `docs/`. Its project folder (`data/`) is gitignored entirely, `progress/` included.
Matching functions is not a goal of this project. Don't spend time on scores.

You run on the **host**. decompdecomp runs in Docker (`docker/serve.sh`, `docker/host-build.sh`) and you use it
through the `decompdecomp` MCP server. Never install anything on the host.

## 0. Pre-flight (every session)

```sh
docker/serve.sh status            # not running? docker/serve.sh start  (also refreshes opencode.json's URL)
cat docs/HANDOFF.md               # current state and next step
```

- Call the MCP tool `project_info`. If it answers for **demo-quest-64**, the connection still points at the
  smoke-test project: do step 3 before any real work.
- An MCP error `invalid API token` or connection refused: `docker/serve.sh start`, then
  `docker/mcp-connect.sh refresh`, then restart opencode (it reads `opencode.json` at startup).
- `opencode mcp list` prints "No MCP servers configured" even when the server works. Don't trust it; call a tool.

## 1. Import the game (once)

1. The user's own disc image or main ELF must be in `game/`. If `game/` is empty, stop and ask for it.
   For this disc: `game/SLUS-20328 (1.00).iso`, main ELF `SLUS_203.28` (SHA-256s in `docs/PLAN-2026-12-02.md` §1).
2. `docker/host-build.sh decomp import /game/<file> --yes --name tekken4`
   Prints the import log and the project slug at the end (expected `tekken4`; use what it prints).
   The app offers to install PS2 compilers. They are not needed to read m2c drafts.
3. **Proprietary compilers** (CodeWarrior for PS2) need the user's licence acceptance in the web UI
   (`http://127.0.0.1:6464/`, sign-in code via `docker/serve.sh logs`). Ask the user. Never accept a
   licence for them.

## 2. Compiler (only for reading code patterns)

Verified (plan §1): stripped, no `.comment`, g++ 2.9x RTTI and `.gcc_except_table`, so EE-GCC 2.9x is
inferred (Sony 2.96 or SN 2.95.x). It helps to recognise idioms (delay-slot filling, switch tables, inlined
`memcpy` as `lq`/`sq`). Confirming it by matching is not required.

## 3. Connect this agent to the project

```sh
docker/mcp-connect.sh tekken4     # use the slug from the import; revokes the previous (demo) connection
```

Restart opencode, then call `project_info` and check it names Tekken 4.
One connection = one agent identity: don't share it between parallel opencode sessions.

## 4. Reading a function

1. `claim_function` (or the read-only tools) gives the assembly, callers/callees, data, notes and an m2c draft.
   Release it afterwards (`release_function`) so the server stays clean.
2. Understand what it does. Cross-check by running it in the interpreter
   (`t4r_diffharness … --call <addr> … --trace`, skill `t4r-research`).
3. Write the facts down (inputs, outputs, algorithm, constants, order of float operations, addresses), not
   the code. Names you are confident in can go into the server (`rename_symbol`) and into the spec.

## 5. PS2 facts that matter here (from `guide("ps2")`)

- EE (R5900): 128-bit `lq`/`sq` and MMI ops (`pcpyld`, `paddw`, …) come from inlined memcpy/memset or
  vector code. Three-operand `mult`/`madd` exist.
- The FPU is single precision only. Calls to `__adddf3`/`__muldf3` mean a `double` or a literal without `f`.
- `daddu`/`dsll32`/`ld`/`sd` mean 64-bit ints. In ee-gcc `long` is 64-bit.
- COP2 (`vadd.xyzw`, `qmfc2`, `qmtc2`) is VU0 macro mode from SDK inline helpers. Use the project's macros.
- Small data is `$gp`-relative (often `-G8`), so declare externs with their real sizes. CodeWarrior uses
  `-sdatathreshold 8`.
- Sony libraries (libgraph, libdma, libpad, libcdvd, libkernl, libsd, libvu0) are linked libraries. The
  reimplementation replaces them with SDL3 and native code; only what the game asks of them matters.
- C++ is limited to the 5 `HiFilm*Mode` replay classes. Use `get_class` for their layouts.

Other guides worth reading when relevant: `mips`, `m2c`, `data`, `structs`, `naming`, `cpp`, `similarity`.

## 6. Bookkeeping

- Nothing from `data/` is committed. Facts go into `docs/`, and their source is noted ("m2c draft read,
  confirmed with the interpreter").
- Update `docs/HANDOFF.md` when something significant is understood.
- Leave no stray containers. `docker/serve.sh stop` only if the user asks. The server is shared state.
