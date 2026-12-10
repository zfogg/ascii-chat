#!/bin/sh
set -e

all_staged=$(git diff --cached --name-only --diff-filter=ACM)

# Stage man pages that the web build already generated.
if printf '%s\n' "$all_staged" | grep -Eq "^(web/www/|web/packages/)"; then
  manpage_files=$(command -p ls web/www/public/ascii-chat*-man*.html 2>/dev/null || true)
  for manpage_file in $manpage_files; do
    if [ -f "$manpage_file" ] && git diff --cached --quiet -- "$manpage_file" && ! git diff --quiet -- "$manpage_file"; then
      git add -- "$manpage_file"
      echo "📦 Auto-staged man page asset: $manpage_file"
    fi
  done
fi

# Stage WASM assets that the web build already generated.
web_src_changed=$(printf '%s\n' "$all_staged" | grep -E "^(web/web/|src/web/|web/packages/)" | grep -v "^web/web/src/wasm/dist/" || true)
if [ -n "$web_src_changed" ]; then
  wasm_files="web/web/src/wasm/dist/mirror.js web/web/src/wasm/dist/mirror.wasm"
  for wasm_file in $wasm_files; do
    if [ -f "$wasm_file" ] && git diff --cached --quiet -- "$wasm_file" && ! git diff --quiet -- "$wasm_file"; then
      git add -- "$wasm_file"
      echo "📦 Auto-staged WASM asset: $wasm_file"
    fi
  done
fi
