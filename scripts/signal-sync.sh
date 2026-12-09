#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/lib/common.sh"

if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	printf 'Usage: %s PID\n\nAsk the specified ascii-chat process to log synchronization diagnostics with SIGUSR1.\n' "$0"
	exit 0
fi
[[ $# == 1 && $1 =~ ^[1-9][0-9]*$ ]] || script_die 'supply one numeric PID (see --help)'
script_require ps
process=$(ps -p "$1" -o comm=) || script_die "no process with PID $1"
[[ ${process##*/} == ascii-chat ]] || script_die "PID $1 is not an ascii-chat process"
kill -USR1 "$1"
