#!/usr/bin/env bash
# Install dependencies for ascii-chat
#
# This script handles platform-specific dependency installation:
# - macOS: Uses Homebrew by default
# - Linux: Uses apt-get, yum, or pacman
# - Windows: Directs to install-deps.ps1
#
# Use --homebrew to use Homebrew on a non-macOS platform.

set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd -P)"

# This script is commonly invoked as `sudo ./scripts/install-deps.sh`. Keep
# repository and user-owned dependency operations under the invoking user's
# identity; only the platform package-manager operations should run as root.
run_as_user() {
	if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ] && command -v sudo >/dev/null 2>&1; then
		sudo -H -u "$SUDO_USER" -- "$@"
	else
		"$@"
	fi
}

run_git_as_user() {
	run_as_user git -C "$PROJECT_ROOT" "$@"
}

install_dprint() {
	run_as_user bash -s -- "$(tr -d '\r\n' <"$SCRIPT_DIR/dprint-version")" "${DPRINT_INSTALL:-}" <<'DPRINT'
set -eu
version=$1
install_dir=${2:-"$HOME/.dprint"}
if [[ -z "$2" ]] && command -v dprint >/dev/null; then
	dprint --version
	exit 0
fi
if [[ ! -x "$install_dir/bin/dprint" ]]; then
	if [[ -e "$install_dir/bin/dprint" || -L "$install_dir/bin/dprint" ]]; then
		echo >&2 "Existing dprint at $install_dir/bin/dprint is not executable."
		exit 1
	fi
	case "$(uname -sm)" in
	"Darwin arm64") target=aarch64-apple-darwin ;;
	"Darwin x86_64") target=x86_64-apple-darwin ;;
	"Linux x86_64" | "Linux aarch64")
		libc=gnu
		if ldd /bin/sh 2>&1 | grep -q musl; then libc=musl; fi
		target="$(uname -m)-unknown-linux-$libc"
		;;
	*) echo >&2 "Install dprint for $(uname -sm) and put it on PATH."; exit 1 ;;
	esac
	archive=$(mktemp)
	trap 'rm -f -- "$archive"' EXIT
	curl -fsSL "https://github.com/dprint/dprint/releases/download/$version/dprint-$target.zip" -o "$archive"
	mkdir -p "$install_dir/bin"
	unzip -jn "$archive" dprint -d "$install_dir/bin"
	chmod +x "$install_dir/bin/dprint"
fi
"$install_dir/bin/dprint" --version
if [[ ":$PATH:" != *":$install_dir/bin:"* ]]; then
	echo "Add $install_dir/bin to PATH to run dprint in a new shell."
fi
DPRINT
}

