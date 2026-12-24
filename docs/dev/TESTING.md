# Testing and checks

| Check | Command (host) | Needs the disc | Runs in |
|---|---|---|---|
| Tree guard: no game data, no decompiler output | `docker/dev.sh python3 -I tools/check_tree.py .` | no | pre-commit, CI |
| Original program's code in the tree | `docker/dev.sh python3 -I tools/check_program_code.py . "/game/SLUS-20328 (1.00).iso"` | yes | pre-commit |
| Code checker self-test | `docker/dev.sh python3 -I tools/check_program_code.py --self-test` | no | CI (and as part of the scan) |
| Build + interpreter self-tests | `docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'` then `docker/dev.sh ./build/dev/t4r_diffharness --selftest` | no | pre-commit, CI |
| The game's floats beside the PS2's | `docker/dev.sh ./build/dev/t4r_float_test`; whole fights: `docker/dev.sh python3 -I tools/fight_diff/compare.py build/dev "/game/SLUS-20328 (1.00).iso"` | no; yes | by hand, after touching `core/base/ee_float.h` or where `ee::Chopping` is |
| Differential tests against the original | `docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" [filter]` | yes | by hand, after porting a routine |
| Movies: interleave, picture, sound | `docker/dev.sh sh -c 'T4R_DISC="/game/SLUS-20328 (1.00).iso" ./build/dev/t4r_video_tests'` | yes | by hand |

- **Pre-commit hook** `.githooks/pre-commit`. Enable it once per clone with `git config core.hooksPath .githooks`.
  It takes the disc from `$T4R_DISC`, otherwise the first `game/*.iso`, and refuses the commit without a disc.
  Never bypass it (`--no-verify`).
- **CI**: none. `.github/workflows/ci.yml` was removed 2026-12-09 (Angelo: the GitHub Actions budget is
  spent). The disc-free checks it ran (tree guard, checker self-test, build, interpreter self-tests) are
  covered locally by the pre-commit hook and the commands in this file.
- Unit tests that read real data (from J1 on) take the disc from `T4R_DISC` and skip without it.
