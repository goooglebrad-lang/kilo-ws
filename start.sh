#!/usr/bin/env bash
# Start both Web UI backends and open the two pages in a browser.
#   wc_server   -> http://127.0.0.1:8080/   (product WC UI)
#   sim_server  -> http://127.0.0.1:8081/   (simulator UI)
set -uo pipefail

cd "$(dirname "$0")"

BIN_DIR="build/host/bin"
WC_BIN="$BIN_DIR/wc_server"
SIM_BIN="$BIN_DIR/sim_server"
RUN_DIR=".run"
WC_PORT="${WC_PORT:-8080}"
SIM_PORT="${SIM_PORT:-8081}"

mkdir -p "$RUN_DIR"

if [ ! -x "$WC_BIN" ] || [ ! -x "$SIM_BIN" ]; then
    echo "error: server binaries not found under $BIN_DIR" >&2
    echo "build them first with: ./rebuild.sh" >&2
    exit 1
fi

start_server() {
    local name="$1" bin="$2" port="$3"
    "$bin" "$port" > "$RUN_DIR/$name.log" 2>&1 &
    echo $! > "$RUN_DIR/$name.pid"
    sleep 0.4
    if ! kill -0 "$(cat "$RUN_DIR/$name.pid")" 2>/dev/null; then
        echo "error: $name failed to start (port $port in use?). See $RUN_DIR/$name.log" >&2
        exit 1
    fi
    echo "started $name (pid $(cat "$RUN_DIR/$name.pid")) on port $port"
}

start_server wc_server "$WC_BIN" "$WC_PORT"
start_server sim_server "$SIM_BIN" "$SIM_PORT"

WC_URL="http://127.0.0.1:$WC_PORT/"
SIM_URL="http://127.0.0.1:$SIM_PORT/"

echo
echo "WC product UI:  $WC_URL"
echo "Simulator UI:   $SIM_URL"

open_browser() {
    if command -v xdg-open >/dev/null 2>&1; then
        xdg-open "$1" >/dev/null 2>&1 &
    elif command -v open >/dev/null 2>&1; then
        open "$1" >/dev/null 2>&1 &
    else
        echo "(no xdg-open/open found; open the links above manually)" >&2
    fi
}

open_browser "$WC_URL"
open_browser "$SIM_URL"
