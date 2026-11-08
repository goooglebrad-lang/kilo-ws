#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

# Default build option is `sim` (simulation platform + firmware size gate).
# Pass `target` to build only the cross-compiled firmware.
# Pass `--cold` to also delete build/target, forcing a full firmware rebuild
# (use when a stale report is suspected or CMake/Make detected no changes).
PRESET=""
COLD=0
for arg in "$@"; do
    case "$arg" in
        sim|target)
            if [ -n "$PRESET" ]; then
                echo "usage: $0 [sim|target] [--cold]   (default: sim)" >&2
                exit 2
            fi
            PRESET="$arg"
            ;;
        --cold)
            COLD=1
            ;;
        *)
            echo "usage: $0 [sim|target] [--cold]   (default: sim)" >&2
            exit 2
            ;;
    esac
done
PRESET="${PRESET:-sim}"

if [ "$PRESET" = "sim" ]; then
    BUILD_DIR="build/host"
else
    BUILD_DIR="build/target"
fi

REMOVE_DIRS=("$BUILD_DIR")
if [ "$PRESET" = "sim" ] && [ "$COLD" -eq 1 ]; then
    REMOVE_DIRS+=("build/target")
fi

echo "==> Stopping running servers"
./stop.sh || true

echo "==> Removing existing build directories (${REMOVE_DIRS[*]})"
for dir in "${REMOVE_DIRS[@]}"; do
    for attempt in 1 2 3 4 5; do
        if rm -rf "$dir" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done
    if [ -e "$dir" ]; then
        echo "error: could not remove $dir (files still in use)" >&2
        exit 1
    fi
done

echo "==> Configuring ($PRESET)"
cmake --preset "$PRESET"

echo "==> Building ($PRESET)"
cmake --build --preset "$PRESET"

if [ "$PRESET" = "sim" ]; then
    echo "==> Running tests"
    ctest --test-dir "$BUILD_DIR" --output-on-failure --no-tests=error

    echo "==> Size gate summary"
    cmake -DJSON_DIR="$PWD/build/target/firmware" -P cmake/size_summary.cmake
fi

echo "==> Rebuild complete ($PRESET)"
