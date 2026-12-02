# Ghidra headless with the PS2 (R5900) language, for reading SLUS_203.28. Image tekken4-ghidra:local.
# The project and every output live in build/ghidra (gitignored). Used through docker/ghidra.sh.
# Ghidra 12.2 needs JDK 25 (application.java.min=25): Eclipse Temurin 25 on Ubuntu 24.04.
FROM eclipse-temurin:25-jdk-noble

ARG GHIDRA_URL=https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.2_build/ghidra_12.2_PUBLIC_20261016.zip
ARG GHIDRA_SHA256=2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67
# chaoticgd/ghidra-emotionengine-reloaded v2.1.39, build for Ghidra 12.2 (language r5900:LE:32:default)
ARG EER_URL=https://github.com/chaoticgd/ghidra-emotionengine-reloaded/releases/download/v2.1.39/ghidra_12.2_PUBLIC_20261029_ghidra-emotionengine-reloaded.zip
ARG EER_SHA256=68a5657c54252ebd6075ebeb26d7bdec1881d18da4d053f62d9a040cb1de70c6

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates curl unzip python3 \
    && rm -rf /var/lib/apt/lists/*

RUN curl -fsSL -o /tmp/g.zip "$GHIDRA_URL" && echo "$GHIDRA_SHA256  /tmp/g.zip" | sha256sum -c - \
    && unzip -q /tmp/g.zip -d /opt && mv /opt/ghidra_* /opt/ghidra && rm /tmp/g.zip \
    && curl -fsSL -o /tmp/e.zip "$EER_URL" && echo "$EER_SHA256  /tmp/e.zip" | sha256sum -c - \
    && unzip -q /tmp/e.zip -d /opt/ghidra/Ghidra/Extensions && rm /tmp/e.zip \
    && /opt/ghidra/support/sleigh -a /opt/ghidra/Ghidra/Extensions/ghidra-emotionengine-reloaded/data/languages \
    && chmod -R a+rX /opt/ghidra

# Heap for headless runs (override with GHIDRA_MAXMEM on the host; docker/ghidra.sh passes it).
ENV GHIDRA_MAXMEM=4G GHIDRA_HOME=/opt/ghidra PATH=/opt/ghidra/support:$PATH PYTHONDONTWRITEBYTECODE=1
WORKDIR /work
