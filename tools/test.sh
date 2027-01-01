#!/bin/bash
# SPDX-License-Identifier: MIT
# Builds the cores and the player for this PC and runs the tests.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Debug >/dev/null
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure -j
