#!/bin/sh
set -eu

root=$(git rev-parse --show-toplevel)
cd "$root"
package="$root/deps/raplace"
if [ ! -f "$package/cmake/Raplace.cmake" ]; then
	printf '%s\n' 'Raplace is missing. Run make setup from the repository root.' >&2
	exit 1
fi

staged=$(git diff --cached --name-only --diff-filter=ACMRD)
[ -n "$staged" ] || exit 0

# Fast exit when nothing staged touches .raplace/, template/, [import] files,
# rendered snapshot outputs, deps/raplace, or this script.
imports=$(awk '
	/^[[:space:]]*\[import\][[:space:]]*$/ { in_import = 1; next }
	/^[[:space:]]*\[/ { in_import = 0; next }
	in_import && /=[[:space:]]*"[^"]+"/ {
		s = $0
		sub(/^[^=]*=[[:space:]]*"/, "", s)
		sub(/".*$/, "", s)
		if (s != "") print s
	}
' "$root"/.raplace/*.toml 2>/dev/null | awk '!seen[$0]++' || true)

outputs=$(git ls-files -- template | sed -n 's|^template/\(.*\)\.j2$|\1|p')

if ! printf '%s\n' "$staged" | awk -v imports="$imports" -v outputs="$outputs" '
	BEGIN {
		rel["deps/raplace"] = 1
		rel["scripts/check-raplace-staged.sh"] = 1
		n = split(imports, a, "\n")
		for (i = 1; i <= n; i++) if (a[i] != "") rel[a[i]] = 1
		n = split(outputs, b, "\n")
		for (i = 1; i <= n; i++) if (b[i] != "") rel[b[i]] = 1
	}
	($0 in rel || $0 ~ /^\.raplace\// || $0 ~ /^template\//) { found = 1; exit 0 }
	END { exit found ? 0 : 1 }
'; then
	exit 0
fi

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
native_scratch=$scratch
if command -v cygpath >/dev/null 2>&1; then
	native_scratch=$(cygpath -am "$scratch")
fi

# Check out only .raplace/, template/, [import] files, and existing snapshot outputs.
{
	git ls-files -z -- .raplace template
	printf '%s\n' "$imports" "$outputs" | awk 'NF && !seen[$0]++' | tr '\n' '\0'
} | tr '\0' '\n' | awk 'NF && !seen[$0]++' | tr '\n' '\0' | xargs -0 git ls-files -z -- >"$scratch/existing.z"
git checkout-index --stdin -z -f --prefix="$native_scratch/tree/" <"$scratch/existing.z"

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
