# Working on honmaru (the Tekken 4 Reimplementation, formerly T4R)

An open-source **native reimplementation of the Tekken 4 engine** (PS2, NTSC-U `SLUS_203.28`) for modern
platforms, built **the way [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) was built**. It is
not an emulator, a recompilation or a decompilation. The player brings their own disc; everything is read from
it at runtime. First target: **Linux x86-64**. Windows, PS Vita and later 3DS follow, each with Angelo's go.

## Resuming the project

Before changing code, running a tool or starting research, read **[docs/HANDOFF.md](docs/HANDOFF.md)**
(current state and next step), then **[docs/PLAN-2026-12-02.md](docs/PLAN-2026-12-02.md)** (method, milestones
J0–J11, decisions), then **[docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)** (the rules and the
research loop). Where the handoff and the plan disagree, the handoff wins. Angelo's recent instructions take
precedence over both.

- Mark facts in docs as **verified** (with the command), **inferred**, or **unknown**. Never claim a working
  feature, a match with the original, a gain or a validation without proof (a harness run, a test, a capture).
- Update `docs/HANDOFF.md` after any significant result (milestone criterion met, format decoded, spec written,
  new blocker, decision taken), keeping earlier entries. Decisions are Angelo's: record the answer and the date
  in the plan's §7, and don't act on an open one.
- English in all repo docs and code. No subagents, recurring automation or publishing (releases, posts,
  anything beyond `git push`) without Angelo's agreement.

## Ground rules

1. **Never commit original code** in any form: no disassembly, no Ghidra/m2c/decompdecomp output, nothing
   transcribed from them. Write down *facts* (layouts, constants, algorithms, order of operations, addresses) in
   `docs/specs/` or `docs/FORMATS.md`, then implement from the facts. Run
   `docker/dev.sh python3 -I tools/check_program_code.py . "/game/SLUS-20328 (1.00).iso"` before committing:
   exit 3 means findings. The pre-commit hook `.githooks/pre-commit` runs it plus the interpreter self-tests
   (enable per clone: `git config core.hooksPath .githooks`). Never bypass it with `--no-verify`.
2. **Never commit game data**: not `game/`, not extracted files, not test fixtures, not dumps or captured
   outputs. Tests that need real data read the user's disc at test time (`T4R_DISC`) and skip without it.
   Tool output goes to `build/` (gitignored).
3. **The fight core is exact.** Game logic is ported routine by routine in the original's order of operations,
   with PS2 float rounding (`core/base/ee_float.h`), and every ported routine gets a differential test
   (`tools/diffharness`, `docs/dev/DIFF_HARNESS.md`). "Looks right" is not verification. The tests use the exact
   build of the core; the game's own differ at the largest numbers only (Angelo, 2026-12-24: `docs/dev/GAME_FLOATS.md`).
4. **The agent runs on the host; every tool runs in Docker.** Never install anything on the host (no `pip`,
   `uv tool`, `npm -g`, `dnf`, nothing in `~/.local`). Use `docker/dev.sh` (C++/CMake/Python/rabbitizer). If a
   tool is missing, add it to `docker/dev.Dockerfile` (`docker rmi tekken4-dev:local`; the script rebuilds it).
5. **Copied code keeps its notice.** Code from GT3 Revisited (MIT) is listed in `THIRD-PARTY-NOTICES.md`.
   Add a row when copying more, and keep the "Adapted from GT3 Revisited" header comment in the file.
6. **Clean up**: one-shot containers use `--rm`. `docker/serve.sh status` shows the decompdecomp server if it
   is running.

## Layout

