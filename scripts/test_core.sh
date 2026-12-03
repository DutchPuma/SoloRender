#!/usr/bin/env bash
# Build + test de core op elke machine met g++ (geen JUCE, geen CMake nodig).
set -euo pipefail
cd "$(dirname "$0")/.."

out="${TMPDIR:-/tmp}/solorender-core-tests"

g++ -std=c++17 -O2 -Wall -Wextra -pthread \
    tests/core_tests.cpp \
    Source/Core/SoloSheet.cpp \
    Source/Core/SumToMaster.cpp \
    Source/Core/WavRecorder.cpp \
    -o "$out"

"$out"
