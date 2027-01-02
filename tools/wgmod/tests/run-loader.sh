#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -fdeclspec -fno-builtin -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-ignored-attributes \
    tests/loader.c -o build/test-loader
./build/test-loader
