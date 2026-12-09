#!/bin/sh
set -eu

# ICU's cross build compiles pkgdata as a build-time executable even while
# compiling target libraries. Use the host compiler for those tool commands;
# the target compiler remains responsible for ICU itself.
host_tool=0
for arg in "$@"; do
  case "$arg" in
    *tools/*|*pkgdata*|*pkgtypes*|*makeconv*|*genmbcs*|*gencnvex*|*icuinfo*|*genrb*|*genbrk*|*gencnval*|*gensprep*|*genccode*|*gencmn*|*icupkg*|*"/bin/"*)
      host_tool=1
      break
      ;;
  esac
done
if [ "$host_tool" -eq 1 ]; then
    filtered=
    skip=0
    for arg in "$@"; do
      if [ "$skip" -gt 0 ]; then skip=$((skip - 1)); continue; fi
      case "$arg" in
        -isysroot|-target|-arch|-resource-dir) skip=1; continue ;;
        -miphoneos-version-min=*|-mios-simulator-version-min=*) continue ;;
        -L../../lib) arg="-L${ASCIICHAT_ICU_HOST_LIBDIR:?ASCIICHAT_ICU_HOST_LIBDIR is required}" ;;
        -L../../stubdata) arg="-L${ASCIICHAT_ICU_HOST_STUBDIR:?ASCIICHAT_ICU_HOST_STUBDIR is required}" ;;
      esac
      filtered="$filtered '$arg'"
    done
    eval "exec \"\${ASCIICHAT_ICU_HOST_CXX:?ASCIICHAT_ICU_HOST_CXX is required}\" $filtered"
fi
exec "${ASCIICHAT_ICU_TARGET_CXX:?ASCIICHAT_ICU_TARGET_CXX is required}" "$@"
