#!/bin/sh
# Builds and runs the host-side unit tests (needs gcc). Runs them in two
# timezones to catch local/UTC mistakes.
set -e
cd "$(dirname "$0")/.."
mkdir -p build/tests
gcc -std=gnu11 -Wall -Wno-unused-function -I tests/mock -I src/c \
  tests/test_data.c src/c/data.c src/c/ui_common.c -o build/tests/test_data
for tz in Europe/Rome America/New_York UTC; do
  echo "=== TZ=$tz"
  TZ=$tz ./build/tests/test_data
done
