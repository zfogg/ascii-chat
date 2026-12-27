#!/usr/bin/env zsh
set -euo pipefail

usage() {
	cat <<'EOF'
Usage: cmake-config-homebrew.zsh [--preset NAME] [-B DIR]

Configure a native macOS build with Homebrew LLVM.
Default preset: default-clang. Default build directory: build.
Relative build directories start at the repository root.
EOF
}

preset=default-clang
build_dir=build
while (($#)); do
	case "$1" in
	-h | --help)
		usage
		exit 0
		;;
	--preset | -B)
		[[ -n ${2:-} && "$2" != -* ]] || {
			printf '%s requires a value\n' "$1" >&2
			exit 2
		}
		if [[ "$1" == --preset ]]; then preset=$2; else build_dir=$2; fi
		shift 2
		;;
	*)
		usage >&2
		exit 2
		;;
	esac
done

[[ "$OSTYPE" == darwin* ]] || {
	printf 'This command requires macOS.\n' >&2
	exit 1
}
brew_command=$(command -v brew || true)
if [[ -z $brew_command ]]; then
	for candidate in /opt/homebrew/bin/brew /usr/local/bin/brew; do
		if [[ -x $candidate ]]; then
			brew_command=$candidate
			break
		fi
	done
fi
[[ -n $brew_command ]] || {
	printf 'Homebrew is required.\n' >&2
	exit 1
}
llvm_dir=$("$brew_command" --prefix llvm)
[[ -x "$llvm_dir/bin/clang++" ]] || {
	printf 'Install Homebrew LLVM with brew install llvm.\n' >&2
	exit 1
}
export PATH="$llvm_dir/bin:${brew_command:h}:$PATH"
cd -- "${0:A:h}/.."
exec cmake --preset "$preset" -B "$build_dir" \
	"-DCMAKE_C_COMPILER=$llvm_dir/bin/clang" \
	"-DCMAKE_CXX_COMPILER=$llvm_dir/bin/clang++" \
	"-DCMAKE_AR=$llvm_dir/bin/llvm-ar" "-DCMAKE_RANLIB=$llvm_dir/bin/llvm-ranlib"
