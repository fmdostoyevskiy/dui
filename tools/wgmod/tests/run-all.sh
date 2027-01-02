#!/bin/sh
# Run every host regression; fail on the first failed suite.
set -eu
cd "$(dirname "$0")/.."
python3 tests/check-modules.py
python3 tests/check-library.py
python3 tests/check-standalone.py
for suite in loader startup events los orders fuzz-orders lint-sim-reads artillery panel rail label-tile selection settings crash-log; do
    sh "tests/run-$suite.sh"
done
