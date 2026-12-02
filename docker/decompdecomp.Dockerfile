# Toolchain image for the Tekken 4 (PS2) matching decomp: decompdecomp (RetroReversing fork),
# its judge and the PS2 compilers. Nothing is installed on the host.
#
# The agent (opencode) runs on the HOST and uses this image through:
#   docker/serve.sh       the decompdecomp server (MCP + web UI on 127.0.0.1:6464)
#   docker/host-build.sh  one-shot commands (decomp import, readelf, objdump, ...)
# Both mount the repo at /work and the game read-only at /game, and run as the host user.
FROM docker.io/library/ubuntu:24.04

ARG DECOMP_REF=v1.0.14-rr.1
ARG UV_VERSION=0.11.7
ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    UV_TOOL_DIR=/opt/uv/tools \
    UV_TOOL_BIN_DIR=/usr/local/bin \
    UV_PYTHON_INSTALL_DIR=/opt/uv/python \
    UV_NO_CACHE=1

# 32-bit runtime for old EE-GCC builds, build tools for decomprepair's Cython module,
# MIPS binutils for inspecting the ELF, git for project saves.
RUN dpkg --add-architecture i386 \
 && apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates curl git xz-utils zstd unzip file procps tini \
      build-essential python3.12 python3.12-dev \
      libc6:i386 libstdc++6:i386 zlib1g:i386 \
      binutils-mips-linux-gnu \
 && rm -rf /var/lib/apt/lists/*

RUN curl -fsSL "https://github.com/astral-sh/uv/releases/download/${UV_VERSION}/uv-x86_64-unknown-linux-gnu.tar.gz" \
      | tar -xz -C /usr/local/bin --strip-components=1

# The app itself, pinned to a release tag.
RUN uv tool install --python /usr/bin/python3.12 \
      "decompnet @ https://github.com/RetroReversing/decompdecomp/archive/refs/tags/${DECOMP_REF}.tar.gz" \
 && decomp --help >/dev/null

# State lives in the mounted repo (gitignored): compilers and wine prefix in data/home,
# decompdecomp projects in data/projects.
ENV HOME=/work/data/home \
    XDG_DATA_HOME=/work/data/home/.local/share \
    DECOMP_HOME=/work/data/projects \
    DECOMP_UPDATES=off \
    DECOMP_WINDOW=0 \
    DECOMP_TRAY=0 \
    DECOMP_DETECT_AGENTS=off
WORKDIR /work
ENTRYPOINT ["/usr/bin/tini", "--"]
CMD ["decomp", "serve", "--port", "6464"]
