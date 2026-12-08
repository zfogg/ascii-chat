#!/usr/bin/env bash
set -euo pipefail

readonly repo=zfogg/ascii-chat tag=build-tools release_id=267457303
readonly release_url="https://github.com/$repo/releases/tag/$tag"
readonly -a names=(ascii-chat-web-mirror.js ascii-chat-web-mirror.wasm
	ascii-chat-web-client.js ascii-chat-web-client.wasm
	ascii-chat-web-caption-web.mjs ascii-chat-web-caption-web.wasm
	ascii-chat-web-manifest.json)

usage() {
	cat <<EOF
Usage:
  $0 --help
  $0 --install $repo/releases/$tag [--build-dir DIR]
  $0 --update [--cmake-args 'DEFINITIONS'] [--build-dir DIR]

Install once into $release_url (the full GitHub URL is accepted).
Update skips identical assets and can add the caption module to an existing set.
The Release build directory defaults to build_release, relative to the repo root.
Pass quoted CMake -D definitions via --cmake-args.
EOF
}

die() {
	printf 'web-release-assets: %s\n' "$*" >&2
	exit 1
}

mode=
build_dir=build_release
cmake_args=()
while (($#)); do
	case "$1" in
	-h | --help)
		(($# == 1)) && [[ -z $mode ]] || die '--help must be used alone'
		usage
		exit 0
		;;
	--install | --update)
		[[ -z $mode ]] || die 'choose exactly one of --install and --update'
		mode=${1#--}
		shift
		if [[ $mode == install ]]; then
			case "${1-}" in
			"$repo/releases/$tag" | "github.com/$repo/releases/$tag" | \
				"https://github.com/$repo/releases/$tag" | "github.com/$repo/releases/tag/$tag" | \
				"$release_url") shift ;;
			*) die "install requires $repo/releases/$tag or $release_url" ;;
			esac
		fi
		;;
	--build-dir)
		[[ -n ${2-} && $2 != --* ]] || die '--build-dir requires a path'
		build_dir=$2
		shift 2
		;;
	--cmake-args)
		[[ -n ${2-} ]] || die '--cmake-args requires CMake -D definitions'
		parsed=$(python -c '
import re, shlex, sys
args = shlex.split(sys.argv[1])
for arg in args:
    match = re.fullmatch(r"-D([a-zA-Z_][a-zA-Z_0-9]*)(:[a-zA-Z]+)?=.*", arg)
    if not match or match[1] in ("BUILD_WEB", "CMAKE_BUILD_TYPE", "CMAKE_CONFIGURATION_TYPES"):
        sys.exit(f"Unsupported CMake definition: {arg}")
    print(arg)
' "$2") || die 'invalid --cmake-args'
		[[ -n $parsed ]] || die '--cmake-args requires CMake -D definitions'
		while IFS= read -r definition; do cmake_args+=("$definition"); done <<<"$parsed"
		shift 2
		;;
	*) die "unexpected argument $1" ;;
	esac
done
[[ -n $mode ]] || die 'choose --install or --update (see --help)'
[[ $mode == update || ${#cmake_args[@]} == 0 ]] || die '--cmake-args requires --update'

# Keep GitHub Enterprise settings from redirecting the fixed public destination.
export GH_HOST=github.com
readonly release_endpoint="repos/$repo/releases/$release_id"
release_inventory() {
	local result
	result=$(gh api "$release_endpoint" --jq '
    if .tag_name != "build-tools" or .draft or .immutable then
      error("expected the published, mutable build-tools release")
    else
      .assets[] | [.name, .id, .state, (.digest // "-")] | @tsv
    end
  ') || return
	printf '%s\n' "$result" | tr -d '\r'
}

initial=$(release_inventory)
for name in "${names[@]}"; do
	entry=$(awk -F '\t' -v name="$name" '$1 == name' <<<"$initial")
	if [[ $mode == install ]]; then
		[[ -z $entry ]] || die "$name already exists; install requires an unused asset set"
	elif [[ -n $entry || $name != ascii-chat-web-caption-web.* ]]; then
		[[ $(cut -f3 <<<"$entry") == uploaded ]] || die "$name is missing or incomplete; update requires every asset"
	fi
done

cd "$(dirname "${BASH_SOURCE[0]}")/.."
cmake --preset release -B "$build_dir" "${cmake_args[@]}" -DBUILD_WEB=ON
tr -d '\r' <"$build_dir/web/CMakeCache.txt" | grep -x 'CMAKE_BUILD_TYPE:STRING=Release' >/dev/null ||
	die "$build_dir/web must be configured as Release"
cmake --build "$build_dir" --target mirror-web client-web caption-web

stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
node web/web/scripts/wasm-build.mjs --stage-release "$build_dir/web" "$stage"

uploads=()
for name in "${names[@]}"; do
	file="$stage/${name#ascii-chat-web-}"
	[[ -s $file ]] || die "missing staged asset $name"
	mv -- "$file" "$stage/$name"
	checksum=$(sha256sum "$stage/$name")
	old_digest=$(awk -F '\t' -v name="$name" '$1 == name {print $4}' <<<"$initial")
	if [[ $old_digest != "sha256:${checksum%% *}" ]]; then
		uploads+=("$name")
	fi
done

# Detect release changes while compiling. Upload the manifest last so a
# downloader can reject mixed bytes during a replacement.
[[ $(release_inventory) == "$initial" ]] || die 'release assets changed during the build'
for name in "${uploads[@]}"; do
	flags=()
	if [[ $mode == update ]]; then
		latest=$(release_inventory)
		[[ $(awk -F '\t' -v name="$name" '$1 == name' <<<"$latest") == "$(awk -F '\t' -v name="$name" '$1 == name' <<<"$initial")" ]] ||
			die "$name changed during the upload"
		if awk -F '\t' -v name="$name" '$1 == name {found=1} END {exit !found}' <<<"$initial"; then
			flags+=(--clobber)
		fi
	fi
	gh release upload "$tag" --repo "github.com/$repo" "${flags[@]}" "$stage/$name"
done

final=$(release_inventory)
for name in "${names[@]}"; do
	checksum=$(sha256sum "$stage/$name")
	awk -F '\t' -v name="$name" -v digest="sha256:${checksum%% *}" \
		'$1 == name && $3 == "uploaded" && $4 == digest {found++} END {exit found != 1}' \
		<<<"$final" || die "GitHub checksum verification failed for $name"
done
printf 'Verified %s website WASM assets at %s (%s uploaded).\n' \
	"${#names[@]}" "$release_url" "${#uploads[@]}"
