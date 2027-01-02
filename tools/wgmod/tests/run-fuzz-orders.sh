#!/bin/sh
# Fault injection into the mock sim world of tests/orders.c; see tests/fuzz-orders.c. Usage: [iterations [first seed]]
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -Isrc -O2 -g -ffreestanding -fno-builtin -fno-strict-aliasing -fno-stack-protector -fno-pie -no-pie \
    -Wall -Wextra -Wno-unused-function -Wno-ignored-attributes -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
    -Wno-unused-parameter tests/fuzz-orders.c -o build/fuzz-orders
./build/fuzz-orders "${1:-40000}" "${2:-1}"
