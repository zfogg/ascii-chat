# Multi-stage Dockerfile for ascii-chat production builds
# Supports multi-arch: linux/amd64, linux/arm64
# Requires dependencies image: docker pull zfogg/ascii-chat-deps:latest
# Build with: DOCKER_BUILDKIT=1 docker build -f docker/Dockerfile -t zfogg/ascii-chat .

# ============================================================================
# Stage 1: Builder (based on deps image with all build tools)
# ============================================================================
FROM rust:1.89.0-slim-bookworm AS raplace-toolchain
FROM zfogg/ascii-chat-deps:latest AS builder

# Host toolchain for the pinned Raplace submodule.
COPY --from=raplace-toolchain /usr/local/rustup /opt/raplace-rustup
COPY --from=raplace-toolchain /usr/local/cargo/bin /opt/raplace-rust/bin
ENV RUSTUP_HOME=/opt/raplace-rustup
ENV PATH="/opt/raplace-rust/bin:${PATH}"

# Existing dependency images may predate the required ICU hostname support.
RUN apt-get update && apt-get install -y --no-install-recommends libicu-dev libfftw3-dev && \
    rm -rf /var/lib/apt/lists/*

# Ensure we have the environment set (inherited from deps image)
ENV SOURCE_COMMIT="docker-build"

# Use the source checkout's pinned submodules while retaining cached downloads.
RUN rm -rf /build/deps

# Copy source code (.dockerignore excludes .deps-cache/ so pre-cached deps from
# the deps image are preserved)
COPY . /build/

RUN test -f /build/deps/ascii-chat-deps/mdns/mdns.c && \
    test -f /build/deps/ascii-chat-deps/gotel/c/CMakeLists.txt

# Accept VERSION build arg from Docker build / Coolify
ARG VERSION=0.0.0
ENV VERSION=${VERSION}
ENV LIB_VERSION=0.3.0

# Build ascii-chat (Debug build, configure is fast because .deps-cache/ is pre-populated)
RUN cd /build && \
    mkdir -p .git && \
    touch .git/HEAD .git/index && \
    PROJECT_VERSION_OVERRIDE=${VERSION} \
    SOURCE_COMMIT="${SOURCE_COMMIT}" \
    make CMAKE_BUILD_TYPE=Debug \
      EXTRA_CMAKE_ARGS="-DUSE_MUSL=OFF -DASCIICHAT_ENABLE_ANALYZERS=OFF -DASCIICHAT_BUILD_DOCS=OFF -DASCIICHAT_LIB_VERSION=${LIB_VERSION}" && \
    make install CMAKE_BUILD_TYPE=Debug CMAKE_INSTALL_PREFIX=/usr/local

# Package the sanitizer runtime selected by CMake rather than assuming an LLVM version.
RUN mkdir -p /tmp/ascii-chat-sanitizers && \
    compiler="$(sed -n 's/^CMAKE_C_COMPILER:[^=]*=//p' /build/build/CMakeCache.txt)" && \
    test -n "$compiler" && \
    cp "$("$compiler" --print-resource-dir)"/lib/linux/libclang_rt.*.so /tmp/ascii-chat-sanitizers/

# ============================================================================
# Stage 2: Runtime
# ============================================================================
FROM ubuntu:24.04

# Prevent interactive prompts
ENV DEBIAN_FRONTEND=noninteractive

# Set up locale and minimal runtime dependencies
RUN apt-get update && \
    apt-get install -y --no-install-recommends locales ca-certificates && \
    localedef -i en_US -f UTF-8 en_US.UTF-8 && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

# Install minimal runtime dependencies for dynamically-linked Debug build
RUN apt-get update && \
    apt-get install -y --no-install-recommends \
      ca-certificates curl wget unzip openssh-client gpg yt-dlp \
      libportaudio2 libopus0 libsodium23 libzstd1 \
      libssl3 libfreetype6 libfontconfig1 libvterm0 libsqlite3-0 && \
    apt-get clean && rm -rf /var/lib/apt/lists/* /var/cache/apt/archives/* /var/tmp/*

# Copy installed files from builder
COPY --from=builder /usr/local /usr/local
COPY --from=builder /home/linuxbrew/.linuxbrew /home/linuxbrew/.linuxbrew
# Copy all system libraries from builder to get all runtime dependencies
COPY --from=builder /usr/lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu
# Debug builds need the sanitizer runtime selected by the builder's compiler.
COPY --from=builder /tmp/ascii-chat-sanitizers/ /usr/local/lib/

# Copy entrypoint script
COPY docker/docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
COPY docker/acds-entrypoint.sh /usr/local/bin/acds-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/acds-entrypoint.sh

# Create ACDS directory for keys
RUN mkdir -p /acds && chmod 755 /acds

# Copy SSH and GPG keys from build secrets
RUN --mount=type=secret,id=KEY_SSH,target=/run/secrets/KEY_SSH \
    --mount=type=secret,id=KEY_GPG,target=/run/secrets/KEY_GPG \
    cp /run/secrets/KEY_SSH /acds/key 2>/dev/null || true && \
    chmod 600 /acds/key 2>/dev/null || true && \
    cp /run/secrets/KEY_GPG /acds/key.gpg 2>/dev/null || true && \
    chmod 600 /acds/key.gpg 2>/dev/null || true

# Create non-root user for running ascii-chat
RUN useradd -m -u 1001 -s /bin/bash ascii && \
    mkdir -p /home/ascii/.config /home/ascii/.local/share && \
    chown -R ascii:ascii /home/ascii && \
    chown -R ascii:ascii /acds 2>/dev/null || true

# Create data directory for ACDS database (volume mount point)
RUN mkdir -p /data && chown ascii:ascii /data

# Switch to non-root user
USER ascii
WORKDIR /home/ascii

# Set library path to include Homebrew libraries and local lib directory
ENV LD_LIBRARY_PATH="/home/linuxbrew/.linuxbrew/lib:/usr/local/lib:/usr/lib/x86_64-linux-gnu"

# Expose default ports
# 27224: ascii-chat TCP and QUIC/WebTransport UDP listener
# 27225: ACDS discovery service TCP listener
# 27226: ascii-chat WebSocket listener
# 27227: ACDS discovery-service WebSocket listener
# 27228: MCP HTTP listener
# 443: TLS WebSocket listener
EXPOSE 27224/tcp 27224/udp 27225/tcp 27226/tcp 27227/tcp 27228/tcp 443/tcp

# Set entrypoint script (generates keys if not provided, then runs ascii-chat)
# Users can override the command in their deployment platform (Coolify, etc)
# Example: discovery-service 0.0.0.0 :: --key /acds/key
ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]

# Default command shows help
CMD ["--help"]
