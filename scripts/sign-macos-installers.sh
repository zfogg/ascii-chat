#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

usage() { printf 'Usage: %s PUBLIC_CERTIFICATE INSTALLER.pkg [...]\n\nSign macOS installer packages using the configured signing identity.\n' "$0"; }
if [[ ${1:-} == -h || ${1:-} == --help ]]; then
	usage
	exit 0
fi

if (($# < 2)); then
	usage >&2
	exit 2
fi
: "${MACOS_INSTALLER_SIGNING_P12_BASE64:?Missing installer signing identity}"
: "${MACOS_INSTALLER_SIGNING_PASSWORD:?Missing installer signing password}"

certificate="$1"
shift
openssl x509 -in "$certificate" -noout -checkend 0
fingerprint=$(openssl x509 -in "$certificate" -noout -fingerprint -sha256 | cut -d= -f2 | tr -d :)

umask 077
workdir=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/ascii-chat-signing.XXXXXXXX")
trap 'rm -rf -- "$workdir"' EXIT
printf '%s' "$MACOS_INSTALLER_SIGNING_P12_BASE64" | openssl base64 -d -A -out "$workdir/identity.p12"
printf '%s' "$MACOS_INSTALLER_SIGNING_PASSWORD" >"$workdir/password"
unset MACOS_INSTALLER_SIGNING_P12_BASE64 MACOS_INSTALLER_SIGNING_PASSWORD

asset=apple-codesign-0.29.0-macos-universal.tar.gz
curl --fail --silent --show-error --location --retry 3 \
	--output "$workdir/$asset" \
	"https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign/0.29.0/$asset"
(
	cd "$workdir"
	printf '%s  %s\n' d98372d5524226ccf9dc0eda03d4e4f5826182dabb2fc3f2bd303ed9113a748d "$asset" | shasum -a 256 -c -
	tar -xzf "$asset"
)
signer=$(find "$workdir" -type f -name rcodesign -print -quit)
test -x "$signer"

for package in "$@"; do
	test -f "$package"
	signed="$workdir/signed.pkg"
	"$signer" sign --timestamp-url none --p12-file "$workdir/identity.p12" \
		--p12-password-file "$workdir/password" "$package" "$signed"

	# pkgutil exits 1 for a valid signature from a self-signed certificate.
	status=0
	report=$(pkgutil --check-signature "$signed") || status=$?
	printf '%s\n' "$report"
	actual=$(awk '/SHA256 Fingerprint:/ { getline; first=$0; getline; print first $0; exit }' <<<"$report" | tr -d '[:space:]')
	if { ((status != 0)) && { ((status != 1)) || ! grep -Fq 'Status: signed by untrusted certificate' <<<"$report"; }; } ||
		[[ "$actual" != "$fingerprint" ]]; then
		echo "Installer signature verification failed: $package" >&2
		exit 1
	fi
	mv -f -- "$signed" "$package"
done
