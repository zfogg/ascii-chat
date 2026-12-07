#!/usr/bin/env bash
# Shared shell helpers. Source this file.

script_repo_root() {
	(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
}

script_die() {
	printf '%s: %s\n' "${0##*/}" "$*" >&2
	exit 1
}

script_require() {
	local tool
	for tool in "$@"; do
		command -v "$tool" >/dev/null 2>&1 || script_die "required command not found: $tool"
	done
}
