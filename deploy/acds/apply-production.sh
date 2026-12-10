#!/usr/bin/env bash
set -euo pipefail
umask 077

bundle=$1
local_image=${2:-false}
cd /opt
install -d -m 0755 acds
cd acds
exec 9>/run/lock/acds-install.lock
flock 9
install -d -m 0700 -o 1001 -g 1001 state credentials/identity
install -d -m 0700 credentials
install -d -m 0755 tls

if [[ -d $bundle/inputs ]]; then
  for input in ssh-key gpg-key database-password; do
    install -m 0600 -o 1001 -g 1001 "$bundle/inputs/$input" "credentials/identity/$input"
    # OpenSSH armor requires a final LF, which op read can omit.
    if [[ $input != database-password ]] && [[ $(head -c 5 "$bundle/inputs/$input") == '-----' ]]; then
      sed -e 's/\r$//' -e '$a\' "$bundle/inputs/$input" >"credentials/identity/$input"
      [[ $(tail -c 1 "credentials/identity/$input" | wc -l) == 1 ]] ||
        printf '\n' >>"credentials/identity/$input"
    fi
  done
  for input in turn-secret turn-username turn-password turn-note key-password; do
    if [[ -f $bundle/inputs/$input ]]; then
      install -m 0600 "$bundle/inputs/$input" "credentials/$input"
    fi
  done
  if [[ -f $bundle/inputs/turn-username || -f $bundle/inputs/turn-note ]]; then
    rm -f -- credentials/turn-secret
  fi
  if [[ -f $bundle/inputs/turn-username ]]; then
    rm -f -- credentials/turn-note
  fi
fi

for input in ssh-key gpg-key database-password; do
  test -s "credentials/identity/$input" || { echo "Missing ACDS credential file: $input" >&2; exit 1; }
done

ipv4=$(ip -4 route get 1.1.1.1 | awk 'NR == 1 {for (i=1; i<NF; ++i) if ($i == "src") print $(i+1)}')
ipv6=$(ip -6 -o addr show scope global | awk '$4 ~ /^[23]/ {sub(/\/.*/, "", $4); print $4; exit}')
test -n "$ipv4" && test -n "$ipv6" || { echo 'Could not identify the public addresses' >&2; exit 1; }
image=${ACDS_IMAGE:-}
if [[ -z $image && -f .env ]]; then
  image=$(sed -n 's/^ACDS_IMAGE=//p' .env | tail -n 1)
fi
printf 'ACDS_PUBLIC_IPV4=%s\nACDS_PUBLIC_IPV6=%s\n' "$ipv4" "$ipv6" > .env
if [[ -n $image ]]; then
  printf 'ACDS_IMAGE=%s\n' "$image" >> .env
  export ACDS_IMAGE=$image
fi

secret_line() {
  local value
  value=$(tr -d '\r' < "$1")
  [[ -n $value && $value != *$'\n'* ]] || { echo "Invalid credential file: $1" >&2; return 1; }
  printf '%s' "$value"
}

if [[ -s credentials/turn-secret ]]; then
  turn_secret=$(secret_line credentials/turn-secret)
  [[ $turn_secret != *[[:space:]]* ]] || { echo 'TURN shared secret cannot contain whitespace' >&2; exit 1; }
  printf '%s\n' 'use-auth-secret' "static-auth-secret=$turn_secret" > credentials/turn-auth.conf
  printf 'ASCII_CHAT_TURN_SECRET=%s\n' "$turn_secret" > credentials/turn.env
