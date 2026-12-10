#!/usr/bin/env bash

set -e
exec node "$(dirname "$0")/../../../scripts/build-web.mjs" discovery