| Path | What it is | In git |
| --- | --- | --- |
| `core/base/` | Byte helpers and PS2 single-precision semantics (`ee_float.*`), from GT3 Revisited | yes |
| `tools/re/` | RE toolkit: function bounds, RTTI, SDK labels, xrefs, disassembly, symbols, from the disc (`docs/dev/RE_TOOLKIT.md`) | yes |
| `tools/diffharness/` | R5900 interpreter + differential tests against the original (`docs/dev/DIFF_HARNESS.md`) | yes |
| `tools/check_program_code.py` | Finds the program's instruction words in the tree (rule 1, needs the disc) | yes |
| `tools/check_tree.py` | Disc-free guard: no game data, no decompiler output (`FUN_`, `undefined4`, `param_1`, …) | yes |
| `tools/ghidra/` | Ghidra headless scripts and runner (`docs/dev/GHIDRA.md`) | yes |
| `core/` | The game, platform-free (`docs/ARCHITECTURE.md`; `tools/check_core.py` keeps it so) | yes |
| `ports/common/`, `ports/linux/` | What a machine gives the game; the PC port, `t4r`, for Linux and Windows | yes |
| `CMakeLists.txt` | The core, one port (`-DT4R_PORT=linux` or `none`), the developer tools | yes |
| `docs/` | `HANDOFF.md`, `PLAN-*.md`, `REVERSE_ENGINEERING.md`, `ARCHITECTURE.md`, `FORMATS.md`, `formats/`, `specs/`, `behaviour/`, `dev/` | yes |
| `docker/dev.Dockerfile`, `docker/dev.sh` | Dev image `tekken4-dev:local`; one-shot commands with the repo at `/work` and the game at `/game` (read-only) | yes |
| `docker/windows.Dockerfile`, `windows.sh`, `release-windows.sh` | The Windows build, made on Linux with MinGW and tried in Wine (`docs/dev/WINDOWS.md`) | yes |
| `docker/ghidra.Dockerfile`, `docker/ghidra.sh` | Ghidra 12.2 + R5900 extension (`tekken4-ghidra:local`); project in `build/ghidra` | yes |
| `docker/decompdecomp.Dockerfile`, `serve.sh`, `host-build.sh`, `mcp-connect.*` | Optional analysis aid: the decompdecomp server (m2c drafts, callers) over MCP | yes |
| `.agents/skills/` | Agent procedures (opencode loads them; `.claude/skills` links them) | yes |
| `.githooks/pre-commit` | Code checker + self-tests before every commit (Docker) | yes |
| `THIRD-PARTY-NOTICES.md` | What was copied from GT3 Revisited, and its MIT licence | yes |
| `game/` | The user's own disc image (`/game` in containers) | never |
| `build/` | Builds and every tool output derived from the disc | never |
| `data/` | decompdecomp's home and projects (they contain decompiler output) | never |
| `opencode.json`, `data/mcp-connection.json` | MCP connection with its bearer token | never |

## Everyday commands

```sh
# Build tools and run the interpreter self-tests
docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'
docker/dev.sh ./build/dev/t4r_diffharness --selftest

# Analyse the program from the disc (reports in build/re)
docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re

# Read a function in Ghidra (import once; the C is for reading only, rule 1)
docker/ghidra.sh import
docker/ghidra.sh decompile <addr|name>...
docker/ghidra.sh xrefs <addr|name>...

# Run an original function in the interpreter
docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" --call <hexaddr> i:1 f:0.5 --trace

# Before committing (the pre-commit hook runs all of this; docs/dev/TESTING.md)
docker/dev.sh python3 -I tools/check_tree.py .
docker/dev.sh python3 -I tools/check_core.py .
docker/dev.sh python3 -I tools/check_core.py .
docker/dev.sh python3 -I tools/check_program_code.py . "/game/SLUS-20328 (1.00).iso"
```

The research loop (find → spec → implement → verify) is the skill `.agents/skills/t4r-research/SKILL.md`.

## Working autonomously

Angelo wants the agent to work with as little supervision as possible. Within the rules above, go ahead without
asking:

- pick the next step from `docs/HANDOFF.md` and the plan's milestones;
- research, write specs and code, run any tool in Docker;
- build images listed in `docker/`;
- commit and push to `origin` whenever you want (Angelo, 2026-12-02), on `main` or on branches. The
  pre-commit hook must pass. Commit in small, self-describing steps, and push after each meaningful one so CI
  runs.
- **Sign every commit as Qwen Flash Next.** Keep the repository's git identity as the author (don't change
  `git config`), and end every commit message with this trailer, after a blank line:

  ```
  Co-Authored-By: Qwen Flash Next <qwen-flash-next@noreply.invalid>
  ```

  Subject line in English, imperative, ≤ 72 characters, with the milestone when it helps
  (`J1: read the DATA.BIN table of contents`).

Ask only for:

- an open decision (plan §7);
- force-pushing, rewriting pushed history, deleting remote branches or tags, releases or any other publishing;
- installing anything outside Docker;
- accepting a licence;
- anything destructive outside `build/`.

When you are blocked, write the blocker in `docs/HANDOFF.md` and move to the next independent task.
