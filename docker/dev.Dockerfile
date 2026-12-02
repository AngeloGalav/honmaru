# Development image for the engine and its tools: C++20 toolchain, CMake/Ninja, Python with rabbitizer
# (R5900 disassembly for tools/re). Nothing is installed on the host; docker/dev.sh runs commands in it.
# SDL3 and the renderer's dependencies get added here when the engine skeleton needs them (plan J2).
FROM docker.io/library/ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates git build-essential g++ cmake ninja-build pkg-config \
      python3 python3-venv zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

# Python tools run in isolated mode (python3 -I) with this venv's interpreter.
RUN python3 -m venv /opt/venv && /opt/venv/bin/pip install --no-cache-dir rabbitizer==1.16.2
ENV PATH=/opt/venv/bin:$PATH \
    HOME=/tmp \
    PYTHONDONTWRITEBYTECODE=1
WORKDIR /work
