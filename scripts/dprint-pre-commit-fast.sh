#!/bin/sh
set -eu

root=$(git rev-parse --show-toplevel)
cd "$root"

if git diff --cached --quiet --diff-filter=ACMR; then
	exit 0
else
	status=$?
	[ "$status" -eq 1 ] || exit "$status"
fi

if ! command -v dprint >/dev/null 2>&1; then
	printf '%s\n' 'dprint is missing. Install dprint and make sure it is on PATH.' >&2
	exit 1
fi

git_dir=$(git rev-parse --absolute-git-dir)
index=$(git rev-parse --path-format=absolute --git-path index)
temp_root=$(CDPATH= cd -- "${TMPDIR:-/tmp}" && pwd -P)
scratch=
trap '[ -z "$scratch" ] || rm -rf -- "$scratch"' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
scratch=$(mktemp -d "$temp_root/dprint-pre-commit.XXXXXXXXXX")
mkdir "$scratch/tree"

staged_z="$scratch/staged.z"
git diff --cached --name-only -z --diff-filter=ACMR >"$staged_z"

# Check out only staged files and formatter config files instead of the entire repo.
git checkout-index --stdin -z -f --prefix="$scratch/tree/" <"$staged_z"

for cfg in dprint.json .clang-format .editorconfig pyproject.toml ruff.toml .ruff.toml; do
	if [ -f "$root/$cfg" ] && [ ! -e "$scratch/tree/$cfg" ]; then
		cp -- "$root/$cfg" "$scratch/tree/$cfg"
	fi
done

# Also copy any nested formatter configs along parent directories of staged files.
tr '\0' '\n' <"$staged_z" | awk -F/ '
	{
		dir = ""
		for (i = 1; i < NF; i++) {
			dir = (dir == "" ? $i : dir "/" $i)
			if (!(dir in seen)) {
				seen[dir] = 1
				print dir
			}
		}
	}
' | while IFS= read -r dir; do
	for cfg in dprint.json .clang-format .editorconfig pyproject.toml ruff.toml .ruff.toml; do
		if [ -f "$root/$dir/$cfg" ] && [ ! -e "$scratch/tree/$dir/$cfg" ]; then
			mkdir -p -- "$scratch/tree/$dir"
			cp -- "$root/$dir/$cfg" "$scratch/tree/$dir/$cfg"
		fi
	done
done

patch="$scratch/format.patch"
(
	cd "$scratch/tree"
	export GIT_DIR="$git_dir" GIT_INDEX_FILE="$index" GIT_WORK_TREE="$PWD"
	# Format only the staged files in one pass (no full-repo scan, no duplicate check pass).
	xargs -0 dprint fmt --allow-no-files --incremental=false -- <"$staged_z"
	xargs -0 git diff --binary --full-index --no-renames --no-ext-diff --no-textconv -- <"$staged_z" >"$patch"
)

update_path_commit_index() {
	# Git commits from next-index-<pid>.lock and publishes index.lock afterward.
	# Verify the original blob and mode of every formatted path before updating it.
	default_index=$(
		unset GIT_INDEX_FILE
		git rev-parse --path-format=absolute --git-path index
	)
	pending="$default_index.lock"
	owner="$default_index~pid.lock"
	if [ -f "$pending" ] && [ ! -L "$pending" ] &&
		{ [ ! -f "$owner" ] || [ "$(cat "$owner")" = "pid $commit_pid" ]; } &&
		git apply --build-fake-ancestor="$scratch/patch-index" "$patch" &&
		GIT_INDEX_FILE="$scratch/patch-index" git ls-files --stage >"$scratch/expected" &&
		GIT_INDEX_FILE="$pending" git ls-files --stage >"$scratch/pending" &&
		[ -s "$scratch/expected" ] &&
		awk 'NR == FNR { expected[$0] = 1; next }
			{ delete expected[$0] }
			END { for (entry in expected) exit 1 }' "$scratch/expected" "$scratch/pending"; then
		GIT_INDEX_FILE="$pending" git apply --cached "$patch"
	else
		printf '%s\n' 'Could not match Git’s pending index for this path-only commit. Stage the files explicitly and commit without path arguments.' >&2
		return 1
	fi
}

if [ -s "$patch" ]; then
	case "$index" in
	"$git_dir"/next-index-*.lock)
		commit_pid=${index##*/next-index-}
		commit_pid=${commit_pid%.lock}
		case "$commit_pid" in
		'' | *[!0-9]*) ;;
		*) update_path_commit_index ;;
		esac
		;;
	esac
	git apply --cached "$patch"
	if git apply --check "$patch" 2>/dev/null; then
		git apply "$patch"
	else
		printf '%s\n' 'Formatted the staged snapshot. The working tree has overlapping edits.' >&2
	fi
fi
