#!/usr/bin/env bash
set -euo pipefail

detector=$1
binary=$2
logs=$3
mkdir -p "$logs"

case "$detector" in
  asan)
    export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:exitcode=97
    export LSAN_OPTIONS=exitcode=97
    ;;
  valgrind) ;;
  *) echo "Unknown memory detector: $detector" >&2; exit 2 ;;
esac

run_checked() {
  local name=$1 limit=$2
  shift 2
  local -a timeout_args=(--kill-after=10s)
  if [[ $name == server ]]; then
    timeout_args+=(--preserve-status)
  fi
  local -a command=("$@")
  if [[ $detector == valgrind ]]; then
    : >"$logs/$name.valgrind.log"
    command=(valgrind --leak-check=full --show-leak-kinds=all
      --errors-for-leak-kinds=definite,possible --error-exitcode=97
      "--log-file=$logs/$name.valgrind.log" "${command[@]}")
  fi
  local status=0
  timeout "${timeout_args[@]}" "$limit" "${command[@]}" >"$logs/$name.log" 2>&1 || status=$?
  if (( status != 0 )); then
    cat "$logs/$name.log" >&2
    if [[ -f $logs/$name.valgrind.log ]]; then
      cat "$logs/$name.valgrind.log" >&2
    fi
    return "$status"
  fi
  if [[ $detector == valgrind ]] &&
    ! grep -Eq '^==[0-9]+== ERROR SUMMARY: 0 errors from ' "$logs/$name.valgrind.log"; then
    echo "Missing clean Valgrind report for $name" >&2
    return 1
  fi
}

# Fail closed if the detector stops reporting a real leak as an error.
cat >"$logs/leak.c" <<'EOF'
#include <stdlib.h>
__attribute__((noinline)) static void leak(void) {
  volatile char *p = malloc(37);
  if (!p)
    exit(2);
  *p = 1;
}
int main(void) {
  leak();
  return 0;
}
EOF
flags=()
if [[ $detector == asan ]]; then
  flags=(-fsanitize=address)
fi
"${CC:-clang}" -g -O0 "${flags[@]}" "$logs/leak.c" -o "$logs/leak"
status=0
run_checked known-leak 20s "$logs/leak" || status=$?
if [[ $status != 97 ]]; then
  echo "Expected a known leak to exit 97, got $status" >&2
  exit 1
fi
if [[ $detector == asan ]]; then
  grep -F 'LeakSanitizer: detected memory leaks' "$logs/known-leak.log"
else
  grep -E 'definitely lost: 37 bytes in 1 blocks' "$logs/known-leak.valgrind.log"
fi
if [[ $binary == --self-test ]]; then
  exit 0
fi

# Exercise a real client/server session. Only the server needs a scheduled
# SIGTERM, since the client exits after its snapshot.
: >"$logs/server-app.log"
export ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK=1
run_checked server 40s "$binary" --no-check-update --log-file "$logs/server-app.log" \
  server 127.0.0.1 --port 27224 --websocket-port 27225 --status-screen=false \
  --password memory-ci-loopback &
server_pid=$!
client_started=false
client_status=0
for (( attempt = 0; attempt < 200; attempt++ )); do
  if grep -q 'Listening' "$logs/server-app.log" 2>/dev/null; then
    client_started=true
    run_checked client 25s "$binary" --no-check-update client 127.0.0.1:27224 \
      --password memory-ci-loopback --test-pattern --audio=false --video-codec raw \
      --snapshot --snapshot-delay=1 || client_status=$?
    break
  fi
  if ! kill -0 "$server_pid" 2>/dev/null; then
    break
  fi
  sleep 0.1
done
server_status=0
wait "$server_pid" || server_status=$?
if [[ $client_started == false ]]; then
  echo "Server did not become ready for the memory-test client" >&2
  exit 1
fi
if (( client_status != 0 || server_status != 0 )); then
  echo "Memory checks failed (server=$server_status, client=$client_status)" >&2
  exit 1
fi
