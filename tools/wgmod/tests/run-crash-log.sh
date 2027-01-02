#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast tests/crash-log.c -o build/test-crash-log
./build/test-crash-log
