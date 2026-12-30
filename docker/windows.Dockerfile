# The Windows build of the game, made on Linux: MinGW-w64 (GCC), SDL3 and FFmpeg for it, and Wine to try the program.
# Nothing is installed on the host; docker/windows.sh runs commands in it.
FROM docker.io/library/ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates git make cmake ninja-build pkg-config nasm python3 zip glslang-tools \
      g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 libz-mingw-w64-dev \
      wine64 wine xvfb xauth libvulkan1 mesa-vulkan-drivers \
 && rm -rf /var/lib/apt/lists/*

# What CMake needs to know to build for Windows; docker/windows.sh passes it on.
RUN printf '%s\n' \
      'set(CMAKE_SYSTEM_NAME Windows)' \
      'set(CMAKE_SYSTEM_PROCESSOR x86_64)' \
      'set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)' \
      'set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)' \
      'set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)' \
      'set(CMAKE_FIND_ROOT_PATH /opt/windows /usr/x86_64-w64-mingw32)' \
      'set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)' \
      'set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)' \
      'set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)' \
      'set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)' > /opt/windows.cmake

# MinGW's thread library goes into whatever uses it: a player has no DLL of it.
RUN rm /usr/x86_64-w64-mingw32/lib/libwinpthread.dll.a /usr/x86_64-w64-mingw32/lib/libpthread.dll.a

# FFmpeg builds some helpers for the machine it is built on.
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev && rm -rf /var/lib/apt/lists/*

# SDL3 and FFmpeg: the same versions and the same parts as in dev.Dockerfile. SDL is linked in, FFmpeg stays in DLLs of its own (LGPL, D14).
ARG SDL3_VERSION=release-3.4.22
RUN git clone --depth 1 --branch ${SDL3_VERSION} https://github.com/libsdl-org/SDL /tmp/sdl3 \
 && cmake -S /tmp/sdl3 -B /tmp/sdl3/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=/opt/windows.cmake \
      -DCMAKE_INSTALL_PREFIX=/opt/windows -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
 && cmake --build /tmp/sdl3/build \
 && cmake --install /tmp/sdl3/build \
 && rm -rf /tmp/sdl3
ARG FFMPEG_VERSION=n7.1
RUN git clone --depth 1 --branch ${FFMPEG_VERSION} https://git.ffmpeg.org/ffmpeg /tmp/ffmpeg \
 && cd /tmp/ffmpeg \
 && ./configure --prefix=/opt/windows --enable-cross-compile --cross-prefix=x86_64-w64-mingw32- --cc=x86_64-w64-mingw32-gcc-posix \
      --arch=x86_64 --target-os=mingw32 --pkg-config=pkg-config --enable-shared --disable-static \
      --disable-pthreads --enable-w32threads --extra-ldflags=-static-libgcc \
      --disable-gpl --disable-doc --disable-programs --disable-autodetect \
      --disable-everything --enable-parser=mpegvideo --enable-decoder=mpeg2video \
 && make -j"$(nproc)" \
 && make install \
 && rm -rf /tmp/ffmpeg

ENV PKG_CONFIG_LIBDIR=/opt/windows/lib/pkgconfig HOME=/tmp WINEDEBUG=-all WINEARCH=win64
WORKDIR /work
