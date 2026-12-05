#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
pgp=deploy/crypto/release-signing-openpgp-ed25519.asc
macos=deploy/crypto/macos-installer-signing-x509-rsa.pem

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
pgp_fingerprint=$(gpg --homedir "$tmp" --batch --with-colons --show-keys "$pgp" |
	awk -F: '$1 == "pub" { keys++ } $1 == "fpr" && !seen++ { print $10 } END { if (keys != 1) exit 1 }')
macos_fingerprint=$(openssl x509 -in "$macos" -noout -fingerprint -sha256 | cut -d= -f2 | tr -d :)
[[ "$pgp_fingerprint" =~ ^[0-9A-F]{40}$ ]]
[[ "$macos_fingerprint" =~ ^[0-9A-F]{64}$ ]]

awk -v pgp_file="$pgp" -v macos_file="$macos" \
	-v pgp_id="${pgp_fingerprint: -16}" -v macos_prefix="${macos_fingerprint:0:16}" '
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
