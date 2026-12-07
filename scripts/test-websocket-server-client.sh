#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/lib/common.sh"
script_require uv
repo="$(script_repo_root)"
exec uv run --project "$repo" --frozen python "$repo/scripts/session-smoke.py" --transport ws "$@"
