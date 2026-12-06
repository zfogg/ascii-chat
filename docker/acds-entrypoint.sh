#!/usr/bin/env bash

set -e

keys=(--key /acds/key)
if [[ -s /acds/key.gpg ]]; then
  keys+=(--key /acds/key.gpg)
fi

/usr/local/bin/ascii-chat \
	--log-file /tmp/acds.log --log-level debug \
	discovery-service 0.0.0.0 :: --port 27225 --websocket-port 27227 \
	--database /data/acds.db \
	"${keys[@]}" \
	--status-screen=false