verify_llvm_for_defer() {
	local compiler="$1" compiler_dir resolved resolved_dir target major libdir library candidate found=0
	if [ ! -x "$compiler" ]; then
		echo >&2 "ERROR: LLVM Clang was not found at $compiler"
		exit 1
	fi
	major="$("$compiler" --version | sed -n 's/.*clang version \([0-9][0-9]*\).*/\1/p' | head -n 1)"
	if [ -z "$major" ] || [ "$major" -lt 19 ]; then
		echo >&2 "ERROR: $compiler must be LLVM 19 or newer and provide matching libclang"
		exit 1
	fi
	compiler_dir="$(cd "$(dirname "$compiler")" && pwd -P)"
	resolved="$compiler"
	while [[ -L $resolved ]]; do
		target=$(readlink "$resolved")
		if [[ $target == /* ]]; then resolved=$target; else resolved="$(dirname "$resolved")/$target"; fi
	done
	resolved_dir="$(cd "$(dirname "$resolved")" && pwd -P)"
	libdir="${compiler_dir}/../lib"
	for library in "$libdir/libclang.dylib" "$libdir/libclang.so" "$libdir/libclang.so.$major" \
		"$resolved_dir/../lib/libclang.dylib" "$resolved_dir/../lib/libclang.so" "$resolved_dir/../lib/libclang.so.$major"; do
		if [ -f "$library" ]; then
			found=1
			break
		fi
	done
	if [ "$found" -ne 1 ]; then
		echo >&2 "ERROR: libclang for $compiler was not found in $libdir; install the matching LLVM development package"
		exit 1
	fi
	local llvm_config=''
	for candidate in "${resolved_dir}/llvm-config" "${compiler_dir}/llvm-config"; do
		if [ -x "$candidate" ]; then
			llvm_config="$candidate"
			break
		fi
	done
	if [ -z "$llvm_config" ]; then
		echo >&2 "ERROR: llvm-config for $compiler was not found; install the matching LLVM development package"
		exit 1
	fi
	local llvm_include
	llvm_include="$("$llvm_config" --includedir)"
	if [ ! -f "$llvm_include/llvm/Support/CommandLine.h" ] || [ ! -f "$llvm_include/clang-c/Index.h" ]; then
		echo >&2 "ERROR: LLVM and libclang development headers are missing from $llvm_include"
		exit 1
	fi
	"$llvm_config" --libs support --system-libs >/dev/null
}

configure_project_go() {
	mmmbed_go_mod="$PROJECT_ROOT/deps/ascii-chat-deps/mmmbed/go.mod"
	if [ ! -f "$mmmbed_go_mod" ]; then
		echo >&2 "ERROR: mmmbed source is missing; run git submodule update --init --checkout --depth 1 -- deps/ascii-chat-deps/mmmbed"
		exit 1
	fi
	go_tool_version=$(sed -n 's/^go //p' "$mmmbed_go_mod")
	[ -n "$go_tool_version" ] || {
		echo >&2 "ERROR: mmmbed/go.mod does not specify a Go version"
		exit 1
	}
	go_installed=$(go version | sed -n 's/^go version go\([0-9][0-9.]*\).*/\1/p')
	go_switch=$(go env GOTOOLCHAIN 2>/dev/null || true)
	go_automatic=0
	case "$go_switch" in auto | path | *+auto | *+path) go_automatic=1 ;; esac
	if [ -z "$go_switch" ] || { [ "$go_automatic" = 0 ] &&
		awk -v have="$go_installed" -v need="$go_tool_version" 'BEGIN { split(have,h,"."); split(need,n,"."); for (i=1;i<=3;i++) { if (h[i]+0<n[i]+0) exit 0; if (h[i]+0>n[i]+0) exit 1 } exit 1 }'; }; then
		go_bin=$(go env GOBIN)
		if [ -z "$go_bin" ]; then
			go_bin=$(go env GOPATH)
			go_bin="${go_bin%%:*}/bin"
		fi
		run_as_user mkdir -p "$go_bin"
		run_as_user env GOBIN="$go_bin" go install "golang.org/dl/go${go_tool_version}@latest"
		run_as_user "$go_bin/go${go_tool_version}" download
	fi
}

# Public names stay consistent across systems. '-' marks an unavailable package
# and '@' selects an installer that is separate from the OS package manager.
package_catalog() {
	cat <<'PACKAGES'
cmake|cmake|cmake|cmake|cmake
coreutils|coreutils|coreutils|coreutils|coreutils
pkg-config|pkg-config|pkg-config|pkg-config|pkgconf
llvm|llvm|@|clang clang-devel clang-tools-extra llvm llvm-devel lld lldb libcxx-devel libcxxabi-devel|clang llvm lldb lld libc++ libc++abi
mold|@|mold|mold|mold
wild|@|@|@|wild
ccache|ccache|ccache|ccache|ccache
sccache|sccache|sccache|sccache|sccache
make|make|make|make|make
autoconf|autoconf|autoconf|autoconf|autoconf
automake|automake|automake|automake|automake
libtool|libtool|libtool|libtool|libtool
go|go|golang-go|golang|go
ninja|ninja|ninja-build|ninja-build|ninja
meson|meson|meson|meson|meson
gperf|gperf|gperf|gperf|gperf
musl|-|musl-tools musl-dev|musl-devel musl-libc-static|musl
nasm|nasm|nasm|nasm|nasm
mimalloc|mimalloc|libmimalloc-dev|mimalloc-devel|mimalloc
zstd|zstd|libzstd-dev|libzstd-devel|zstd
zlib|zlib|zlib1g-dev|zlib-devel|zlib
libsodium|libsodium|libsodium-dev|libsodium-devel|libsodium
libgpg-error|libgpg-error|libgpg-error-dev|libgpg-error-devel|libgpg-error
libassuan|libassuan|libassuan-dev|libassuan-devel|libassuan
libssh|libssh|libssh-dev|libssh-devel|libssh
portaudio|portaudio|portaudio19-dev|portaudio-devel|portaudio
opus|opus|libopus-dev|opus-devel|opus
fftw|fftw|libfftw3-dev|fftw-devel|fftw
doxygen|doxygen|doxygen|doxygen|doxygen
mandoc|mandoc|mandoc|mandoc|mandoc
miniupnpc|miniupnpc|libminiupnpc-dev|miniupnpc-devel|miniupnpc
libnatpmp|libnatpmp|-|-|libnatpmp
ffmpeg|ffmpeg|libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev|ffmpeg-devel|ffmpeg
x264|x264|libx264-dev|libx264-devel|x264
x265|x265|libx265-dev|libx265-devel|x265
abseil|abseil|libabsl-dev|abseil-cpp-devel|abseil-cpp
emscripten|emscripten|emscripten|emscripten|emscripten
binaryen|binaryen|binaryen|binaryen|binaryen
libwebsockets|libwebsockets|libwebsockets-dev|-|libwebsockets
libuv|libuv|libuv1-dev|libuv-devel|libuv
icu|icu4c|libicu-dev|libicu-devel|icu
openssl|openssl@3|libssl-dev|openssl-devel|openssl
yyjson|yyjson|-|yyjson-devel|yyjson
libvterm|libvterm|libvterm-dev|libvterm-devel|libvterm
freetype|freetype|libfreetype6-dev|freetype-devel|freetype2
fontconfig|fontconfig|libfontconfig1-dev|fontconfig-devel|fontconfig
expat|expat|libexpat1-dev|expat-devel|expat
pcre2|pcre2|libpcre2-dev|pcre2-devel|pcre2
libsystemd|-|libsystemd-dev|systemd-devel|systemd-libs
libffi|libffi|libffi-dev|libffi-devel|libffi
libdatachannel|-|-|libdatachannel-devel|libdatachannel
protobuf-c|protobuf-c|libprotobuf-c-dev|protobuf-c-devel|protobuf-c
nghttp2|nghttp2|libnghttp2-dev|libnghttp2-devel|libnghttp2
krb5|krb5|libkrb5-dev|krb5-devel|krb5
dpkg|-|dpkg-dev|-|dpkg
rpm|-|rpm|rpm-build|rpm-tools
curl|curl|curl|curl|curl
unzip|unzip|unzip|unzip|unzip
system-python|python|python3 python3-venv|python3 python3-pip|python python-pip
bun|@|@|@|bun
uv|uv|@|@|@
python|@|@|@|@
yt-dlp|yt-dlp|yt-dlp|@|yt-dlp
dprint|@|@|@|@
vite-plus|@|@|@|@
PACKAGES
}

die() {
	echo >&2 "ERROR: $*"
	return 1
}

package_backend() {
	if [[ "$OSTYPE" == darwin* || $use_homebrew == true ]]; then
		echo brew
	elif [[ "$OSTYPE" == linux* ]]; then
		if command -v apt-get >/dev/null; then
			echo apt
		elif command -v dnf >/dev/null; then
			echo dnf
		elif command -v yum >/dev/null; then
			echo yum
		elif command -v pacman >/dev/null; then
			echo pacman
		else die 'No supported package manager found (apt-get, dnf, yum, pacman or Homebrew).'; fi
	else
		die 'Use scripts/install-deps.ps1 on Windows.'
	fi
}

native_spec() {
	case $backend in
	brew) spec=$1 ;;
	apt) spec=$2 ;;
	dnf | yum) spec=$3 ;;
	pacman) spec=$4 ;;
	esac
}

