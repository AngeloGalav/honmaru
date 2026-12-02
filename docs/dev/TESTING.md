# Testing and checks

| Check | Command (host) | Needs the disc | Runs in |
|---|---|---|---|
| Tree guard: no game data, no decompiler output | `docker/dev.sh python3 -I tools/check_tree.py .` | no | pre-commit, CI |
| Original program's code in the tree | `docker/dev.sh python3 -I tools/check_program_code.py . "/game/SLUS-20328 (1.00).iso"` | yes | pre-commit |
| Code checker self-test | `docker/dev.sh python3 -I tools/check_program_code.py --self-test` | no | CI (and as part of the scan) |
| Build + interpreter self-tests | `docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'` then `docker/dev.sh ./build/dev/t4r_diffharness --selftest` | no | pre-commit, CI |
| Differential tests against the original | `docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" [filter]` | yes | by hand, after porting a routine |

- **Pre-commit hook** `.githooks/pre-commit`. Enable it once per clone with `git config core.hooksPath .githooks`.
  It takes the disc from `$T4R_DISC`, otherwise the first `game/*.iso`, and refuses the commit without a disc.
  Never bypass it (`--no-verify`).
- **CI** `.github/workflows/ci.yml`: the disc-free checks on pushes to `main` and on pull requests, in the
  same dev image.
- Unit tests that read real data (from J1 on) take the disc from `T4R_DISC` and skip without it.
