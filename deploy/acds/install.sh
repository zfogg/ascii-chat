#!/usr/bin/env bash
set -euo pipefail
umask 077

host=3pee
with_1password=false
local_image=false
while (($#)); do
  case "$1" in
    --host) host=${2:?Missing SSH destination}; shift ;;
    --1password) with_1password=true ;;
    --local-image) local_image=true ;;
    --help|-h)
      printf '%s\n' 'Usage: install.sh [--host SSH_HOST] [--1password] [--local-image]'
      printf '%s\n' 'See README.md for the 1Password references and manual credential layout.'
      exit 0 ;;
    *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
  esac
  shift
done

here=$(cd -- "$(dirname -- "$0")" && pwd)
bundle=$(mktemp -d)
trap 'rm -rf -- "$bundle"' EXIT
cp "$here/compose.production.yml" "$here/Caddyfile" "$here/ring.py" "$here/apply-production.sh" "$bundle/"
cp "$here/coturn/3pee.conf" "$bundle/coturn.conf"

if "$with_1password"; then
  command -v op >/dev/null
  mkdir -p "$bundle/inputs"
  read_secret() {
    case "$1" in op://ascii-chat/*) ;; *) echo 'Expected an op://ascii-chat/ reference' >&2; return 2 ;; esac
    op read "$1" >"$2"
    test -s "$2"
  }
  key_item='op://ascii-chat/discovery.ascii-chat.com Master Key SSH and GPG Keys/add more'
  read_secret "${ACDS_OP_SSH_REF:-$key_item/acds_identity}" "$bundle/inputs/ssh-key"
  read_secret "${ACDS_OP_GPG_REF:-$key_item/acds_identity.sec.gpg}" "$bundle/inputs/gpg-key"
  read_secret "${ACDS_OP_SQLITE_REF:-op://ascii-chat/ACDS Master SQLite Database Password/password}" \
    "$bundle/inputs/database-password"
  if [[ -n ${ACDS_OP_KEY_PASSWORD_REF:-} ]]; then
    read_secret "$ACDS_OP_KEY_PASSWORD_REF" "$bundle/inputs/key-password"
  fi
  if [[ -n ${ACDS_OP_TURN_SECRET_REF:-} ]]; then
    read_secret "$ACDS_OP_TURN_SECRET_REF" "$bundle/inputs/turn-secret"
  elif [[ -n ${ACDS_OP_TURN_USERNAME_REF:-} || -n ${ACDS_OP_TURN_PASSWORD_REF:-} ]]; then
    read_secret "${ACDS_OP_TURN_USERNAME_REF:?Set ACDS_OP_TURN_USERNAME_REF}" "$bundle/inputs/turn-username"
    read_secret "${ACDS_OP_TURN_PASSWORD_REF:?Set ACDS_OP_TURN_PASSWORD_REF}" "$bundle/inputs/turn-password"
  else
    read_secret "${ACDS_OP_TURN_NOTE_REF:-op://ascii-chat/ascii-chat production TURN credentials/notesPlain}" \
      "$bundle/inputs/turn-note"
  fi
fi

# The archive travels over SSH; credentials never enter argv or Compose YAML.
remote='set -eu; umask 077; d=$(mktemp -d); trap "rm -rf -- $d" EXIT; tar -xf - -C "$d"; bash "$d/apply-production.sh" "$d" '
remote+="$local_image"
tar -C "$bundle" -cf - . | ssh -T -o ClearAllForwardings=yes -- "$host" "sudo bash -c '$remote'"
