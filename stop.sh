#!/usr/bin/env bash
# Stop the merged Web UI server (and any lingering instances) started by start.sh.
#
# Kills whatever is actually bound to the server ports, not just the process
# named in the pid file: stale pid files (crashed server, reused pid) or
# orphaned instances would otherwise be left running.
set -uo pipefail

cd "$(dirname "$0")"

RUN_DIR=".run"
NAME="sim_wc_server"
WC_PORT="${WC_PORT:-8080}"
SIM_PORT="${SIM_PORT:-8081}"

# Send a signal to every process listening on a TCP port.
port_signal() {
    local signal="$1"
    local port="$2"
    if command -v fuser >/dev/null 2>&1; then
        fuser -k -"$signal" "${port}/tcp" >/dev/null 2>&1 || true
    elif command -v lsof >/dev/null 2>&1; then
        local pids
        pids="$(lsof -tiTCP:"${port}" -sTCP:LISTEN 2>/dev/null || true)"
        [ -n "$pids" ] && kill -"$signal" $pids 2>/dev/null || true
    fi
}

# 1) Graceful SIGTERM: tracked pid file first, then the port listeners. Give
# the server time to flush its durable state (F44) before the hard kill.
if [ -f "$RUN_DIR/$NAME.pid" ]; then
    pid="$(cat "$RUN_DIR/$NAME.pid" 2>/dev/null || true)"
    [ -n "$pid" ] && kill "$pid" 2>/dev/null || true
fi
port_signal TERM "$WC_PORT"
port_signal TERM "$SIM_PORT"

sleep 2

# 2) Hard SIGKILL for anything that survived.
port_signal KILL "$WC_PORT"
port_signal KILL "$SIM_PORT"

rm -f "$RUN_DIR/$NAME.pid"
echo "stopped $NAME"
