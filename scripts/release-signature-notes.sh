#!/usr/bin/env bash
set -euo pipefail

usage() { printf 'Usage: %s RELEASE_TAG ASSET_DIRECTORY KEY_REF [--macos-signed]\n\nPrint signature verification notes for a release.\n' "$0"; }
if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	usage
	exit 0
fi

if (($# < 3 || $# > 4)) || [[ -n "${4:-}" && "$4" != --macos-signed ]]; then
	usage >&2
	exit 2
fi

tag="$1"
assets="$2"
key_ref="$3"
repo="${GITHUB_REPOSITORY:-zfogg/ascii-chat}"
crypto="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../deploy/crypto" && pwd)"
key=release-signing-openpgp-ed25519.asc
sample="ascii-chat-${tag#v}-Linux-amd64.tar.gz"
raw="https://raw.githubusercontent.com/$repo/$key_ref/deploy/crypto"
downloads="https://github.com/$repo/releases/download/$tag"

keyring=$(mktemp -d)
trap 'rm -rf -- "$keyring"' EXIT
fingerprint="${RELEASE_OPENPGP_FINGERPRINT:?Missing OpenPGP fingerprint}"
short="${RELEASE_OPENPGP_SHORT:?Missing OpenPGP key ID}"
[[ "$fingerprint" =~ ^[0-9A-F]{40}$ && "$short" == "${fingerprint: -16}" ]]
gpg --homedir "$keyring" --batch --dearmor --output "$keyring/release.gpg" "$crypto/$key"
gpgv --homedir "$keyring" --keyring "$keyring/release.gpg" "$assets/$sample.asc" "$assets/$sample"

cat <<EOF
## Signing keys and verification

- **OpenPGP** (key ID \`$short\`) — full fingerprint \`$fingerprint\`. [Download the public key]($raw/$key)
EOF

if [[ "${4:-}" == --macos-signed ]]; then
	cert=macos-installer-signing-x509-rsa.pem
	cert_fingerprint="${RELEASE_MACOS_FINGERPRINT:?Missing macOS certificate fingerprint}"
	cert_short="${RELEASE_MACOS_SHORT:?Missing macOS certificate fingerprint prefix}"
	[[ "$cert_fingerprint" =~ ^[0-9A-F]{64}$ && "$cert_short" == "${cert_fingerprint:0:16}" ]]
	printf -- '- **macOS installer** (SHA-256 prefix `%s`) — full fingerprint `%s`. [Download the certificate](%s/%s)\n' \
		"$cert_short" "$cert_fingerprint" "$raw" "$cert"
fi

cat <<EOF

Each \`.asc\` file is a detached OpenPGP signature for the release asset with the same name minus \`.asc\`. Download both files. Compare the full fingerprint GPG displays with the one above before importing the key.

\`\`\`bash
curl -fLO '$raw/$key'
curl -fL -O '$downloads/$sample' -O '$downloads/$sample.asc'
gpg --show-keys --fingerprint '$key'
gpg --import '$key'
gpg --verify '$sample.asc' '$sample'
\`\`\`
EOF

if [[ "${4:-}" == --macos-signed ]]; then
	cat <<'EOF'

The macOS `.pkg` files also carry an embedded signature. Run `pkgutil --check-signature path/to/installer.pkg` and compare the certificate’s SHA-256 fingerprint with the value above. macOS reports the self-signed certificate as untrusted by default. Use the matching `.asc` to verify the download with GPG.
EOF
fi

printf '\n'
