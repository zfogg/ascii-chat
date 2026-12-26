#!/usr/bin/env bash
# Run after cmake --preset release-musl, once cold and again with the same cache.
set -euo pipefail
parent=${1:-build/release-musl}
target=asciichat-fontconfig-build
init=$(ninja -C "$parent" -t commands "$target" |
	sed -n 's|.*-DCACHED_DEPENDENCY_INIT=\([^ ]*/fontconfig/[^ ]*/initial.cmake\).*|\1|p')
child=${init%/*}/build
log=$child/external/src/fontconfig-project-build/config.log
test -f "$init"
if ! cmake --build "$parent" --target "$target"; then
	if test -f "$log"; then
		tail -n 200 "$log"
		grep -B 12 'cannot run C compiled programs' "$log" || true
	fi
	exit 1
fi

# Check the arguments Autoconf received, not the parent CMake variables.
value() { sed -n "s|^$1:[^=]*=||p" "$child/CMakeCache.txt"; }
prefix=$(value FONTCACHE_PREFIX)
build=$(CC_FOR_BUILD="$(value FONTCACHE_CC_FOR_BUILD)" sh "$(value FONTCONFIG_SOURCE_DIR)/config.guess")
host=$(value MUSL_TARGET)
test -n "$host"
grep -F -- "--build=$build" "$log"
grep -F -- "--host=$host" "$log"
test -s "$child/external/src/fontconfig-project-build/src/fcarch.o"
test ! -e "$child/external/src/fontconfig-project-build/src/fcarch"
test -s "$prefix/lib/libfontconfig.a"
if ar t "$prefix/lib/libfontconfig.a" | grep -E '\.a$|^r?crt[1in]\.o$'; then
	echo "Unexpected runtime input in libfontconfig.a" >&2
	exit 1
fi
test -s "$prefix/include/fontconfig/fontconfig.h"
test -s "$prefix/etc/fonts/fonts.conf"

# Cross configure skips this run probe. Replay its link in Autoconf order
# to catch libc preceding conftest.c, without executing a target binary.
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat >"$tmp/conftest.c" <<'EOF'
#include <stdio.h>
int main(void) {
    FILE *f = fopen("conftest.out", "w");
    return ferror(f) || fclose(f) != 0;
}
EOF
read -r -a cflags <<<"$(value FONTCACHE_CFLAGS)"
read -r -a ldflags <<<"$(value FONTCACHE_LDFLAGS)"
"$(value FONTCACHE_CC)" -o "$tmp/probe" "${cflags[@]}" "${ldflags[@]}" "$tmp/conftest.c"
readelf -l -d "$tmp/probe" >"$tmp/elf"
if grep -E 'INTERP|NEEDED' "$tmp/elf"; then
	exit 1
fi
sha256sum "$prefix/lib/libfontconfig.a"
