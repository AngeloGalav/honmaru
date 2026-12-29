# Contributing

1. Read `docs/REVERSE_ENGINEERING.md`. **No original code, disassembly or decompiler output, and no game
   data**, in any commit. Facts (layouts, constants, algorithms, addresses) go in `docs/`.
2. Everything builds and runs in Docker: `docker/dev.sh` (see `AGENTS.md`, "Everyday commands").
3. Game logic is verified against the original with the differential harness (`docs/dev/DIFF_HARNESS.md`).
4. Enable the hook once per clone (`git config core.hooksPath .githooks`). It runs these before each commit
   (disc from `T4R_DISC` or `game/`):
   ```sh
   docker/dev.sh python3 -I tools/check_program_code.py . "/game/<your image>.iso"   # exit 0
   docker/dev.sh ./build/dev/t4r_diffharness --selftest
   ```
5. Code copied from other projects keeps its licence notice and gets a row in `THIRD-PARTY-NOTICES.md`.
   Its licence has to allow use under the GPL, version 3, which is this project's ([LICENSE](LICENSE)); what you contribute comes under it too.
