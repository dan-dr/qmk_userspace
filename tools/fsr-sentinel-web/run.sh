#!/usr/bin/env bash
set -euo pipefail

HOST="${HOST:-127.0.0.1}"
PORT="${PORT:-8766}"
WEB_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$WEB_DIR/../.." && pwd)"
URL="http://${HOST}:${PORT}/tools/fsr-sentinel-web/"

if ! command -v python3 >/dev/null; then
  echo "python3 is required to serve the Sentinel UI." >&2
  exit 1
fi

port_in_use() {
  python3 - "$HOST" "$PORT" <<'PY'
import socket, sys
host, port = sys.argv[1], int(sys.argv[2])
with socket.socket() as sock:
    sock.settimeout(0.2)
    sys.exit(0 if sock.connect_ex((host, port)) == 0 else 1)
PY
}

open_page() {
  if command -v open >/dev/null; then
    open "$URL"
  elif command -v xdg-open >/dev/null; then
    xdg-open "$URL" >/dev/null 2>&1 || true
  fi
}

echo "Sentinel UI: $URL"
echo "Connect the FSR / trackball half in Chrome or Edge, then use Connect."

if port_in_use; then
  echo "Already serving on ${HOST}:${PORT}; opening the page."
  open_page
  exit 0
fi

cd "$ROOT_DIR"
python3 -m http.server "$PORT" --bind "$HOST" &
server_pid=$!
trap 'kill "$server_pid" 2>/dev/null || true' EXIT INT TERM

for _ in {1..20}; do
  if port_in_use; then
    open_page
    wait "$server_pid"
    exit 0
  fi
  sleep 0.1
done

kill "$server_pid" 2>/dev/null || true
echo "Failed to start http://$HOST:$PORT" >&2
exit 1
