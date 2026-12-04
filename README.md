# T4R: Tekken 4 Reimplementation

An open-source native reimplementation of the Tekken 4 engine (PS2, NTSC-U `SLUS-20328`) for modern platforms,
built the way [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) was built. It is not an emulator.
It contains no game code, data or assets: you need your own copy of the game, and everything is read from your
disc image at runtime.

**Status:** J0–J3 done — research tooling, disc and `DATA.BIN` archive, engine skeleton, and assets: characters,
stages and the motion codec are decoded and verified against the original (byte-compared or capture-checked).
J4 (fight core) is in progress: frame data, damage, reactions, hit and hurt boxes, facing, pose blending and
the move clocks are ported and bit-exact in the differential harness, and the move-transition chain is
specced. Nothing is playable yet. See [docs/HANDOFF.md](docs/HANDOFF.md) and [docs/PLAN-2026-12-02.md](docs/PLAN-2026-12-02.md).

- How the work is done: [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)
- Planned engine: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)
- Third-party code: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)

Tekken is a trademark of Bandai Namco Entertainment. This project is not affiliated with or endorsed by it.
