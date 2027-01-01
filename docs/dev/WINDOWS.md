# The Windows build

J9, begun 2026-12-30. It is the PC port (`ports/linux/`) built with MinGW-w64 on Linux, in Docker: nothing is installed on the host, and no
Windows PC is needed to build it. **State: runs in Wine; nobody has started it on a real Windows yet.**

## Build it

```sh
docker/release-windows.sh    # the zip for players: build/release/honmaru-windows-x86_64-<date>.zip
```

While working on it:

```sh
docker/windows.sh sh -c 'cmake -S . -B build/windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/windows.cmake \
  -DCMAKE_BUILD_TYPE=Release -DT4R_PORT=windows && cmake --build build/windows --target t4r'
```

`docker/windows.Dockerfile` has the compiler, SDL3 (linked in), FFmpeg (DLLs of its own, D14) and Wine. The release script follows the DLLs
the program needs and stops if one of them is the compiler's, which no player has.

## What is different from Linux

- **Start**: drop the disc image on `t4r.exe`, or put one `.iso` beside it, or name it on the command line as on Linux.
- **No terminal**: what goes wrong is shown in a box (`T4R_NO_BOXES=1` for tests), and everything the program says goes to `log.txt` in
  `%APPDATA%\t4r`, with the saves and the settings. Started with an output to write to, it uses that.
- **Paths** are UTF-8 through the program's manifest (`ports/linux/windows/`), which Windows 10 has from version 1903 on.
- **`T4R_ONE_GAME`** (`core/base/bytes.h`): the game's own state is plain variables, as on the Vita. MinGW looks a thread's own variables up with a
  call at each use. The differential harness needs them apart, so it isn't built for Windows.
- **The processor's drawing** (`--software`) has no AVX2 version: MinGW can't choose one as the program starts. The graphics card's is the same.
- **Graphics** need Vulkan (the shaders are SPIR-V only). Direct3D 12 would need them translated.

## Checked, in Wine 9 (2026-12-30)

- An Arcade fight and the demo, 2,700 frames each with `--software`: all 18 pictures looked at (one in 300 frames) are the same to the byte as the Linux build's.
- The game's 32 MB at frame 2,400: 113 and 265 words differ, by less than one part in 100,000. They are bystanders' bones: their heads turn with the system's
  `sin` and `atan2` (`fighter_pose.cpp`, for the picture only), which round otherwise. None is in the fighters' own data.
- The picture through Vulkan (Mesa's processor driver), a folder with a name in German and Japanese, the image beside the program, no image, a wrong image,
  the log, the opening film.

**Unknown**: real Windows, graphics drivers, sound (tried with a silent output), gamepads, the full screen, how fast it is.
