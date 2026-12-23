# Development image for the engine and its tools: C++20 toolchain, CMake/Ninja, Python with rabbitizer
# (R5900 disassembly for tools/re). Nothing is installed on the host; docker/dev.sh runs commands in it.
FROM docker.io/library/ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates git build-essential g++ cmake ninja-build pkg-config nasm \
      python3 python3-venv zlib1g-dev \
      libx11-dev libxext-dev libxcursor-dev libxrandr-dev libxi-dev libxss-dev libxfixes-dev \
      libxtst-dev libxrender-dev libasound-dev libpulse-dev \
      libvulkan1 mesa-vulkan-drivers glslang-tools xvfb openbox xdotool gdb \
 && rm -rf /var/lib/apt/lists/*

# lavapipe (the Mesa software Vulkan driver in mesa-vulkan-drivers) gives SDL_GPU a device inside
# Docker and CI, so the renderer can be verified headless (VK_ICD_FILENAMES selects it).
# glslang-tools compiles the renderer's GLSL to SPIR-V (tools/shaders/gen.sh).
# xvfb, openbox and xdotool give the game a real X11 window to resize and close in tests; gdb reads crashes.

# SDL3 (pinned tag), the engine's only platform layer (docs/ARCHITECTURE.md). Built static; the
# dummy/offscreen video drivers make the engine run headless (--shot, tests) inside Docker and CI,
# and the X11 and ALSA/PulseAudio backends (dlopened at runtime; their -dev packages are needed
# only to build) let the same binary open a window and make sound on a desktop.
# find_package(SDL3) finds it under /usr/local.
ARG SDL3_VERSION=release-3.4.22
RUN git clone --depth 1 --branch ${SDL3_VERSION} https://github.com/libsdl-org/SDL /tmp/sdl3 \
 && cmake -S /tmp/sdl3 -B /tmp/sdl3/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
      -DSDL_X11=ON -DSDL_WAYLAND=OFF -DSDL_OFFSCREEN=ON \
 && cmake --build /tmp/sdl3/build \
 && cmake --install /tmp/sdl3/build \
 && rm -rf /tmp/sdl3

# FFmpeg (pinned tag), the MPEG-2 decoder for FMV playback (J6.5; D14: LGPL build, dynamically
# linked). Only the MPEG-2 video path is built: the movie records are raw MPEG-2 video elementary
# streams (modes.md §3), so the mpegvideo parser splits access units, the mpeg2video decoder
# decodes them and libswscale converts to RGBA. --disable-gpl keeps the library LGPL 2.1+, and the
# engine links the shared libraries dynamically so the user can swap them (THIRD-PARTY-NOTICES.md).
ARG FFMPEG_VERSION=n7.1
RUN git clone --depth 1 --branch ${FFMPEG_VERSION} https://git.ffmpeg.org/ffmpeg /tmp/ffmpeg \
 && cd /tmp/ffmpeg \
 && ./configure --prefix=/usr/local --enable-shared --disable-static \
      --disable-gpl --disable-doc --disable-programs --disable-autodetect \
      --disable-everything --enable-parser=mpegvideo --enable-decoder=mpeg2video \
 && make -j"$(nproc)" \
 && make install \
 && ldconfig \
 && rm -rf /tmp/ffmpeg

# Python tools run in isolated mode (python3 -I) with this venv's interpreter.
RUN python3 -m venv /opt/venv && /opt/venv/bin/pip install --no-cache-dir rabbitizer==1.16.2
# zstandard: PCSX2 save states (.p2s) store their members zstd-compressed (zip method 93), which
# Python 3.12's zipfile cannot read; tools/pcsx2_state falls back to this module.
RUN /opt/venv/bin/pip install --no-cache-dir zstandard==0.23.0
ENV PATH=/opt/venv/bin:$PATH \
    HOME=/tmp \
    PYTHONDONTWRITEBYTECODE=1
WORKDIR /work
