#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/lib/common.sh"

usage() {
	printf 'Usage: %s [--build-dir DIR]\n\nRebuild Doxygen documentation when sources change. Requires cmake and entr.\nDefault build directory: ASCII_CHAT_DOCS_BUILD_DIR or build_docs.\n' "$0"
}

build_dir=${ASCII_CHAT_DOCS_BUILD_DIR:-build_docs}
case ${1:-} in
-h | --help)
	usage
	exit 0
	;;
--build-dir)
	[[ $# == 2 && -n $2 && $2 != -* ]] || script_die '--build-dir requires a directory'
	build_dir=$2
	;;
"") ;;
*) script_die "unexpected argument $1 (see --help)" ;;
esac

cd -- "$(script_repo_root)"
script_require cmake entr
if [[ ! -f $build_dir/CMakeCache.txt ]]; then
	cmake -S docs -B "$build_dir" -DASCII_CHAT_SOURCE_DIR="$PWD"
fi

printf 'Watching documentation inputs. Press Ctrl+C to stop.\n' >&2
{
	find include lib src -type f \( -name '*.h' -o -name '*.c' \) \
		-not -path '*/manpage/content/*' -not -name 'version.h*'
	find docs -type f -name '*.dox'
	printf '%s\n' docs/Doxyfile.in docs/CMakeLists.txt
} | entr -n cmake --build "$build_dir" --target docs
