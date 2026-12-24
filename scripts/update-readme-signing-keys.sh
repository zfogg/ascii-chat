#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
pgp=deploy/crypto/release-signing-openpgp-ed25519.asc
macos=deploy/crypto/macos-installer-signing-x509-rsa.pem
[[ "${1:-}" =~ ^[0-9A-F]{16}$ && "${2:-}" =~ ^[0-9A-F]{16}$ ]] || {
	echo "Usage: $0 OPENPGP_KEY_ID MACOS_SHA256_PREFIX" >&2
	exit 2
}

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
awk -v pgp_file="$pgp" -v macos_file="$macos" -v pgp_id="$1" -v macos_prefix="$2" '
	/^<!-- release-signing-keys:start -->\r?$/ {
		if (started++) exit 1
		in_block = 1
		eol = /\r$/ ? "\r\n" : "\n"
		print
		printf "- **OpenPGP** (key ID `%s`). [Public key](%s)%s", pgp_id, pgp_file, eol
		printf "- **macOS installer** (SHA-256 prefix `%s`). [Public certificate](%s)%s", macos_prefix, macos_file, eol
		next
	}
	/^<!-- release-signing-keys:end -->\r?$/ {
		if (!in_block || ended++) exit 1
		in_block = 0
	}
	!in_block { print }
	END { if (started != 1 || ended != 1) exit 1 }
' README.md >"$tmp/README.md" || {
	echo "Expected one release-signing-keys block in README.md" >&2
	exit 1
}

if ! cmp -s README.md "$tmp/README.md"; then
	cat "$tmp/README.md" >README.md
fi
