# vim: set ft=dockerfile:
# Multi-stage Dockerfile for ascii-chat release builds (static musl binary)
# Build with: DOCKER_BUILDKIT=1 docker build -f docker/release.dockerfile -t zfogg/ascii-chat:release .
# Set version: DOCKER_BUILDKIT=1 docker build --build-arg VERSION=0.9.13 -f docker/release.dockerfile -t zfogg/ascii-chat:0.9.13 .

# ============================================================================
# Stage 1: Builder (deps image with all build tools and cached dependencies)
# ============================================================================
FROM rust:1.89.0-slim-bookworm AS raplace-toolchain
FROM zfogg/ascii-chat-deps:latest AS builder

# Host toolchain for the pinned Raplace submodule.
COPY --from=raplace-toolchain /usr/local/rustup /opt/raplace-rustup
COPY --from=raplace-toolchain /usr/local/cargo/bin /opt/raplace-rust/bin
ENV RUSTUP_HOME=/opt/raplace-rustup
ENV PATH="/opt/raplace-rust/bin:${PATH}"

# Accept VERSION build arg in builder stage
ARG VERSION=0.0.0
ARG SOURCE_COMMIT=docker-build
ARG TARGETARCH
ENV VERSION=${VERSION}
ENV SOURCE_COMMIT=${SOURCE_COMMIT}

# Use the source checkout's pinned submodules, not potentially stale copies
# from the dependency image. Keep its downloaded dependency cache.
RUN rm -rf /build/deps

# Copy fresh source (excludes .deps-cache/ via .dockerignore)
COPY . /build/

RUN test -f /build/deps/ascii-chat-deps/mdns/mdns.c && \
    test -f /build/deps/ascii-chat-deps/gotel/c/CMakeLists.txt

# Refresh the dependency image's configure cache against the current toolchain.
# Downloaded dependency sources remain cached outside the build tree.
# Create minimal .git structure so Ninja/CMake dependencies are satisfied
# Clean release builds show just version without dev/commit info
RUN --mount=type=cache,id=asciichat-deps-${TARGETARCH},target=/build/.deps-cache,sharing=locked \
    cd /build && \
    mkdir -p .git && \
    touch .git/HEAD .git/index && \
    export PROJECT_VERSION_OVERRIDE="${VERSION}" && \
    cmake --fresh --preset release-musl \
        -DUSE_MUSL=ON \
        -DASCIICHAT_ENABLE_ANALYZERS=OFF \
        -DASCIICHAT_BUILD_DOCS=ON \
        -DASCIICHAT_LIB_VERSION=${LIB_VERSION} && \
    cmake --build build/release-musl --target ascii-chat man1 && \
    cmake --install build/release-musl --prefix /tmp/install --component Runtime && \
    strip /tmp/install/bin/ascii-chat

# ============================================================================
# Stage 2: Runtime (minimal Alpine for static binary)
# ============================================================================
FROM alpine:latest

ENV DOCKERFILE_DEBIAN_FRONTEND=noninteractive

# Install only what's needed for static binary
RUN apk add --no-cache \
      ca-certificates curl wget unzip openssh-client gpg bash

# Copy only the static binary - no dependencies needed
COPY --from=builder /tmp/install/bin/ascii-chat /usr/local/bin/ascii-chat
COPY --from=builder /tmp/install/share/doc/ascii-chat /usr/local/share/doc/ascii-chat

# Copy entrypoint script
COPY docker/docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

# Create ACDS directory for keys
RUN mkdir -p /acds && chmod 755 /acds

# Copy SSH and GPG keys from build secrets
RUN --mount=type=secret,id=KEY_SSH,target=/run/secrets/KEY_SSH \
    --mount=type=secret,id=KEY_GPG,target=/run/secrets/KEY_GPG \
    cp /run/secrets/KEY_SSH /acds/key 2>/dev/null || true && \
    chmod 600 /acds/key 2>/dev/null || true && \
    cp /run/secrets/KEY_GPG /acds/key.gpg 2>/dev/null || true && \
    chmod 600 /acds/key.gpg 2>/dev/null || true

# Create non-root user
RUN adduser -D -u 1001 -s /bin/sh ascii && \
    mkdir -p /home/ascii/.config /home/ascii/.local/share && \
    chown -R ascii:ascii /home/ascii && \
    chown -R ascii:ascii /acds 2>/dev/null || true

# Create data directory for ACDS database (volume mount point)
RUN mkdir -p /data && chown ascii:ascii /data

USER ascii
WORKDIR /home/ascii

# 27224: ascii-chat TCP and QUIC/WebTransport UDP listener
# 27225: ACDS discovery service TCP listener
# 27226: ascii-chat WebSocket listener
# 27227: ACDS discovery-service WebSocket listener
# 27228: MCP HTTP listener
# 443: TLS WebSocket listener
EXPOSE 27224/tcp 27224/udp 27225/tcp 27226/tcp 27227/tcp 27228/tcp 443/tcp

ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]
CMD ["--help"]
