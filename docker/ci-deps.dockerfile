# Native dependency stage prepended to the release Dockerfile in CI. BuildKit
# caches it separately for each runner architecture.
FROM ubuntu:24.04 AS ascii-chat-ci-deps
ENV DEBIAN_FRONTEND=noninteractive CI=true
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl git wget sudo gnupg python3 python3-venv \
    software-properties-common build-essential unzip xz-utils && \
    rm -rf /var/lib/apt/lists/*
COPY scripts/install-deps.sh /tmp/install-deps.sh
RUN bash /tmp/install-deps.sh --update-alternatives-llvm=true \
    --package llvm --package coreutils --package pkg-config --package make \
    --package autoconf --package automake --package libtool --package go \
    --package ninja --package meson --package gperf --package musl --package nasm \
    --package zstd --package zlib --package libsodium --package libgpg-error --package libassuan --package libssh --package portaudio \
    --package opus --package fftw --package doxygen --package mandoc \
    --package miniupnpc --package ffmpeg --package x264 --package x265 \
    --package abseil --package libwebsockets --package libuv --package icu \
    --package openssl --package libvterm --package freetype --package fontconfig \
    --package expat --package pcre2 --package libsystemd --package libffi \
    --package protobuf-c --package nghttp2 --package krb5 --package curl --package unzip && \
    python3 -m venv /opt/cmake-venv && \
    /opt/cmake-venv/bin/pip install --no-cache-dir cmake==4.2.0 && \
    rm -rf /var/lib/apt/lists/*
ENV PATH="/opt/cmake-venv/bin:${PATH}" CC=clang CXX=clang++ CMAKE_GENERATOR=Ninja
WORKDIR /build
