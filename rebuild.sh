#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

# Default build option is `sim` (simulation platform + firmware size gate).
# Pass `target` to build only the cross-compiled firmware.
PRESET="${1:-sim}"

case "$PRESET" in
    sim|target) ;;
    *)
        echo "usage: $0 [sim|target]   (default: sim)" >&2
        exit 2
        ;;
esac

if [ "$PRESET" = "sim" ]; then
    BUILD_DIR="build/host"
else
    BUILD_DIR="build/target"
fi

stop_servers() {
    local pidfile pid
    if [ ! -d ".run" ]; then
        return 0
    fi
    for pidfile in .run/*.pid; do
        [ -f "$pidfile" ] || continue
        pid="$(cat "$pidfile" 2>/dev/null || true)"
        if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
            kill "$pid" 2>/dev/null || true
            sleep 0.3
            if kill -0 "$pid" 2>/dev/null; then
                kill -9 "$pid" 2>/dev/null || true
            fi
            echo "stopped $(basename "$pidfile" .pid) (pid $pid)"
        fi
        rm -f "$pidfile"
    done
}

echo "==> Stopping running servers"
stop_servers

echo "==> Removing existing build directory ($BUILD_DIR)"
for attempt in 1 2 3 4 5; do
    if rm -rf "$BUILD_DIR" 2>/dev/null; then
        break
    fi
    sleep 0.5
done
if [ -e "$BUILD_DIR" ]; then
    echo "error: could not remove $BUILD_DIR (files still in use)" >&2
    exit 1
fi

echo "==> Configuring ($PRESET)"
cmake --preset "$PRESET"

echo "==> Building ($PRESET)"
cmake --build --preset "$PRESET"

if [ "$PRESET" = "sim" ]; then
    echo "==> Running tests"
    ctest --test-dir "$BUILD_DIR" --output-on-failure --no-tests=error

    echo "==> Size gate summary"
    cmake --build "$BUILD_DIR" --target size-summary
fi

echo "==> Rebuild complete ($PRESET)"
