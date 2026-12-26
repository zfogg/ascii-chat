#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s\n\nCompare isatty results for a terminal, tmux, a pipe, and a redirected file.\nRequires a C compiler and tmux. CC defaults to cc.\n' "$0"
	exit 0
fi
[[ $# == 0 ]] || script_die 'unexpected arguments (see --help)'
script_require "${CC:-cc}" tmux
work=$(mktemp -d "${TMPDIR:-/tmp}/ascii-chat-tty.XXXXXXXX")
tmux_cmd=(tmux -L "${work##*/}" -f /dev/null)
cleanup() {
	"${tmux_cmd[@]}" kill-server 2>/dev/null || true
	rm -f -- "$work/check-tty" "$work/output.txt"
	rmdir -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

"${CC:-cc}" "$(dirname -- "${BASH_SOURCE[0]}")/tty-detection.c" -o "$work/check-tty"
printf '\nDirect terminal\n'
"$work/check-tty"
printf '\nPrivate tmux session\n'
"${tmux_cmd[@]}" new-session -d bash -c '"$1"; printf "\nReady\n"; read -r' check-tty "$work/check-tty"
for ((i = 0; i < 30; ++i)); do
	result=$("${tmux_cmd[@]}" capture-pane -p)
	[[ $result == *Ready* ]] && break
	sleep .1
done
[[ $result == *Ready* ]] || script_die 'tmux TTY probe timed out'
printf '%s\n' "$result"
printf '\nPipe\n'
"$work/check-tty" | cat
printf '\nFile redirection\n'
"$work/check-tty" >"$work/output.txt"
cat "$work/output.txt"
