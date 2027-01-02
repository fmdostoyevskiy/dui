#!/bin/sh
# Lays out, clicks and renders the options page on the host (no game needed): build/settings.ppm.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-settings.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/settings.c -lm -pthread -o build/test-settings
./build/test-settings