resolve_package() {
	local requested=$1 name brew apt rpm arch spec native alias_match=
	case $requested in
	clang | clang++)
		if [[ $backend == apt || $backend == brew || $requested == clang++ ]]; then requested=llvm; fi
		;;
	fftw3) requested=fftw ;;
	esac
	while IFS='|' read -r name brew apt rpm arch; do
		native_spec "$brew" "$apt" "$rpm" "$arch"
		if [[ $requested == "$name" && $spec != '-' ]]; then
			printf '%s|%s\n' "$name" "$spec"
			return
		fi
		for native in $spec; do
			if [[ $native != '-' && $native != '@' && $requested == "$native" ]]; then
				alias_match="$requested|$native"
			fi
		done
	done < <(package_catalog)
	if [[ -n $alias_match ]]; then
		printf '%s\n' "$alias_match"
		return
	fi
	die "Unsupported package '$requested' for $backend. See --list-packages."
}

run_system() {
	if [[ $(id -u) -eq 0 ]]; then "$@"; else sudo "$@"; fi
}

install_native() {
	case $backend in
	brew)
		command -v brew >/dev/null || {
			die 'Homebrew is required to install the selected native packages.'
			return 1
		}
		brew install "$@" || {
			local pkg fail=0
			for pkg in "$@"; do
				brew install "$pkg" || fail=1
			done
			return "$fail"
		}
		;;
	apt)
		if [[ $apt_updated == false ]]; then
			run_system apt-get update
			apt_updated=true
		fi
		run_system apt-get install -y "$@"
		;;
	dnf | yum) run_system "$backend" install -y "$@" ;;
	pacman) run_system pacman -S --needed "$@" ;;
	esac
}

