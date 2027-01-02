#!/bin/sh
# Renders the label lock-on tile on the host (no game needed): build/label-tile.ppm.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/label-tile.c -lm -o build/test-label-tile
./build/test-label-tile
