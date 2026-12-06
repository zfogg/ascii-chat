#!/usr/bin/env zsh

set -e

# Check if any web files are staged
if echo "$all_staged" | grep -q "^web/"; then
	echo "📝 Checking web projects..."
	cd web
	dprint check .
	node node_modules/vite-plus/bin/vp check --no-fmt
	cd - >/dev/null
fi
