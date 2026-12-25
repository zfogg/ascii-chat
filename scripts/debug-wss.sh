#!/usr/bin/env bash
set -euo pipefail
if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s [--binary PATH | --build-dir DIR] [--output-dir DIR] [--timeout SECONDS] [--repeat COUNT]\n\nRun an isolated WSS snapshot with a one-day loopback certificate. Requires uv and openssl.\n' "$0"
	exit 0
fi
source "$(dirname -- "${BASH_SOURCE[0]}")/lib/common.sh"
script_require uv
repo="$(script_repo_root)"
exec uv run --project "$repo" --frozen python "$repo/scripts/session-smoke.py" --transport wss "$@"
