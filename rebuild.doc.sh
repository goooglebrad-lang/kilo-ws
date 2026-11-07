#!/usr/bin/env bash
# Build the Doxygen API documentation only (no application build/tests).
# Output: build/docs/doxygen/html/index.html
set -euo pipefail

cd "$(dirname "$0")"

BUILD_DIR="build/host"
OUT_DIR="build/docs/doxygen/html"

if ! command -v doxygen >/dev/null 2>&1; then
    echo "error: doxygen is not installed" >&2
    echo "install it first, e.g.:" >&2
    echo "  sudo apt-get install -y doxygen graphviz" >&2
    exit 1
fi

echo "==> Configuring (docs enabled)"
cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Debug -DIRR_BUILD_DOCS=ON

# Doxygen only creates the final directory component, so ensure the full output
# parent exists before invoking it.
mkdir -p build/docs/doxygen

echo "==> Generating documentation"
cmake --build "$BUILD_DIR" --target docs

echo
echo "Documentation: $(pwd)/$OUT_DIR/index.html"
