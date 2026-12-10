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
cargo build --release --locked --manifest-path "$package/Cargo.toml" --target-dir "$target"
raplace="$target/release/raplace"
if [ -f "$raplace.exe" ]; then raplace="$raplace.exe"; fi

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
