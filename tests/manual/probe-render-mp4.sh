#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s [BINARY]\n\nRender a three-second test-pattern MP4 and check its duration with ffprobe.\n' "$0"
	exit 0
fi
[[ $# -le 1 ]] || script_die 'supply at most one binary (see --help)'
binary=${1:-$(script_repo_root)/build/bin/ascii-chat}
[[ -x $binary ]] || script_die "executable not found: $binary"
script_require ffprobe
logs=$(mktemp -d "${TMPDIR:-/tmp}/ascii-chat-render-mp4.XXXXXXXX")
printf 'Artifacts: %s\n' "$logs"
"$binary" mirror --test-pattern --matrix --render-file "$logs/render.mp4" \
	--snapshot --snapshot-delay 3 >"$logs/console.log" 2>&1
duration=$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "$logs/render.mp4")
printf 'Duration: %s seconds\n' "$duration"
awk -v duration="$duration" 'BEGIN { exit !(duration >= 2.5 && duration <= 3.5) }'
