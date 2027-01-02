#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-config.py
python3 tests/check-income.py
clang -Isrc -m32 -mstackrealign -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -fdeclspec -fno-builtin -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-ignored-attributes \
    tests/startup.c -o build/test-startup
./build/test-startup
python3 tests/check-patches.py
