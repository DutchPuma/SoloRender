#!/usr/bin/env bash
# Maakt de macOS-release: universele build, tests, pluginval en een zip met
# VST3 + AU + install.sh. Resultaat: dist/SoloRender-<versie>-macOS.zip
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="$(sed -nE 's/^project\(SoloRender VERSION ([0-9.]+).*/\1/p' CMakeLists.txt | head -1)"
[[ -n "$VERSION" ]] || { echo "Versie niet gevonden in CMakeLists.txt" >&2; exit 1; }
NAME="SoloRender-${VERSION}-macOS"
STAGE="dist/${NAME}"

echo "==> Universele build (arm64 + x86_64), versie ${VERSION}"
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release -j "$(sysctl -n hw.ncpu)"

echo "==> Tests"
if command -v ctest >/dev/null 2>&1; then
    ctest --test-dir build --output-on-failure
else
    # Sommige CMake-installaties leveren alleen cmake, geen ctest.
    ./build/SoloRenderCoreTests
    sim="$(find build/SoloRenderSimTest_artefacts -type f -name SoloRenderSimTest -perm -111 -print -quit)"
    [[ -n "$sim" ]] || { echo "SoloRenderSimTest niet gevonden" >&2; exit 1; }
    "$sim"
fi

echo "==> pluginval"
bash scripts/pluginval.sh 10

echo "==> Release samenstellen"
VST3="$(find build/SoloRender_artefacts -maxdepth 4 -name SoloRender.vst3 -print -quit)"
AU="$(find build/SoloRender_artefacts -maxdepth 4 -name SoloRender.component -print -quit)"
[[ -n "$VST3" ]] || { echo "VST3 niet gevonden" >&2; exit 1; }

rm -rf "$STAGE" "dist/${NAME}.zip"
mkdir -p "$STAGE/fl-script"
cp -R "$VST3" "$STAGE/"
[[ -n "$AU" ]] && cp -R "$AU" "$STAGE/"
cp install.sh QUICKSTART.txt "$STAGE/"
cp fl-script/device_SoloRender.py "$STAGE/fl-script/"

( cd "$STAGE" && find . -type f ! -name SHA256SUMS -exec shasum -a 256 {} \; | sort -k2 > SHA256SUMS )

ditto -c -k --sequesterRsrc --keepParent "$STAGE" "dist/${NAME}.zip"

echo
echo "Klaar:"
echo "  dist/${NAME}.zip  ($(du -h "dist/${NAME}.zip" | cut -f1))"
echo "  sha256: $(shasum -a 256 "dist/${NAME}.zip" | cut -d' ' -f1)"
