#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-orders.py
python3 tests/check-route.py
clang -Isrc -O2 -ffreestanding -fno-builtin -fno-strict-aliasing -fno-stack-protector -fno-pie -no-pie \
    -Wall -Wextra -Wno-unused-function -Wno-ignored-attributes -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
    tests/orders.c -o build/test-orders
./build/test-orders
