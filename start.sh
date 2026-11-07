#!/usr/bin/env bash
# Start the merged Web UI backend and open the two pages in a browser.
#   sim_wc_server -> http://127.0.0.1:8080/  (product WC UI)
#                    http://127.0.0.1:8081/  (simulator UI)
# Set BIND to control the listen address (default 0.0.0.0 = reachable from other
# devices on the LAN; use BIND=127.0.0.1 to restrict to this machine).
set -uo pipefail

cd "$(dirname "$0")"

BIN_DIR="build/host/bin"
BIN="$BIN_DIR/sim_wc_server"
RUN_DIR=".run"
WC_PORT="${WC_PORT:-8080}"
SIM_PORT="${SIM_PORT:-8081}"
BIND="${BIND:-0.0.0.0}"
NAME="sim_wc_server"

mkdir -p "$RUN_DIR"

if [ ! -x "$BIN" ]; then
    echo "error: server binary not found under $BIN_DIR" >&2
    echo "build it first with: ./rebuild.sh" >&2
    exit 1
fi

"$BIN" --wc-port "$WC_PORT" --sim-port "$SIM_PORT" --bind "$BIND" \
    --persist "$RUN_DIR/wc_state.json" \
    > "$RUN_DIR/$NAME.log" 2>&1 &
echo $! > "$RUN_DIR/$NAME.pid"
sleep 0.4
if ! kill -0 "$(cat "$RUN_DIR/$NAME.pid")" 2>/dev/null; then
    echo "error: $NAME failed to start (ports $WC_PORT/$SIM_PORT in use?). See $RUN_DIR/$NAME.log" >&2
    exit 1
fi
echo "started $NAME (pid $(cat "$RUN_DIR/$NAME.pid")) on ports $WC_PORT (WC) and $SIM_PORT (sim)"

WC_URL="http://127.0.0.1:$WC_PORT/"
SIM_URL="http://127.0.0.1:$SIM_PORT/"

echo
echo "WC product UI:  $WC_URL"
echo "Simulator UI:   $SIM_URL"

if [ "$BIND" != "127.0.0.1" ]; then
    LAN_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
    if [ -n "$LAN_IP" ]; then
        echo
        echo "LAN WC product UI:  http://$LAN_IP:$WC_PORT/"
        echo "LAN Simulator UI:   http://$LAN_IP:$SIM_PORT/"
    fi
fi

open_browser() {
    if command -v xdg-open >/dev/null 2>&1; then
        xdg-open "$1" >/dev/null 2>&1 &
    elif command -v open >/dev/null 2>&1; then
        open "$1" >/dev/null 2>&1 &
    else
        echo "(no xdg-open/open found; open the links above manually)" >&2
    fi
}

# open_browser "$WC_URL"
# open_browser "$SIM_URL"
