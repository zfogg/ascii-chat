# Unified Dockerfile for all web applications (www, discovery, web)
# Builds all three apps in a single image with a single Caddy instance

ARG SOURCE_COMMIT
ARG NODE_ENV=development
ARG SSH_PUBLIC_KEY
ARG GPG_PUBLIC_KEY

# ============================================
# Base stage - install dependencies
# ============================================
FROM rust:1.89.0-slim-bookworm AS raplace-toolchain
FROM node:24-bookworm-slim AS base

ARG SOURCE_COMMIT

# Install bash, curl, git, wget, and pnpm
RUN apt-get update && apt-get install -y --no-install-recommends bash curl git wget unzip ca-certificates && npm install -g pnpm@12.18.0 && rm -rf /var/lib/apt/lists/*

WORKDIR /app
ENV PATH="/app/node_modules/.bin:${PATH}"

# Copy dependency files first for layer caching
COPY pnpm-lock.yaml pnpm-lock.yaml
COPY pnpm-workspace.yaml pnpm-workspace.yaml
COPY package.json ./
COPY web/ web/
COPY src/web/renderer/package.json src/web/renderer/package.json

# Use the workspace-pinned Vite+ CLI. The image context has no Git hooks to configure.
RUN pnpm install --frozen-lockfile --ignore-scripts

# Copy everything (node_modules excluded via .dockerignore)
COPY . .
ENV DPRINT_INSTALL=/opt/dprint
RUN bash scripts/install-deps.sh --package dprint
ENV PATH=/opt/dprint/bin:$PATH

# Pass SOURCE_COMMIT as environment variable for build-time use
ENV SOURCE_COMMIT=${SOURCE_COMMIT}

# Render the shared web assets inside the build context before checks or builds.
FROM base AS templates
COPY --from=raplace-toolchain /usr/local/rustup /opt/raplace-rustup
COPY --from=raplace-toolchain /usr/local/cargo/bin /opt/raplace-rust/bin
ENV RUSTUP_HOME=/opt/raplace-rustup
ENV PATH="/opt/raplace-rust/bin:${PATH}"
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake && rm -rf /var/lib/apt/lists/*
RUN --mount=type=cache,target=/root/.cargo/registry \
    cmake -DSOURCE_DIR=/app -DPACKAGE_DIR=deps/raplace -DSCOPE=web -P deps/raplace/cmake/Raplace.cmake

# ============================================
# Builder stage - build ALL three apps
# ============================================
FROM templates AS builder

ARG SSH_PUBLIC_KEY
ARG GPG_PUBLIC_KEY

ENV VERCEL=1
ENV SSH_PUBLIC_KEY=${SSH_PUBLIC_KEY}
ENV GPG_PUBLIC_KEY=${GPG_PUBLIC_KEY}
ENV ASCII_CHAT_WASM_USE_PREBUILT=1

# Run all checks
RUN dprint check web/ && cd web && vp check --no-fmt

# Build all sites
RUN cd web && vp run build:websites

# ============================================
# Production stage - serve all apps with Caddy
# ============================================
FROM caddy:alpine AS caddy

FROM node:24-bookworm-slim

ARG NODE_ENV=development

ENV NODE_ENV=${NODE_ENV}

RUN apt-get update && apt-get install -y --no-install-recommends curl && npm install -g pnpm@12.18.0 && rm -rf /var/lib/apt/lists/*

COPY --from=caddy /usr/bin/caddy /usr/local/bin/caddy

WORKDIR /app/web

# Copy built apps
COPY --from=builder /app/web/www ./www
COPY --from=builder /app/web/discovery ./discovery
COPY --from=builder /app/web/web ./web

# Copy node_modules for www API server runtime deps
COPY --from=builder /app/node_modules /app/node_modules

# Copy unified Caddyfile
COPY web/Caddyfile /etc/caddy/Caddyfile

# Expose port 80 (Caddy serving all three apps)
EXPOSE 80

# Run API server and Caddy together
CMD ["sh", "-c", "node www/api.ts & caddy run --config /etc/caddy/Caddyfile"]

# Health check
HEALTHCHECK --interval=30s --timeout=1.5s --start-period=3s --retries=3 \
  CMD curl -f http://localhost/ || exit 1
