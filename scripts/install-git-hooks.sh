#!/usr/bin/env bash
set -euo pipefail

usage() {
	cat <<'EOF'
Usage: scripts/install-git-hooks.sh [--symlink | --copy] [--force] [--all | HOOK ...]

Install hooks from git-hooks/ into Git's configured hooks directory.
The pre-commit hook uses the shared dprint and Raplace variants.
With no hook names, install all hooks. The shared extra/ directory is always installed.
Names are hook filenames in git-hooks/.

  --all       Install every hook in git-hooks/
  --symlink   Link repository hooks and extra/ (default)
  --copy      Copy repository hooks and extra/ instead
  -f, --force Replace existing files or symbolic links
  -h, --help  Show this help
EOF
}

mode=symlink
force=false
all=false
hooks=()
while (($#)); do
	case "$1" in
	--symlink) mode=symlink ;;
	--copy) mode=copy ;;
	-f | --force) force=true ;;
	--all) all=true ;;
	-h | --help)
		usage
		exit 0
		;;
	--)
		shift
		hooks+=("$@")
		break
		;;
	-*)
		printf 'Unknown option: %s\n' "$1" >&2
		usage >&2
		exit 1
		;;
	*) hooks+=("$1") ;;
	esac
	shift
done

if $all && ((${#hooks[@]})); then
	printf '%s\n' 'Error: --all cannot be combined with hook names.' >&2
	exit 1
fi
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
source_dir="$root/git-hooks"
hooks_dir=$(git -C "$root" rev-parse --path-format=absolute --git-path hooks)
case "$hooks_dir" in /* | [A-Za-z]:/*) ;; *) hooks_dir="$root/$hooks_dir" ;; esac
if [[ "$hooks_dir" == "$source_dir" || "$hooks_dir" -ef "$source_dir" ]]; then
	printf "Error: hooks directory cannot be the source directory: %s\n" "$hooks_dir" >&2
	exit 1
fi
if $all || ((${#hooks[@]} == 0)); then
	for file in "$source_dir"/*; do
		[[ -f "$file" && "${file##*/}" != README.md ]] || continue
		hooks+=("${file##*/}")
	done
fi
if ((${#hooks[@]} == 0)); then
	printf 'Error: no hooks found in %s\n' "$source_dir" >&2
	exit 1
fi

# Validate all repository-managed destinations before installing.
same_hook() {
	if [[ "$mode" == symlink ]]; then
		[[ -L "$2" && "$1" -ef "$2" ]]
	else
		[[ ! -L "$2" && -f "$2" && -x "$2" ]] && cmp -s "$1" "$2"
	fi
}

conflict() {
	printf 'Error: %s already exists; pass --force to overwrite it.
' "$1" >&2
	exit 1
}

for hook in "${hooks[@]}"; do
	if [[ "$hook" == */* || "$hook" == . || "$hook" == .. || "$hook" == README.md || ! -f "$source_dir/$hook" ]]; then
		printf 'Error: hook not found: %s
' "$hook" >&2
		exit 1
	fi
	if [[ "$hook" == pre-commit ]]; then
		continue # The shared installer validates its own files.
	fi
	destination="$hooks_dir/$hook"
	if [[ -d "$destination" && ! -L "$destination" ]]; then
		printf 'Error: destination is a directory: %s
' "$destination" >&2
		exit 1
	fi
	if [[ -e "$destination" || -L "$destination" ]] && ! same_hook "$source_dir/$hook" "$destination" && ! $force; then
		conflict "$destination"
	fi
done

extra_destination="$hooks_dir/extra"
extra_current=false
if [[ "$mode" == symlink ]]; then
	if [[ -L "$extra_destination" && "$source_dir/extra" -ef "$extra_destination" ]]; then extra_current=true; fi
elif [[ ! -L "$extra_destination" && -d "$extra_destination" ]] &&
	diff -qr "$source_dir/extra" "$extra_destination" >/dev/null; then
	extra_current=true
fi
if [[ -e "$extra_destination" || -L "$extra_destination" ]] && ! $extra_current && ! $force; then
	conflict "$extra_destination"
fi

cd "$root"
for hook in "${hooks[@]}"; do
	if [[ "$hook" == pre-commit ]]; then
		git submodule update --init -- deps/dprint-pre-commit deps/raplace
		options=()
		# The repository hook already dispatches both variants. Keep existing links to it.
		if [[ -L "$hooks_dir/pre-commit" && "$source_dir/pre-commit" -ef "$hooks_dir/pre-commit" ]]; then
			printf 'Using the existing pre-commit link at %s\n' "$hooks_dir/pre-commit"
		else
			if $force; then options+=(--force); fi
			sh deps/dprint-pre-commit/scripts/install.sh --variant dprint,raplace "${options[@]}"
		fi
		break
	fi
done

mkdir -p "$hooks_dir"
for hook in "${hooks[@]}"; do
	[[ "$hook" != pre-commit ]] || continue
	destination="$hooks_dir/$hook"
	if same_hook "$source_dir/$hook" "$destination"; then continue; fi
	if $force; then rm -f "$destination"; fi
	if [[ "$mode" == symlink ]]; then
		MSYS="${MSYS:+$MSYS }winsymlinks:nativestrict" ln -s "$source_dir/$hook" "$destination"
	else
		cp "$source_dir/$hook" "$destination"
		chmod +x "$destination"
	fi
	printf 'Installed %s (%s)
' "$hook" "$mode"
done

if ! $extra_current; then
	if [[ -L "$extra_destination" || -e "$extra_destination" ]]; then
		rm -rf "$extra_destination"
	fi
	if [[ "$mode" == symlink ]]; then
		MSYS="${MSYS:+$MSYS }winsymlinks:nativestrict" ln -s "$source_dir/extra" "$extra_destination"
	else
		cp -R "$source_dir/extra" "$extra_destination"
	fi
	printf 'Installed extra/ (%s)
' "$mode"
fi
