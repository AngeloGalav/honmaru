# honmaru: a Tekken 4 Reimplementation

**honmaru** (本丸, the keep of a Japanese castle) is an open-source native reimplementation of the Tekken 4
engine (PS2, NTSC-U `SLUS-20328`) for modern platforms, built the way [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) was built. It is not an emulator.
It contains no game code, data or assets: you need your own copy of the game, and everything is read from your
disc image at runtime. (The internal `t4r_*` tool and target names keep the project’s earlier name, T4R.)

**Status:** J0–J4 done — research tooling, disc and `DATA.BIN` archive, engine skeleton, assets (characters,
stages, the motion codec), and the fight core: frame data, damage, reactions, hit and hurt boxes, facing, pose
blending, the move clocks and the move-transition chain are ported and bit-exact in the differential harness.
J5 (presentation) is in progress: the fight renderer reproduces the `ko_match1` frame against the original's
screenshot (`docs/specs/j5_fight_frame.md`), and the sound track is opening. Nothing is playable yet.
See [docs/HANDOFF.md](docs/HANDOFF.md) and [docs/PLAN-2026-12-02.md](docs/PLAN-2026-12-02.md).

- How the work is done: [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)
- Planned engine: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)
- Third-party code: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)

Tekken is a trademark of Bandai Namco Entertainment. This project is not affiliated with or endorsed by it.
