# Dockerfile for running ascii-chat tests on Windows via Docker
# Uses Arch Linux for a lightweight container with the full Catch2 test suite.

FROM rust:1.89.0-slim-bookworm AS raplace-toolchain
FROM archlinux:latest

# Host toolchain for the pinned Raplace submodule.
COPY --from=raplace-toolchain /usr/local/rustup /opt/raplace-rustup
COPY --from=raplace-toolchain /usr/local/cargo/bin /opt/raplace-rust/bin
ENV RUSTUP_HOME=/opt/raplace-rustup
ENV PATH="/opt/raplace-rust/bin:${PATH}"

# Initialize pacman keyring (required for package verification)
RUN pacman-key --init && pacman-key --populate archlinux

# Use Clang as the default compiler, Ninja as default generator
ENV CC=clang \
    CXX=clang++ \
    CMAKE_GENERATOR=Ninja \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8 \
    TESTING=1 \
    ASAN_SYMBOLIZER_PATH=/usr/bin/llvm-symbolizer

# Configure ccache for Docker volume caching
# CCACHE_DIR: Cache directory (will be mounted as volume)
# CCACHE_UMASK: Ensure cache files are accessible
# CCACHE_HARDLINK: Use hard links to save space
# CCACHE_NLEVELS: Hash directory levels (default 2 is optimal)
ENV CCACHE_DIR=/ccache \
    CCACHE_UMASK=002 \
    CCACHE_HARDLINK=true \
    CCACHE_NLEVELS=2

# Install git first (needed for install-deps.sh to work)
RUN pacman -Sy --noconfirm git

# Copy install-deps.sh and run it with modifications for Docker:
# - Skip git submodule commands (source mounted at runtime, submodules on host)
# - Add --noconfirm for non-interactive pacman installs
# - Remove sudo (running as root in Docker)
COPY scripts/install-deps.sh /tmp/install-deps.sh
RUN sed -i 's/\r$//' /tmp/install-deps.sh && \
    chmod +x /tmp/install-deps.sh && \
    sed -i 's/git submodule update --recursive --init --depth 1/true/' /tmp/install-deps.sh && \
    sed -i 's/pacman -S /pacman -S --noconfirm /g' /tmp/install-deps.sh && \
    sed -i '/run_uv sync --project/d' /tmp/install-deps.sh && \
    sed -i '/mmmbed_go_mod=/,/^echo ""$/d' /tmp/install-deps.sh && \
    sed -i '/# Vite+ supplies/,$d' /tmp/install-deps.sh && \
    /tmp/install-deps.sh

# Install additional packages needed for Docker testing/packaging
# These are not in install-deps.sh but required for the test environment
RUN pacman -S --noconfirm --needed \
  which \
  openssh \
  gnupg \
  patch \
  systemd \
  systemd-sysvcompat \
  libc++ \
  libc++abi \
  python-pyte \
  python-pexpect \
  python-pillow \
  ttf-dejavu \
  && pacman -Scc --noconfirm \
  && rm -rf /var/cache/pacman/pkg/* /tmp/* /var/tmp/*

# uv manages the locked Python test environment in the build tree.
COPY --from=ghcr.io/astral-sh/uv:0.13.1 /uv /usr/local/bin/uv

# Set working directory
WORKDIR /app

# Default command builds and runs tests with ctest
CMD ["sh", "-c", "cmake --preset docker && cmake --build build_docker --target all tests && ctest --test-dir build_docker --output-on-failure --parallel 0"]