# Only claim free paths or link groups already owned by update-alternatives.
# Adding an alternative preserves a manual choice and other registered versions.
register_llvm_alternatives() {
	local llvm_bin=$1 priority=$2 link_dir=${3:-/usr/bin} alt_dir=${4:-/etc/alternatives}
	local tool name link entry current register_failures=0
	local settings=(--altdir "$alt_dir")
	if [[ -n ${5:-} ]]; then settings+=(--admindir "$5"); fi
	for tool in "$llvm_bin"/*; do
		[[ -f $tool && -x $tool ]] || continue
		name=${tool##*/}
		link="$link_dir/$name"
		entry="$alt_dir/$name"
		current=$(LC_ALL=C update-alternatives "${settings[@]}" --query "$name" 2>/dev/null) || current=
		if [[ -n $current && $(sed -n 's/^Link: //p' <<<"$current") != "$link" ]] ||
			[[ -z $current && (-e $entry || -L $entry) ]] ||
			[[ (-e $link || -L $link) && (! -L $link || $(readlink -- "$link") != "$entry" || -z $current) ]]; then
			printf 'Leaving existing LLVM tool path or alternatives group unchanged: %s\n' "$link" >&2
			continue
		fi
		if grep -Fxq "Alternative: $tool" <<<"$current"; then continue; fi
		if ! run_system update-alternatives "${settings[@]}" --install "$link" "$name" "$tool" "$priority"; then
			printf 'Could not register LLVM alternative %s\n' "$name" >&2
			register_failures=1
		fi
	done
	return "$register_failures"
}

confirm_llvm_alternatives() {
	local answer= prompt='Register LLVM tools with update-alternatives? [y/N] '
	case $1 in
	true) return 0 ;;
	false) return 1 ;;
	esac
	case ${CI:-} in
	'' | 0 | [Ff][Aa][Ll][Ss][Ee]) ;;
	*) return 0 ;;
	esac
	if [[ ! -t 0 ]]; then return 0; fi
	if [[ -t 2 ]]; then
		printf '%s' "$prompt" >&2
	elif [[ -t 1 ]]; then
		printf '%s' "$prompt"
	elif ! (printf '%s' "$prompt" >/dev/tty) 2>/dev/null; then
		return 1
	fi
	read -r answer || return 1
	case $answer in
	[Yy] | [Yy][Ee][Ss]) return 0 ;;
	*) return 1 ;;
	esac
}

