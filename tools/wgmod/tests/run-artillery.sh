#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-artillery.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/artillery.c -o build/test-artillery
./build/test-artillery
