#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-events.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/events.c -o build/test-events
./build/test-events
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/event-policy.c -o build/test-event-policy
./build/test-event-policy
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
    tests/events-native.c -pthread -o build/test-events-native
./build/test-events-native
