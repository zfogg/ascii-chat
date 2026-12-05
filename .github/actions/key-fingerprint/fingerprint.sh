#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

if (( $# != 2 )); then
	echo "Usage: $0 {openpgp|x509} PUBLIC_KEY_FILE" >&2
	exit 2
fi

case "$1" in
	openpgp)
		keyring=$(mktemp -d)
		trap 'rm -rf -- "$keyring"' EXIT
		fingerprint=$(gpg --homedir "$keyring" --batch --with-colons --show-keys -- "$2" |
			awk -F: '$1 == "pub" { keys++ } $1 == "fpr" && !seen++ { print $10 } END { if (keys != 1) exit 1 }')
		[[ "$fingerprint" =~ ^[0-9A-F]{40}$ ]]
		short="${fingerprint: -16}"
		;;
	x509)
		fingerprint=$(openssl x509 -in "$2" -noout -fingerprint -sha256 | cut -d= -f2 | tr -d :)
		[[ "$fingerprint" =~ ^[0-9A-F]{64}$ ]]
		short="${fingerprint:0:16}"
		;;
	*)
		echo "Unsupported public key type: $1" >&2
		exit 2
		;;
esac

printf 'fingerprint=%s\nshort=%s\n' "$fingerprint" "$short"
