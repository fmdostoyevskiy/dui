#!/bin/sh
# Renders the redrawn panel from sample data on the host (no game needed): build/panel-<sample>-s100/s150.ppm.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
python3 tests/check-panel.py
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/panel.c -lm -pthread -o build/test-panel
./build/test-panel
clang -Isrc -O2 -Wall -Wextra -Wno-unused-function tests/panel-textures.c -lm -pthread -o build/test-panel-textures
./build/test-panel-textures
clang -Isrc -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
    tests/panel-input.c -o build/test-panel-input
./build/test-panel-input
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function tests/panel-status.c -lm -pthread -o build/test-panel-status
./build/test-panel-status
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function tests/panel-weapons.c -lm -pthread -o build/test-panel-weapons
./build/test-panel-weapons
clang -Isrc -m32 -msse2 -mfpmath=sse -O2 -fno-pie -no-pie -Wall -Wextra -Wno-unused-function tests/panel-buttons.c -o build/test-panel-buttons
./build/test-panel-buttons
