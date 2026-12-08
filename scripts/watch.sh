#!/usr/bin/env bash
set -euo pipefail

source "$(dirname -- "${BASH_SOURCE[0]}")/lib/common.sh"

usage() {
	cat <<'EOF'
Usage: watch.sh [--build-dir DIR] [--once] [--lldb] MODE [--] [MODE ARGS...]

Rebuild ascii-chat and restart its process when source files change.
MODE can be server, client, mirror, or discovery. Relative build paths start
at the repository root and default to build.

  --once     Build and run once without entr.
  --lldb     Run the rebuilt executable under LLDB.
  -h, --help Show this help.

Examples:
  watch.sh server -- --websocket-port 27226
  watch.sh client -- ws://localhost:27226 --splash-screen
  watch.sh discovery -- --port 27225
EOF
}

build_dir=build
once=false
debug=false
while (($#)); do
	case "$1" in
	-h | --help)
		usage
		exit 0
		;;
	--build-dir)
		[[ -n ${2:-} && $2 != -* ]] || script_die '--build-dir requires a directory'
		build_dir=$2
		shift 2
		;;
	--once)
		once=true
		shift
		;;
	--lldb)
		debug=true
		shift
		;;
	-*) script_die "unknown option $1 (see --help)" ;;
	*) break ;;
	esac
done

mode=${1:-}
case "$mode" in
server | client | mirror) ;;
discovery) mode=discovery-service ;;
*) script_die 'choose server, client, mirror, or discovery (see --help)' ;;
esac
shift
if [[ ${1:-} == -- ]]; then shift; fi

cd -- "$(script_repo_root)"
script_require cmake
binary="$build_dir/bin/ascii-chat"
if [[ ! -x $binary && -x $binary.exe ]]; then binary+=.exe; fi
command=("$binary" --log-level debug "$mode" "$@")
if "$debug"; then
	script_require lldb
	command=(lldb --batch -o run -k bt -- "${command[@]}")
fi

if "$once"; then
	cmake --build "$build_dir" --target ascii-chat
	exec "${command[@]}"
fi

script_require entr
find CMakeLists.txt cmake src lib include -type f |
	entr -rn bash -c 'cmake --build "$1" --target ascii-chat && shift && exec "$@"' watch "$build_dir" "${command[@]}"
