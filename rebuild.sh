#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

echo "==> Removing existing build directory"
rm -rf build

echo "==> Configuring host build (Debug)"
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug

echo "==> Building host"
cmake --build build/host --parallel

echo "==> Running tests"
ctest --test-dir build/host --output-on-failure --no-tests=error

echo "==> Rebuild complete"