install_apt_llvm() {
	local version versions tool llvm_bin
	local extras=(clang-tools clang-tidy clang-format clangd lldb llvm-tools llvm-runtime)
	local packages
	if [[ $apt_updated == false ]]; then
		run_system apt-get update
		apt_updated=true
	fi
	versions=$(apt-cache pkgnames clang- | awk -F- '$0 ~ /^clang-[0-9]+$/ && $2 >= 19 {print $2}' | sort -run)
	for version in $versions; do
		packages=("clang-$version" "libclang-$version-dev" "libclang-rt-$version-dev" "llvm-$version"
			"llvm-$version-dev" "lld-$version" "libc++-$version-dev" "libc++abi-$version-dev")
		for tool in "${extras[@]}"; do
			case $tool in
			llvm-tools | llvm-runtime) tool="llvm-$version-${tool#llvm-}" ;;
			*) tool="$tool-$version" ;;
			esac
			if apt-cache show --no-all-versions "$tool" >/dev/null 2>&1; then packages+=("$tool"); fi
		done
		# Simulate first so a missing version cannot start an incomplete install.
		if ! apt-get -s install "${packages[@]}" >/dev/null 2>&1; then continue; fi
		install_native "${packages[@]}"
		llvm_bin="/usr/lib/llvm-$version/bin"
		verify_llvm_for_defer "$llvm_bin/clang"
		if confirm_llvm_alternatives "$update_llvm_alternatives"; then
			register_llvm_alternatives "$llvm_bin" "$((version * 10))"
		fi
		printf 'LLVM %s installed. Use %s/clang and %s/clang++ to select it explicitly.\n' "$version" "$llvm_bin" "$llvm_bin"
		return
	done
	die 'LLVM 19 or newer was not found in the configured APT repositories. Enable an appropriate repository and retry.'
}

user_uv_path() {
	run_as_user sh -c 'command -v uv || { [ -x "$HOME/.local/bin/uv" ] && printf "%s\n" "$HOME/.local/bin/uv"; }'
}

install_uv() {
	local uv_path
	if uv_path=$(user_uv_path); then return; fi
	if [[ $backend == brew ]]; then
		install_native uv
	else
		run_as_user bash -o pipefail -c 'curl -fsSL https://astral.sh/uv/install.sh | env UV_INSTALL_DIR="$HOME/.local/bin" UV_NO_MODIFY_PATH=1 sh'
	fi
	user_uv_path >/dev/null || die 'uv installation failed.'
}

run_uv() {
	local uv_path
	uv_path=$(user_uv_path) || die 'uv is required.' || return
	run_as_user "$uv_path" "$@"
}

install_wild() {
	if [[ $OSTYPE != linux* ]]; then
		return 0
	fi
	if command -v ld.wild >/dev/null 2>&1 && ld.wild --version >/dev/null 2>&1; then
		ld.wild --version
		return 0
	fi
	local version="0.11.0" arch expected_sha url archive tmpdir
	case "$(uname -m)" in
	x86_64 | amd64)
		arch="x86_64"
		expected_sha="25012a78de164686f552b7703b5d0223adab4829c79cd1fb351108221d61c7d8"
		;;
	aarch64 | arm64)
		arch="aarch64"
		expected_sha="d8c77589f3024230bab58a7792abd4a3871cf097b2342004e1204850f1406071"
		;;
	*)
		printf 'Skipping wild install: no prebuilt release for %s\n' "$(uname -m)" >&2
		return 0
		;;
	esac
	url="https://github.com/wild-linker/wild/releases/download/${version}/wild-linker-${version}-${arch}-unknown-linux-gnu.tar.gz"
	tmpdir=$(mktemp -d)
	archive="$tmpdir/wild.tar.gz"
	curl -fsSL "$url" -o "$archive"
	local actual_sha
	actual_sha=$(sha256sum "$archive" | awk '{print $1}')
	if [[ $actual_sha != "$expected_sha" ]]; then
		rm -rf "$tmpdir"
		die "wild tarball SHA256 mismatch: expected $expected_sha, got $actual_sha"
		return 1
	fi
	tar -xzf "$archive" -C "$tmpdir"
	run_system install -Dm755 "$tmpdir/wild-linker-${version}-${arch}-unknown-linux-gnu/wild" /usr/local/bin/wild
	run_system ln -sf wild /usr/local/bin/ld.wild
	rm -rf "$tmpdir"
	/usr/local/bin/ld.wild --version
}

