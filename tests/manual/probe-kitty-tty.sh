#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s [BINARY]\n\nRun this directly in Kitty to report ascii-chat TTY and keyboard detection.\n' "$0"
	exit 0
fi
[[ $# -le 1 ]] || script_die 'supply at most one binary (see --help)'
binary=${1:-$(script_repo_root)/build/bin/ascii-chat}
[[ -x $binary ]] || script_die "executable not found: $binary"
timeout_command=timeout
if ! command -v timeout >/dev/null; then timeout_command=gtimeout; fi
script_require "$timeout_command"
logs=$(mktemp -d "${TMPDIR:-/tmp}/ascii-chat-kitty-tty.XXXXXXXX")
printf 'TERM=%s\nKITTY_WINDOW_ID=%s\n' "${TERM:-unknown}" "${KITTY_WINDOW_ID:-unset}"
result=0
"$timeout_command" --foreground -s INT 2s "$binary" --log-file "$logs/mirror.log" --log-level info \
	mirror --test-pattern --splash-screen=false || result=$?
[[ $result == 0 || $result == 124 ]] || script_die "mirror exited $result: $logs"
grep 'TTY Status' "$logs/mirror.log" || script_die "no TTY status recorded: $logs"
