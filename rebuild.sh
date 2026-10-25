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

echo "==> Removing existing build directory ($BUILD_DIR)"
rm -rf "$BUILD_DIR"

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
