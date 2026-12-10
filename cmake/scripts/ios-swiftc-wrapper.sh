#!/bin/bash

# CMake propagates the native C optimization interface to mixed-language
# targets. Swift accepts the shared include/define arguments, but not the C
# spelling of optimization and warning switches. Keep those switches out of
# Swift while forwarding the rest of the target's real build command.
filtered=()
skip_next=0
for arg in "$@"; do
  if [ "$skip_next" = 1 ]; then skip_next=0; continue; fi
  if [ "$arg" = "-framework" ]; then
    filtered+=("$arg")
    continue
  fi
  case "$arg" in
    -O0|-O1|-O2|-O3|-g0|-g3|-Wall|-Wextra|-Wformat=2|-Wwrite-strings|-Wnull-dereference|-Wformat-security|-Wconditional-uninitialized|-Widiomatic-parentheses|-Wno-comma|-Wno-format-nonliteral|-Wno-incompatible-pointer-types-discards-qualifiers|-funroll-loops|-fstrict-aliasing|-ftree-vectorize|-pipe|-fno-omit-frame-pointer|-fomit-frame-pointer|-foptimize-sibling-calls|-fstack-protector-strong|-falign-loops=32|-falign-functions=32|-fmerge-all-constants|-fdata-sections|-ffunction-sections|-fPIC|-fPIE|-ftls-model=global-dynamic|-ffile-prefix-map=*|-rtlib=*|-Wl,*|-mllvm|-polly|-f*)
      [ "$arg" = "-mllvm" ] && skip_next=1
      continue
      ;;
  esac
  filtered+=("$arg")
done
module_cache=${ASCIICHAT_SWIFT_MODULE_CACHE:-/private/tmp/ascii-chat-swift-module-cache}
mkdir -p "$module_cache"
exec xcrun swiftc "${filtered[@]}" -module-cache-path "$module_cache"
