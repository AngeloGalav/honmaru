# honmaru

**honmaru** (本丸, the keep of a Japanese castle) is an open-source reimplementation of the **Tekken 4** engine
for modern platforms. It runs on Linux and Windows; a PS Vita port is in the works.

It is not an emulator and not a recompilation: the game's logic has been worked out from the original and written
again in C++, the way [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) did it for Gran Turismo 3.

**There is nothing of the game in this repository.** You need your own copy of the disc: the PS2's US release,
`SLUS-20328`. Everything is read from its image while you play.

| ![Yoshimitsu throws Kazuya at the airport](docs/screenshots/airport.jpg) | ![Paul against Marduk on the beach](docs/screenshots/beach.jpg) |
| --- | --- |
| ![The character select](docs/screenshots/select.jpg) | ![Paul against Marduk, before the fight](docs/screenshots/versus.jpg) |

*honmaru on Linux, 1280 × 720.*

## What works

- **From start to end**: the opening film, the menus, the character select, the fights, the endings.
- **The modes**: Story Battle has been played through, from the prologue to the ending film. Arcade, Time Attack, Survival,
  Team Battle, VS Battle, Practice, Training, Tekken Force and the Theater are in, but not all of them have been
  played to the end by hand.
- **The fights**: moves, hits, throws, juggles, walls and the computer's fighters are ported routine by routine and
  [tested against the original](#is-it-really-the-same-game).
- **Sound**: music, voices, effects and the films' sound.
- **Saves**: options, unlocks, records and replays. You can bring your progress over from a PS2 memory card.

And what the console didn't have: the picture at your window's size, 16:9 and 16:10 with more of the stage at the
sides, smoothed edges, and modern gamepads.

[Known differences](docs/KNOWN_DIFFERENCES.md) lists, mode by mode, what is different and what hasn't been checked yet.

## Play it on Linux

You need a 64-bit PC with a fairly recent system (glibc 2.38: Ubuntu 24.04, Fedora 39, Debian 13 or newer) and your
disc image. A graphics card with Vulkan is best; without one the processor draws. Download
`honmaru-linux-x86_64-<version>.tar.gz` from the [releases](https://github.com/AngeloGalav/honmaru/releases), then:

```sh
tar xf honmaru-linux-x86_64-*.tar.gz
cd honmaru-linux-x86_64-*/
./play.sh "/path/to/your/disc.iso"
```

## Play it on Windows

You need 64-bit Windows 10 (version 1903) or later. Download and unpack `honmaru-windows-x86_64-<version>.zip` from the
[releases](https://github.com/AngeloGalav/honmaru/releases), then drop your disc image on `t4r.exe`. So far it has been tried
in Wine only, not on a real Windows PC.

(The program is called `t4r`, after the project's first name.)

### Build it yourself

With Docker, nothing else gets installed. The first time it also builds the Docker image, which takes a while.

```sh
docker/release.sh            # Linux:   build/release/honmaru-linux-x86_64-<date>.tar.gz
docker/release-windows.sh    # Windows: build/release/honmaru-windows-x86_64-<date>.zip
```

### Controls

| PS2 | Gamepad | Keyboard |
| --- | --- | --- |
| Directions | D-pad or left stick | Arrows |
| Square, Triangle | West, north button (Xbox X, Y) | S, A |
| Cross, Circle | South, east button (Xbox A, B) | Z, X |
| L1, R1 | Shoulder buttons | Q, W |
| L2, R2 | Triggers | 1, 2 |
| Start, Select | Start, Select | Enter, Backspace |

Start pauses a fight. Start and Select together leave a mode. F11 or Alt+Enter switches to the full screen, and Esc quits.
For two players, plug in a second gamepad, or give the keyboard to player two with `--keyboard-player-2`.

### Options

The resolution, the shape of the picture, vsync and the rest are in the game, under OPTIONS, DISPLAY. A few things
are set when you start it:

| Option | What it does |
| --- | --- |
| `--fullscreen` | starts on the full screen |
| `--width N --height N` | the window's size |
| `--supersample 1..4` | smoother edges for more work; 1 is the fastest |
| `--software` | draws with the processor, at the console's size |
| `--import-sys FILE` | takes options, unlocks and records from a PS2 save or memory card image |
| `--export-sys FILE` | writes them back when you quit |

## Platforms

| Platform | State |
| --- | --- |
| Linux x86-64 | Playable |
| PS Vita | Runs on the console, in a repository of its own. The goal is a steady 60 fps; some stages are close, others not yet |
| Windows | A first release, made on Linux and tried in Wine only: see [docs/dev/WINDOWS.md](docs/dev/WINDOWS.md) |
| 3DS | An idea for later |

What is planned after 1.0.0 is in [TODO.md](TODO.md): PAL discs and translations, ultra-wide screens, online play, texture packs, mods.

## Is it really the same game?

In a fighting game one wrong rounding can turn a hit into a miss, so "it looks right" isn't enough here. This
repository has an interpreter for the PS2's processor. It runs a routine of the original from your disc and ours
on the same input, and compares what they leave in memory, down to the last bit. The suite has some 1,600 tests, and all but two pass.

Two things to know:

- The tests use an exact build. The one you play does the PS2's arithmetic in a faster way that differs only for
  numbers far bigger than a fight should ever reach ([the details](docs/dev/GAME_FLOATS.md)).
- The picture is not held to the last bit: it is meant to look the same, or better.

## For developers

| Folder | What it is |
| --- | --- |
| `core/` | the game, free of any platform's code |
| `ports/` | what each machine gives it: window, graphics, sound, pads |
| `tools/` | the research tools and the tests against the original |
| `docs/` | how the original works, and how the work is done |

Everything builds and runs in Docker. To build the game and the tools, and run the tests that need no disc:

```sh
docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'
docker/dev.sh ./build/dev/t4r_diffharness --selftest
```

Good places to start:

- [CONTRIBUTING.md](CONTRIBUTING.md): the rules. The first one: no original code, no decompiler output, no game data
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how the engine is put together
- [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md): how a part of the original becomes a part of this
- [docs/dev/TESTING.md](docs/dev/TESTING.md): the tests
- [docs/FORMATS.md](docs/FORMATS.md) and [docs/specs/](docs/specs): what has been found out about the game
- [docs/HANDOFF.md](docs/HANDOFF.md): the work's diary, with the current state

## Licence

honmaru is free software under the [GNU General Public License, version 3](LICENSE): you may use, change and share
it, and what you share stays under the same licence, with its source. The parts taken from others keep their own
notices ([THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)). The licence covers this project's code and texts, not
Tekken 4, nor what the screenshots show of it.

## Credits

honmaru follows the method of **GT3 Revisited** and uses parts of its tools and code, under the MIT licence.
These and everything else that comes from others are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

Tekken is a trademark of Bandai Namco Entertainment. This project is not affiliated with or endorsed by it.
