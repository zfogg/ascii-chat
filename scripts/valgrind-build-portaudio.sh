#!/usr/bin/env bash
# Build the tested PortAudio release for deterministic headless playback.
set -euo pipefail

if [[ $# != 1 ]]; then
  echo "Usage: $0 <installation-prefix>" >&2
  exit 2
fi
prefix=$(mkdir -p "$1" && cd "$1" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl --fail --location --retry 3 --silent --show-error \
  https://github.com/PortAudio/portaudio/archive/refs/tags/v19.7.0.tar.gz \
  -o "$work/portaudio.tar.gz"
printf '%s  %s\n' 5af29ba58bbdbb7bbcefaaecc77ec8fc413f0db6f4c4e286c40c3e1b83174fa0 "$work/portaudio.tar.gz" | sha256sum --check
tar -xf "$work/portaudio.tar.gz" -C "$work"
cmake -S "$work/portaudio-19.7.0" -B "$work/build" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DPA_BUILD_SHARED_LIBS=ON \
  -DPA_BUILD_STATIC_LIBS=OFF -DPA_BUILD_EXAMPLES=OFF -DPA_BUILD_TESTS=OFF \
  -DPA_USE_JACK=OFF
cmake --build "$work/build" --target install --parallel 4
# The CMake build installs an unversioned soname; the system build of
# ascii-chat may request the conventional Linux soname instead.
ln -sf libportaudio.so "$prefix/lib/libportaudio.so.2"
