#!/usr/bin/env bash
# Bouwt SoloRender als VST3 (universeel: arm64 + x86_64) op macOS.
set -euo pipefail
cd "$(dirname "$0")/.."

fail() { echo "FOUT: $1" >&2; exit 1; }

[[ "$(uname -s)" == "Darwin" ]] || fail "dit script is voor macOS."

xcode-select -p >/dev/null 2>&1 \
    || fail "Xcode Command Line Tools ontbreken. Draai: xcode-select --install"

command -v cmake >/dev/null 2>&1 \
    || fail "CMake ontbreekt. Installeer met: brew install cmake"

echo "==> Configureren (eerste keer downloadt JUCE, dat duurt een paar minuten)..."
cmake -B build -DCMAKE_BUILD_TYPE=Release

echo "==> Bouwen..."
cmake --build build --config Release -j "$(sysctl -n hw.ncpu)"

echo "==> Core tests..."
if command -v ctest >/dev/null 2>&1; then
    ctest --test-dir build --output-on-failure
else
    ./build/SoloRenderCoreTests
    echo "==> Nagebootste FL-export..."
    "$(find build/SoloRenderSimTest_artefacts -type f -name SoloRenderSimTest -perm -u+x | head -1)"
fi

plugin="$HOME/Library/Audio/Plug-Ins/VST3/SoloRender.vst3"
[[ -d "$plugin" ]] || fail "build klaar, maar $plugin is niet gevonden"

# Ad-hoc signeren: voorkomt dat macOS de plugin blokkeert.
codesign --force --deep --sign - "$plugin" >/dev/null 2>&1 || true

echo
echo "Klaar:"
echo "  $plugin"
echo
echo "Open FL Studio -> Options -> Manage plugins -> Find more plugins,"
echo "en zet de VST3-map aan (of 'Rescan previously scanned plugins')."
