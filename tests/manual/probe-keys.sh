#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s {help|minus} [BINARY]\n\nCapture mirror keyboard interactions in a private tmux server.\n' "$0"
	exit 0
fi
mode=${1:-}
[[ $mode == help || $mode == minus ]] || script_die 'choose help or minus (see --help)'
[[ $# -le 2 ]] || script_die 'supply at most one binary'
binary=${2:-$(script_repo_root)/build/bin/ascii-chat}
[[ -x $binary ]] || script_die "executable not found: $binary"
script_require tmux
logs=$(mktemp -d "${TMPDIR:-/tmp}/ascii-chat-keys.XXXXXXXX")
tmux_cmd=(tmux -L "${logs##*/}" -f /dev/null)
cleanup() { "${tmux_cmd[@]}" kill-server 2>/dev/null || true; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

"${tmux_cmd[@]}" new-session -d -x 100 -y 30 "$binary" --log-file "$logs/mirror.log" mirror --test-pattern --splash-screen=false
for ((i = 0; i < 50; ++i)); do
	[[ -s $logs/mirror.log ]] && break
	"${tmux_cmd[@]}" has-session || script_die "mirror exited during startup: $logs"
	sleep .1
done
[[ -s $logs/mirror.log ]] || script_die "mirror did not start: $logs"
if [[ $mode == minus ]]; then
	"${tmux_cmd[@]}" send-keys -l -- '-'
	sleep .25
	"${tmux_cmd[@]}" send-keys -l -- '0'
fi
for key in '?' Escape '?' Escape; do
	"${tmux_cmd[@]}" send-keys "$key"
	sleep .25
	"${tmux_cmd[@]}" capture-pane -p
done
printf '\nLog: %s\n' "$logs/mirror.log"