install_mold() {
	if [[ $OSTYPE == darwin* ]]; then
		if command -v ld64.mold >/dev/null 2>&1 && ld64.mold --version >/dev/null 2>&1; then
			ld64.mold --version
			return 0
		fi
		if [[ $(uname -m) != arm64 ]]; then
			printf 'Skipping mold install: no prebuilt macOS %s release (will use lld -> ld)\n' "$(uname -m)" >&2
			return 0
		fi
		local version="3.1.0" expected_sha="32602187f7f472116b528c996ff0f2b6ec86c0f63f2fc0aeb166e5006ac4ba30"
		local url="https://github.com/rui314/mold/releases/download/v${version}/mold-${version}-arm64-macos.tar.gz"
		local tmpdir archive actual_sha install_bin
		tmpdir=$(mktemp -d)
		archive="$tmpdir/mold.tar.gz"
		curl -fsSL "$url" -o "$archive"
		actual_sha=$(shasum -a 256 "$archive" | awk '{print $1}')
		if [[ $actual_sha != "$expected_sha" ]]; then
			rm -rf "$tmpdir"
			die "mold macOS tarball SHA256 mismatch: expected $expected_sha, got $actual_sha"
			return 1
		fi
		tar -xzf "$archive" -C "$tmpdir"
		if command -v brew >/dev/null 2>&1; then
			install_bin="$(brew --prefix)/bin"
		else
			install_bin="/usr/local/bin"
		fi
		mkdir -p "$install_bin"
		install -m 755 "$tmpdir/mold-${version}-arm64-macos/bin/mold" "$install_bin/mold"
		ln -sf mold "$install_bin/ld.mold"
		ln -sf mold "$install_bin/ld64.mold"
		rm -rf "$tmpdir"
		"$install_bin/ld64.mold" --version
	elif [[ $backend == brew ]]; then
		install_native mold
	else
		return 0
	fi
}

install_vite_plus() {
	local install_workspace=$1
	local load_vp='if [ -f "${XDG_CONFIG_HOME:-$HOME/.config}/vite-plus/env" ]; then . "${XDG_CONFIG_HOME:-$HOME/.config}/vite-plus/env"; fi'
	if ! run_as_user bash -lc "$load_vp; command -v vp >/dev/null"; then
		run_as_user bash -o pipefail -c 'curl -fsSL https://vite.plus | bash'
	fi
	if [[ $install_workspace == true ]]; then
		run_as_user bash -lc "$load_vp; cd \"\$1\" && vp install --frozen-lockfile --ignore-scripts" bash "$PROJECT_ROOT"
	else
		run_as_user bash -lc "$load_vp; vp --version"
	fi
}

main() {
	local use_homebrew=false update_llvm_alternatives=default list_packages=false install_all=false
	local backend apt_updated=false name brew apt rpm arch spec package requested resolved item
	local selection=() native_packages=() special_packages=() seen='|' native_seen='|'
	while (($#)); do
		case $1 in
		--package)
			[[ $# -ge 2 && -n $2 && $2 != -* ]] || {
				die '--package requires a value.'
				return 1
			}
			selection+=("$2")
			shift
			;;
		--package=*)
			package=${1#*=}
			[[ -n $package && $package != -* ]] || {
				die '--package requires a value.'
				return 1
			}
			selection+=("$package")
			;;
		--update-alternatives-llvm | --update-alternatives-llvm=*)
			if [[ $1 == *=* ]]; then
				update_llvm_alternatives=${1#*=}
			else
				update_llvm_alternatives=${2:-}
				if (($# >= 2)); then shift; fi
			fi
			case $update_llvm_alternatives in
			true | false) ;;
			*)
				die 'Use --update-alternatives-llvm=true or --update-alternatives-llvm=false.'
				return 1
				;;
			esac
			;;
		--homebrew) use_homebrew=true ;;
		--list-packages) list_packages=true ;;
		--help | -h)
			cat <<'HELP'
