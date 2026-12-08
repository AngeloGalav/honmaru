# honmaru: a Tekken 4 Reimplementation

**honmaru** (本丸, the keep of a Japanese castle) is an open-source native reimplementation of the Tekken 4
engine (PS2, NTSC-U `SLUS-20328`) for modern platforms, built the way [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) was built. It is not an emulator.
It contains no game code, data or assets: you need your own copy of the game, and everything is read from your
disc image at runtime. (The internal `t4r_*` tool and target names keep the project’s earlier name, T4R.)

**Status:** J0–J6 done — research tooling, disc and `DATA.BIN` archive, engine skeleton, assets (characters,
stages, the motion codec), the fight core (frame data, damage, reactions, hit and hurt boxes — bit-exact in
the differential harness), presentation and sound decoding, and the game flow: the engine boots to the title,
and the menus, character select, options, saves (incl. PS2 card import) and every ladder — Arcade through
Training — run end to end, ending and results included. **A Linux preview tarball is built by CI**
(`docker/release.sh`); see [docs/KNOWN_DIFFERENCES.md](docs/KNOWN_DIFFERENCES.md) for what is still stand-in
— most notably, player input does not drive the fighters in a fight yet (the command-recognition port is the
next track) and FMV movies are placeholders.
See [docs/HANDOFF.md](docs/HANDOFF.md) and [docs/PLAN-2026-12-02.md](docs/PLAN-2026-12-02.md).

- How the work is done: [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)
- Planned engine: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- What differs from the original: [docs/KNOWN_DIFFERENCES.md](docs/KNOWN_DIFFERENCES.md)
- Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)
- Third-party code: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)

Tekken is a trademark of Bandai Namco Entertainment. This project is not affiliated with or endorsed by it.
