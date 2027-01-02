#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-rail.py
python3 tests/check-minimap.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/rail.c -o build/test-rail
./build/test-rail
