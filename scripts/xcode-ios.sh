#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
action=${1:?usage: xcode-ios.sh build|test}

if [[ $action == test ]]; then
	exec env -u SDKROOT swift test --package-path "$repo/src/ios"
fi

if [[ $action != build ]]; then
	printf 'Unknown Xcode iOS action: %s\n' "$action" >&2
	exit 2
fi

main=$(git -C "$repo" worktree list --porcelain | sed -n '1s/^worktree //p')
cache=${ASCIICHAT_DEPS_CACHE_DIR:-${ASCIICHAT_DEPS_CACHE_ROOT:-${main:-$repo}/.deps-cache}}
config=${CONFIGURATION:-Debug}

if [[ ${PLATFORM_NAME:-iphonesimulator} == iphoneos ]]; then
	platform=BUILD_IOS
	variant=device
	arch=arm64
else
	platform=BUILD_IOS_SIM
	variant=sim
	arch=${ASCIICHAT_IOS_ARCH:-$(uname -m)}
fi

build=${ASCIICHAT_NATIVE_BUILD_DIR:-$repo/build-ios-$variant-$arch-$config}
env -u LDFLAGS -u CPPFLAGS cmake -S "$repo" -B "$build" -G Ninja \
	"-D$platform=ON" "-DCMAKE_BUILD_TYPE=$config" "-DCMAKE_OSX_ARCHITECTURES=$arch" \
	"-DCMAKE_OSX_SYSROOT=iphonesimulator" \
	"-DCMAKE_Swift_COMPILER_TARGET=${arch}-apple-ios17.0-simulator" \
	"-DASCIICHAT_DEPS_CACHE_DIR=$cache" \
	-DASCIICHAT_DISABLE_CCACHE=ON
exec cmake --build "$build" --target ascii-chat-ios-app