elif [[ -s credentials/turn-note ]]; then
  # The production note lists Username and Password pairs in order.
  # coturn accepts every pair. ACDS advertises the first pair in ICE config.
  awk '
    { sub(/\r$/, "") }
    /^[[:space:]]*Username[[:space:]]*[:=]/ {
      if (user != "") exit 1
      sub(/^[^:=]*[:=][[:space:]]*/, "")
      if ($0 == "" || $0 ~ /[[:space:]:]/ || seen[$0]++) exit 1
      user = $0
    }
    /^[[:space:]]*Password[[:space:]]*[:=]/ {
      sub(/^[^:=]*[:=][[:space:]]*/, "")
      if (user == "" || $0 == "" || $0 ~ /[[:space:]]/) exit 1
      print "user=" user ":" $0
      user = ""
      ++pairs
    }
    END { if (!pairs || user != "") exit 1 }
  ' credentials/turn-note > credentials/turn-users.conf || {
    echo 'Invalid username/password pairs in the TURN note' >&2
    exit 1
  }
  { printf '%s\n' 'lt-cred-mech'; cat credentials/turn-users.conf; } > credentials/turn-auth.conf
  IFS= read -r pair < credentials/turn-users.conf
  pair=${pair#user=}
  printf 'ASCII_CHAT_TURN_USERNAME=%s\nASCII_CHAT_TURN_CREDENTIAL=%s\n' \
    "${pair%%:*}" "${pair#*:}" > credentials/turn.env
else
  turn_user=$(secret_line credentials/turn-username)
  turn_pass=$(secret_line credentials/turn-password)
  [[ $turn_user != *:* && $turn_user != *[[:space:]]* && $turn_pass != *[[:space:]]* ]] ||
    { echo 'Invalid TURN username or password format' >&2; exit 1; }
  printf '%s\n' 'lt-cred-mech' "user=$turn_user:$turn_pass" > credentials/turn-auth.conf
  printf 'ASCII_CHAT_TURN_USERNAME=%s\nASCII_CHAT_TURN_CREDENTIAL=%s\n' "$turn_user" "$turn_pass" > credentials/turn.env
fi
if [[ -s credentials/key-password ]]; then
  printf 'ASCII_CHAT_KEY_PASSWORD=%s\n' "$(secret_line credentials/key-password)" >> credentials/turn.env
fi
{
  cat "$bundle/coturn.conf"
  printf 'listening-ip=%s\nrelay-ip=%s\nlistening-ip=%s\nrelay-ip=%s\n' "$ipv4" "$ipv4" "$ipv6" "$ipv6"
  cat credentials/turn-auth.conf
} > credentials/turnserver.conf
chgrp 65534 credentials/turnserver.conf
chmod 0640 credentials/turnserver.conf

# Keep the existing static users on 3478 and serve dynamic REST credentials on
# 3479. Derivation avoids placing another secret in the vault and separates the
# relay key from the public-facing TURN user passwords.
if [[ -s credentials/turn-secret ]]; then
  rest_secret=$(secret_line credentials/turn-secret)
else
  rest_secret=$(python3 -c 'import hashlib,hmac; from pathlib import Path; print(hmac.new(Path("credentials/identity/ssh-key").read_bytes(), b"ascii-chat:acds:coturn-rest:v1", hashlib.sha256).hexdigest())')
fi
sed -e 's/^listening-port=.*/listening-port=3479/' \
    -e 's/^min-port=.*/min-port=49300/' -e 's/^max-port=.*/max-port=49399/' \
    "$bundle/coturn.conf" > credentials/turnserver-rest.conf
printf 'listening-ip=%s\nrelay-ip=%s\nlistening-ip=%s\nrelay-ip=%s\n' "$ipv4" "$ipv4" "$ipv6" "$ipv6" >> credentials/turnserver-rest.conf
printf 'use-auth-secret\nstatic-auth-secret=%s\n' "$rest_secret" >> credentials/turnserver-rest.conf
chgrp 65534 credentials/turnserver-rest.conf
chmod 0640 credentials/turnserver-rest.conf
sed -i '/^ASCII_CHAT_TURN_USERNAME=/d; /^ASCII_CHAT_TURN_CREDENTIAL=/d; /^ASCII_CHAT_TURN_SECRET=/d' credentials/turn.env
printf 'ASCII_CHAT_TURN_SECRET=%s\n' "$rest_secret" >> credentials/turn.env
unset rest_secret

if [[ ! -s tls/cert.pem || ! -s tls/key.pem ]]; then
  openssl req -new -x509 -newkey rsa:2048 -nodes -days 3650 \
    -subj /CN=127.0.0.1 -addext subjectAltName=IP:127.0.0.1 \
    -keyout tls/key.pem -out tls/cert.pem
  chown 1001:1001 tls/key.pem
  chmod 0644 tls/cert.pem
fi

install -m 0644 "$bundle/Caddyfile" Caddyfile
install -m 0644 "$bundle/ring.py" ring.py
export RING_SOURCE_SHA
RING_SOURCE_SHA=$(sha256sum ring.py | cut -d ' ' -f 1)
install -m 0644 "$bundle/compose.production.yml" compose.next.yml
next=(docker compose -f compose.next.yml)
"${next[@]}" config --quiet
if "$local_image"; then
  docker image inspect "${ACDS_IMAGE:-ghcr.io/zfogg/ascii-chat:latest}" >/dev/null
  "${next[@]}" pull --policy missing coturn coturn-rest public-https ring
else
  "${next[@]}" pull
fi

backup=
if [[ -f compose.yml ]]; then
  cp -p compose.yml compose.previous.yml
fi

rollback() {
  local status=$1
  trap - ERR
  if [[ -n $backup ]]; then
    docker compose -f compose.next.yml stop discovery || true
    rm -f -- state/acds.db state/acds.db-wal state/acds.db-shm
    cp -p "$backup"/acds.db* state/
    printf 'Restored the plaintext database from %s\n' "$backup" >&2
  fi
  if [[ -f compose.previous.yml ]]; then
    cp -p compose.previous.yml compose.yml
    docker compose -f compose.yml up --pull never --detach --no-deps discovery || true
  fi
  exit "$status"
}
trap 'rollback "$?"' ERR

if [[ -f state/acds.db && $(head -c 15 state/acds.db) == 'SQLite format 3' ]]; then
  docker compose -f compose.yml stop discovery
  backup_dir=$(mktemp -d /opt/acds/acds-pre-encryption.XXXXXXXX)
  for database_file in state/acds.db state/acds.db-wal state/acds.db-shm; do
    [[ ! -f $database_file ]] || cp -p "$database_file" "$backup_dir/"
  done
  backup=$backup_dir
  "${next[@]}" run --pull never --rm --no-deps discovery discovery-service \
      --database /home/ascii/acds-state/acds.db \
      --database-password-file /home/ascii/acds-identity/database-password --database-migrate
  printf 'Saved the pre-migration database in %s\n' "$backup"
fi

"${next[@]}" up --pull never --detach --wait --wait-timeout 90
ready=false
for attempt in {1..45}; do
  if "${next[@]}" logs --no-color --tail 25 discovery | grep -F 'Server accepting connections on port 27225' >/dev/null; then
    ready=true
    break
  fi
  sleep 1
done
if ! "$ready"; then
  echo 'ACDS did not start accepting TCP connections' >&2
  rollback 1
fi
install -m 0644 compose.next.yml compose.production.yml
install -m 0644 compose.next.yml compose.yml
rm -f -- compose.next.yml
trap - ERR