Usage: install-deps.sh [--package NAME ...] [--homebrew] [--update-alternatives-llvm=true|false]
Install all dependencies when --package is omitted. Use --list-packages to list
supported names for the detected package manager. Interactive, non-CI APT
installs ask before registering LLVM alternatives [y/N] unless explicitly set.
CI and non-interactive installs register LLVM alternatives by default.
HELP
			return
			;;
		*)
			die "Unknown option '$1'. See --help."
			return 1
			;;
		esac
		shift
	done
	backend=$(package_backend) || return
	if [[ $list_packages == true ]]; then
		for requested in "${selection[@]}"; do resolve_package "$requested" >/dev/null || return; done
	fi
	if [[ $list_packages == true || ${#selection[@]} -eq 0 ]]; then
		while IFS='|' read -r name brew apt rpm arch; do
			native_spec "$brew" "$apt" "$rpm" "$arch"
			if [[ $spec != '-' ]]; then
				if [[ $list_packages == true ]]; then printf '%s\n' "$name"; else selection+=("$name"); fi
			fi
		done < <(package_catalog)
		[[ $list_packages == false ]] || return 0
		install_all=true
	fi

	for requested in "${selection[@]}"; do
		resolved=$(resolve_package "$requested") || return
		name=${resolved%%|*}
		spec=${resolved#*|}
		if [[ $seen == *"|$name|"* ]]; then continue; fi
		seen+="$name|"
		if [[ $spec == '@' ]]; then
			special_packages+=("$name")
		else
			for item in $spec; do
				if [[ $native_seen == *"|$item|"* ]]; then continue; fi
				native_packages+=("$item")
				native_seen+="$item|"
			done
		fi
	done
	if [[ $install_all == true ]]; then run_git_as_user submodule update --init --recursive --depth 1; fi
	if ((${#native_packages[@]})); then
		# Package availability varies by release. On a full install, report missing
		# optional packages individually so they do not block the available ones.
		if [[ $backend == apt && $install_all == true ]]; then
			local available=()
			run_system apt-get update
			apt_updated=true
			for package in "${native_packages[@]}"; do
				if apt-cache show --no-all-versions "$package" >/dev/null 2>&1; then
					available+=("$package")
				elif [[ $package == libnghttp2-dev || $package == libsystemd-dev || $package == cmake ]]; then
					die "Required package $package is unavailable."
					return 1
				else printf 'Package unavailable in configured APT repositories: %s\n' "$package" >&2; fi
			done
			if ((${#available[@]})); then install_native "${available[@]}"; fi
		else
			install_native "${native_packages[@]}"
		fi
	fi
	for package in "${special_packages[@]}"; do
		case $package in
		llvm) install_apt_llvm ;;
		mold) install_mold ;;
		wild) install_wild ;;
		uv) install_uv ;;
		python)
			install_uv
			run_uv python install 3.15
			;;
		yt-dlp)
			install_uv
			run_uv tool install 'yt-dlp[default]'
			;;
		bun)
			if ! run_as_user sh -c 'command -v bun >/dev/null || [ -x "$HOME/.bun/bin/bun" ]'; then
				run_as_user bash -o pipefail -c 'curl -fsSL https://bun.com/install | bash -s -- bun-v1.3.9'
			fi
			;;
		dprint) install_dprint ;;
		vite-plus) install_vite_plus "$install_all" ;;
		esac
	done
	if [[ $seen == *'|llvm|'* && $backend != apt ]]; then
		if [[ $backend == brew ]]; then
			verify_llvm_for_defer "$(brew --prefix llvm)/bin/clang"
		else verify_llvm_for_defer "$(command -v clang || true)"; fi
	fi
	if [[ $install_all == true ]]; then
		run_uv sync --project "$PROJECT_ROOT/tests/python/ascii_chat_tests" --frozen --managed-python
		configure_project_go
	fi
}

if [[ ${BASH_SOURCE[0]} == "$0" ]]; then main "$@"; fi
