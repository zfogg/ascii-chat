#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s [BINARY]\n\nRun mirror in a private tmux server in a Kitty tab and capture the help overlay.\nRequires Kitty remote control in the current terminal.\n' "$0"
	exit 0
fi
[[ $# -le 1 ]] || script_die 'supply at most one binary (see --help)'
binary=${1:-$(script_repo_root)/build/bin/ascii-chat}
[[ -x $binary ]] || script_die "executable not found: $binary"
script_require kitty tmux
logs=$(mktemp -d "${TMPDIR:-/tmp}/ascii-chat-kitty.XXXXXXXX")
tmux_cmd=(tmux -L "${logs##*/}" -f /dev/null)
window=
cleanup() {
	"${tmux_cmd[@]}" kill-server 2>/dev/null || true
	if [[ -n $window ]]; then kitty @ close-window --match "id:$window" 2>/dev/null || true; fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
window=$(kitty @ launch --type=tab --title "${logs##*/}" --keep-focus \
	"${tmux_cmd[@]}" new-session "$binary" --log-file "$logs/mirror.log" mirror --test-pattern --splash-screen=false)
[[ $window =~ ^[0-9]+$ ]] || script_die 'Kitty did not return a window ID'
for ((i = 0; i < 50; ++i)); do
	[[ -s $logs/mirror.log ]] && break
	sleep .1
done
[[ -s $logs/mirror.log ]] || script_die "mirror did not start: $logs"
kitty @ send-text --match "id:$window" '?'
sleep .25
"${tmux_cmd[@]}" capture-pane -p
printf 'Log: %s\n' "$logs/mirror.log"
