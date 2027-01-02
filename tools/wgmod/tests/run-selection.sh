#!/bin/sh
# Lays out, clicks and renders the selection panel on the host (no game needed): build/selection.ppm.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-selection.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/selection.c -lm -pthread -o build/test-selection
./build/test-selection
