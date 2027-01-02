#!/usr/bin/env bash
set -euo pipefail
package=$1
tools=$2
case "$package" in
ascii-chat) x64="$RUNTIME_X64_SHA256"; arm="$RUNTIME_ARM64_SHA256" ;;
libasciichat) x64="$LIB_X64_SHA256"; arm="$LIB_ARM64_SHA256" ;;
*) exit 1 ;;
esac
[[ "$REPOSITORY" == zfogg/ascii-chat && "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
[[ "$x64" =~ ^[[:xdigit:]]{64}$ && "$arm" =~ ^[[:xdigit:]]{64}$ ]]
mkdir -p "$tools"
base="https://github.com/$REPOSITORY/releases/download/v$VERSION"
script="$tools/chocolateyInstall.ps1"
curl -fsSL "$base/$package-install.ps1" -o "$script"
curl -fsSL "$base/$package-install.ps1.asc" -o "$tools/signature.asc"
gpg --dearmor <deploy/crypto/release-signing-openpgp-ed25519.asc >"$tools/release.gpg"
gpgv --keyring "$tools/release.gpg" "$tools/signature.asc" "$script"
rm "$tools/signature.asc" "$tools/release.gpg"
cat >"$tools/packages.json" <<EOF
{
  "amd64": {"url": "$base/$package-$VERSION-Windows-amd64.zip", "sha256": "$x64"},
  "arm64": {"url": "$base/$package-$VERSION-Windows-arm64.zip", "sha256": "$arm"}
}
EOF
