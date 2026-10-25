#!/usr/bin/env bash
# Stop the Web UI servers started by start.sh.
set -uo pipefail

cd "$(dirname "$0")"

RUN_DIR=".run"

stop_one() {
    local name="$1"
    local pidfile="$RUN_DIR/$name.pid"
    if [ ! -f "$pidfile" ]; then
        echo "$name: not running (no pid file)"
        return 0
    fi

    local pid
    pid="$(cat "$pidfile" 2>/dev/null || true)"
    if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
        kill "$pid" 2>/dev/null || true
        sleep 0.3
        if kill -0 "$pid" 2>/dev/null; then
            kill -9 "$pid" 2>/dev/null || true
        fi
        echo "stopped $name (pid $pid)"
    else
        echo "$name: pid $pid is not running"
    fi
    rm -f "$pidfile"
}

stop_one wc_server
stop_one sim_server
