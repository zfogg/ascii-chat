#!/bin/sh
set -eu

root=$(git rev-parse --show-toplevel)
cd "$root"
package="$root/deps/raplace"
if [ ! -f "$package/cmake/Raplace.cmake" ]; then
	printf '%s\n' 'Raplace is missing. Run make setup from the repository root.' >&2
	exit 1
fi

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
native_scratch=$scratch
if command -v cygpath >/dev/null 2>&1; then
	native_scratch=$(cygpath -am "$scratch")
fi

# Keep Git's active index, including the temporary index for a path-only commit.
git checkout-index --all --prefix="$native_scratch/tree/"

target="$root/build/raplace/hooks/cargo"
case "$(uname -s 2>/dev/null || true)" in
MINGW* | MSYS* | CYGWIN*) raplace="$target/release/raplace.exe" ;;
*)
	raplace="$target/release/raplace"
	if [ -f "$raplace.exe" ] && [ ! -f "$raplace" ]; then raplace="$raplace.exe"; fi
	;;
esac

# Avoid invoking cargo on every commit; only rebuild if the binary is missing
# or older than the raplace crate manifest, lockfile, or sources.
needs_build=0
if [ ! -f "$raplace" ]; then
	needs_build=1
elif [ "$package/Cargo.toml" -nt "$raplace" ] || [ "$package/Cargo.lock" -nt "$raplace" ]; then
	needs_build=1
elif [ -f "$package/build.rs" ] && [ "$package/build.rs" -nt "$raplace" ]; then
	needs_build=1
elif [ -d "$package/src" ] && [ -n "$(find "$package/src" -type f -newer "$raplace" -print -quit)" ]; then
	needs_build=1
fi
if [ "$needs_build" -eq 1 ]; then
	cargo build --release --locked --manifest-path "$package/Cargo.toml" --target-dir "$target"
	if [ -f "$target/release/raplace.exe" ]; then
		case "$(uname -s 2>/dev/null || true)" in
		MINGW* | MSYS* | CYGWIN*) raplace="$target/release/raplace.exe" ;;
		esac
	fi
fi

# Render against the staged tree with the same snapshot manifest used by make templates.
(
	for name in $(git rev-parse --local-env-vars); do
		unset "$name"
	done
	cmake "-DSOURCE_DIR=$native_scratch/tree" "-DBUILD_DIR=$native_scratch/build" \
		"-DRAPLACE_EXECUTABLE=$raplace" -DCONFIG_TYPES=project -DCHECK=ON \
		-P "$package/cmake/Raplace.cmake"
) || {
	printf '%s\n' 'Raplace snapshot check failed. Regenerate with make templates and stage the changed snapshots.' >&2
	exit 1
}
